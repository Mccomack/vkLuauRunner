#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import vfs;
import profiler;
import profilerPause;
import profilerView;

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using luau::Capability;
using testing::ElementsAre;
using testing::HasSubstr;

namespace {
    int record(lua_State* L) {
        auto* log = static_cast<std::vector<std::string>*>(
            lua_tolightuserdata(L, lua_upvalueindex(1))
        );
        std::string line;
        for (int i = 1; i <= lua_gettop(L); i++) {
            if (i > 1)
                line += ' ';
            line += luaL_tolstring(L, i, nullptr);
            lua_pop(L, 1);
        }
        log->push_back(std::move(line));
        return 0;
    }

    // base/root가 VFS 루트
    struct Fixture {
        fs::path base;
        std::shared_ptr<VFS> vfs;
        std::vector<std::string> log;
        std::unique_ptr<luau::State> main;
        std::vector<luau::Environment> scripts;

        explicit Fixture(Capability caps = luau::kDefaultCapabilities) {
            static std::atomic<int> counter = 0;
            base = fs::temp_directory_path() /
                   std::format(
                       "worker_test_{}_{}",
                       Clock::now().time_since_epoch().count(),
                       counter++
                   );
            fs::create_directories(base / "root");
            vfs = std::make_shared<VFS>(base / "root");

            luau::TaskScheduler::getInstance().drain();
            main = std::make_unique<luau::State>(caps);
            lua_State* L = *main;
            luau::global::registerDefaultFunctions(L);
            luau::library::registerDefaultLibraries(L);
            lua_pushlightuserdata(L, &log);
            lua_pushcclosure(L, record, "record", 1);
            lua_setglobal(L, "record");
            luau::sandbox(*main);
        }

        ~Fixture() {
            close();
            std::error_code ec;
            fs::remove_all(base, ec);
        }

        void write(const std::string& rel, const std::string& src) const {
            fs::path p = base / "root" / rel;
            fs::create_directories(p.parent_path());
            std::ofstream(p) << src;
        }

        // 오류 메시지, 성공이면 빈 문자열
        std::string run(const std::string& src) {
            luau::Environment& env = scripts.emplace_back(*main);
            luau::sandbox(env);
            env.envData->vfs = vfs;
            try {
                luau::run::runLuau(*env, src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        bool pumpUntil(const std::function<bool()>& done) {
            auto deadline = Clock::now() + 10s;
            auto& s = luau::TaskScheduler::getInstance();
            while (!done()) {
                if (Clock::now() >= deadline)
                    return false;
                s.waitUntil(std::min(deadline, Clock::now() + 5ms));
                s.drain();
            }
            return true;
        }

        void pumpFor(std::chrono::milliseconds d) {
            auto end = Clock::now() + d;
            pumpUntil([&] { return Clock::now() >= end; });
        }

        bool waitLog(std::size_t n) {
            return pumpUntil([&] { return log.size() >= n; });
        }

        void close() {
            scripts.clear();
            main.reset();
        }
    };

    constexpr const char* kEcho =
        "Parent.OnMessage:Connect(function(v) Parent:Send(v) end)";
}

TEST(Worker, EchoKeepsFifoOrder) {
    Fixture f;
    f.write("echo.luau", kEcho);
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("echo")
        record(w.Name, w.Path, w.Running)
        w.OnMessage:Connect(function(v) record(v) end)
        for i = 1, 100 do w:Send(i) end
    )"), "");

    ASSERT_TRUE(f.waitLog(101));
    EXPECT_EQ(f.log[0], "echo /echo.luau true");
    for (int i = 1; i <= 100; i++)
        EXPECT_EQ(f.log[i], std::to_string(i));
}

TEST(Worker, MessagesSentBeforeConnectAreKeptBothWays) {
    Fixture f;
    f.write(
        "early.luau",
        "Parent:Send('first') "
        "Parent.OnMessage:Connect(function(v) Parent:Send('got ' .. v) end)"
    );
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("early.luau")
        w:Send("a")
        local t = os.clock()
        while os.clock() - t < 0.05 do end
        w.OnMessage:Connect(function(v) record(v) end)
    )"), "");

    ASSERT_TRUE(f.waitLog(2));
    EXPECT_THAT(f.log, ElementsAre("first", "got a"));
}

TEST(Worker, CopiesBuffersVectorsAndNestedTables) {
    Fixture f;
    f.write("echo.luau", kEcho);
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("echo")
        w.OnMessage:Connect(function(v)
            record(buffer.tostring(v.buf) == "ab\0c", buffer.len(v.buf),
                v.vec.x, v.vec.y, v.vec.z, v.nested.a.b[2], v.flag, v.n)
        end)
        w:Send({
            buf = buffer.fromstring("ab\0c"),
            vec = vector.create(1, 2, 3),
            nested = { a = { b = { "x", "y" } } },
            flag = false,
            n = 1.5,
        })
    )"), "");

    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "true 4 1 2 3 y false 1.5");
}

TEST(Worker, RejectsValuesThatCannotBeCopied) {
    Fixture f;
    f.write("echo.luau", kEcho);
    auto send = [&](const std::string& value) {
        return f.run("local w = Worker.new('echo')\nw:Send(" + value + ")");
    };
    EXPECT_THAT(send("function() end"), HasSubstr("type 'function'"));
    EXPECT_THAT(send("w"), HasSubstr("type 'userdata'"));
    EXPECT_THAT(send("{ e = w.OnMessage }"), HasSubstr("type 'userdata'"));
    EXPECT_THAT(send("coroutine.create(print)"), HasSubstr("type 'thread'"));
    EXPECT_THAT(
        send("(function() local t = {} t.self = t return t end)()"),
        HasSubstr("cyclic")
    );
    EXPECT_THAT(
        send("(function() local t = 1 for i = 1, 40 do t = { t } end return t end)()"),
        HasSubstr("nest too deeply")
    );
    EXPECT_THAT(
        send("string.rep('a', 65 * 1024 * 1024)"),
        HasSubstr("Worker: message is too large")
    );
    EXPECT_EQ(send("string.rep('a', 9 * 1024 * 1024)"), "");
}

TEST(Worker, LeavesOutMainOnlyGlobals) {
    Fixture f;
    f.write(
        "globals.luau",
        "Parent:Send({ Instance == nil, engine == nil, Window == nil, "
        "test == nil, task ~= nil, Ipc ~= nil, Process ~= nil, "
        "Worker ~= nil, Enum ~= nil, Platform ~= nil, require ~= nil, "
        "Parent ~= nil, string ~= nil })"
    );
    ASSERT_EQ(f.run(R"(
        Worker.new("globals").OnMessage:Connect(function(v)
            local all = true
            for i = 1, 13 do all = all and v[i] end
            record(all)
        end)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "true");
}

TEST(Worker, RequireIsRelativeToWorkerScript) {
    Fixture f;
    f.write("lib.luau", "return { value = 'top' }");
    f.write("sub/lib.luau", "return { value = 'sub' }");
    f.write("sub/w.luau", "Parent:Send(require('./lib').value)");
    f.write(
        "sub/escape.luau",
        "Parent:Send(pcall(require, '../../outside'))"
    );
    std::ofstream(f.base / "outside.luau") << "return 1";
    ASSERT_EQ(f.run(R"(
        Worker.new("sub/w").OnMessage:Connect(function(v) record(v) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "sub");

    ASSERT_EQ(f.run(R"(
        Worker.new("sub/escape").OnMessage:Connect(function(v) record(v) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_EQ(f.log[1], "false");
}

TEST(Worker, MissingScriptFailsAtOnce) {
    Fixture f;
    EXPECT_THAT(f.run("Worker.new('nope')"), HasSubstr("'nope' not found"));
    EXPECT_THAT(f.run("Worker.new(5)"), HasSubstr("must be a string"));
    EXPECT_EQ(luau::worker::runningWorkers(*f.main), 0u);
}

TEST(Worker, TaskLibraryWorksInWorker) {
    Fixture f;
    f.write("tasks.luau", R"(
        task.delay(0.02, function() Parent:Send("delay") end)
        task.cancel(task.delay(0.01, function() Parent:Send("cancelled") end))
        task.defer(function() Parent:Send("defer") end)
        task.spawn(function() Parent:Send("spawn") end)
        task.wait(0.04)
        Parent:Send("waited")
    )");
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("tasks")
        w.OnMessage:Connect(function(v) record(v) end)
        w.OnExit:Connect(function(code) record("exit", code) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(5));
    EXPECT_THAT(
        f.log, ElementsAre("spawn", "defer", "delay", "waited", "exit 0")
    );
}

TEST(Worker, TopLevelErrorReportsAndExitsWithOne) {
    Fixture f;
    f.write("bad.luau", "Parent:Send('before') error('boom')");
    f.write("syntax.luau", "return +++");
    ASSERT_EQ(f.run(R"(
        for _, name in { "bad", "syntax" } do
            local w = Worker.new(name)
            w.OnMessage:Connect(function(v) record(name, "msg", v) end)
            w.OnError:Connect(function(m, tb)
                record(name, "error", m:find("boom") ~= nil, type(tb))
            end)
            w.OnExit:Connect(function(code) record(name, "exit", code, w.Running) end)
        end
    )"), "");
    ASSERT_TRUE(f.waitLog(5));
    std::vector<std::string> bad;
    std::vector<std::string> syntax;
    for (const auto& l : f.log)
        (l.starts_with("bad") ? bad : syntax).push_back(l);
    EXPECT_THAT(
        bad,
        ElementsAre(
            "bad msg before", "bad error true string", "bad exit 1 false"
        )
    );
    EXPECT_THAT(
        syntax, ElementsAre("syntax error false string", "syntax exit 1 false")
    );
}

TEST(Worker, HandlerErrorKeepsWorkerRunning) {
    Fixture f;
    f.write("h.luau", R"(
        Parent.OnMessage:Connect(function(v)
            if v == 1 then error("handler boom") end
            Parent:Send("ok " .. v)
        end)
    )");
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("h")
        w.OnMessage:Connect(function(v) record(v, w.Running) end)
        w.OnError:Connect(function(m) record(m:find("handler boom") ~= nil) end)
        w:Send(1)
        w:Send(2)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_THAT(f.log, ElementsAre("true", "ok 2 true"));
}

TEST(Worker, NaturalExitAndClose) {
    Fixture f;
    f.write("done.luau", "Parent:Send('hi')");
    f.write("close.luau", "Parent:Send('closing') Parent:Close() Parent:Send('never')");
    ASSERT_EQ(f.run(R"(
        for _, name in { "done", "close" } do
            local w = Worker.new(name)
            w.OnMessage:Connect(function(v) record(v) end)
            w.OnError:Connect(function(m) record("error", m) end)
            w.OnExit:Connect(function(code)
                record(name, code, w.Running, w:Send(1))
            end)
        end
    )"), "");
    ASSERT_TRUE(f.waitLog(4));
    EXPECT_THAT(
        f.log,
        testing::UnorderedElementsAre(
            "hi", "closing", "done 0 false false", "close 0 false false"
        )
    );
}

TEST(Worker, FinishedWorkersAreReleased) {
    Fixture f;
    f.write("quick.luau", "Parent:Send('hi')");
    constexpr int kBatches = 5;
    constexpr int kPerBatch = 100;
    std::size_t before = luau::worker::liveHandles();

    for (int b = 0; b < kBatches; b++) {
        f.log.clear();
        ASSERT_EQ(f.run(std::format(R"(
            for i = 1, {} do
                local w = Worker.new("quick")
                w.OnExit:Connect(function(code) record("exit", code) end)
            end
        )", kPerBatch)), "");
        ASSERT_TRUE(f.waitLog(kPerBatch));
        EXPECT_EQ(std::ranges::count(f.log, "exit 0"), kPerBatch);
        // 스크립트의 핸들 userdata는 GC가 거둬야 Handle이 사라짐
        ASSERT_TRUE(f.pumpUntil([&] {
            lua_gc(*f.main, LUA_GCCOLLECT, 0);
            return luau::worker::liveHandles() == before;
        }));
        EXPECT_EQ(luau::worker::runningWorkers(*f.main), 0u);
    }
}

TEST(Worker, HandlersCapturingTheirHandleAreReleased) {
    Fixture f;
    f.write("quick.luau", "Parent:Send('hi')");
    std::size_t before = luau::worker::liveHandles();
    ASSERT_EQ(f.run(R"(
        for i = 1, 20 do
            local w = Worker.new("quick")
            w.OnMessage:Connect(function(m) w:Send(m) end)
            w.OnError:Connect(function(m) record("error", m) end)
            w.OnExit:Connect(function(code) record("exit", code, w.Running) end)
        end
    )"), "");
    ASSERT_TRUE(f.waitLog(20));
    EXPECT_EQ(std::ranges::count(f.log, "exit 0 false"), 20);
    ASSERT_TRUE(f.pumpUntil([&] {
        lua_gc(*f.main, LUA_GCCOLLECT, 0);
        return luau::worker::liveHandles() == before;
    }));
}

TEST(Worker, ReleasedHandleStaysUsableFromScript) {
    Fixture f;
    f.write("quick.luau", "");
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("quick")
        w.OnExit:Connect(function() record("exit") end)
        task.delay(0.2, function() record(w.Running, w:Send(1), w.Name) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_THAT(f.log, ElementsAre("exit", "false false quick"));
    EXPECT_EQ(luau::worker::runningWorkers(*f.main), 0u);
}

TEST(Worker, TerminateStopsBusyPcallAndWaitingWorkers) {
    Fixture f;
    f.write("spin.luau", "Parent:Send('up') while true do end");
    f.write(
        "pcall.luau",
        "Parent:Send('up') "
        "while true do pcall(function() while true do end end) end"
    );
    f.write("wait.luau", "Parent:Send('up') task.wait(100)");
    ASSERT_EQ(f.run(R"(
        for _, name in { "spin", "pcall", "wait" } do
            local w = Worker.new(name)
            w.OnMessage:Connect(function()
                w:Terminate()
                record(name, "running", w.Running, w:Send(1))
            end)
            w.OnError:Connect(function(m) record(name, "error", m) end)
            w.OnExit:Connect(function(code) record(name, "exit", code) end)
        end
    )"), "");
    ASSERT_TRUE(f.waitLog(6));
    EXPECT_THAT(
        f.log,
        testing::UnorderedElementsAre(
            "spin running false false",
            "pcall running false false",
            "wait running false false",
            "spin exit 2",
            "pcall exit 2",
            "wait exit 2"
        )
    );
    EXPECT_EQ(luau::worker::runningWorkers(*f.main), 0u);
}

TEST(Worker, ClosingStateJoinsLiveWorkers) {
    Fixture f;
    f.write("spin.luau", "Parent:Send('up') while true do end");
    f.write("wait.luau", "Parent:Send('up') task.wait(100)");
    ASSERT_EQ(f.run(R"(
        Worker.new("spin").OnMessage:Connect(function(v) record(v) end)
        Worker.new("wait").OnMessage:Connect(function(v) record(v) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    lua_State* L = *f.main;
    EXPECT_EQ(luau::worker::runningWorkers(L), 2u);

    auto start = Clock::now();
    f.close();
    EXPECT_LT(Clock::now() - start, 10s);
    EXPECT_EQ(luau::worker::runningWorkers(L), 0u);
}

TEST(Worker, LiveWorkerCountIsLimited) {
    Fixture f;
    f.write("idle.luau", "Parent.OnMessage:Connect(function() end)");
    ASSERT_EQ(f.run(R"(
        for i = 1, 256 do Worker.new("idle") end
    )"), "");
    EXPECT_THAT(f.run("Worker.new('idle')"), HasSubstr("too many workers"));
    EXPECT_EQ(luau::worker::runningWorkers(*f.main), 256u);
}

TEST(Worker, CannotCreateWorkersWithoutWorkerPermission) {
    Fixture f(luau::kDefaultCapabilities & ~Capability::eWorker);
    f.write("echo.luau", kEcho);
    EXPECT_THAT(f.run("Worker.new('echo')"), HasSubstr("Cannot access"));
    EXPECT_EQ(luau::worker::runningWorkers(*f.main), 0u);
}

TEST(Worker, InheritsCallerPermissions) {
    Fixture f(luau::kDefaultCapabilities | Capability::eEnv);
    f.write(
        "perm.luau",
        "Parent:Send(tostring(hasPermission('env')) .. ' ' .. "
        "tostring(hasPermission('process')))"
    );
    ASSERT_EQ(f.run(R"(
        Worker.new("perm").OnMessage:Connect(function(v) record(v) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "true false");
}

TEST(Worker, PackageWorkerIsLimitedToThePackageCapabilities) {
    Fixture f;
    f.write(
        "node_modules/@me/job/init.luau",
        "Parent:Send(tostring(hasPermission('instance')) .. ' ' .. "
        "tostring(hasPermission('window')))"
    );
    ASSERT_EQ(f.run(R"(
        Worker.new("@me/job").OnMessage:Connect(function(v) record(v) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "true false");
}

TEST(Worker, NestedWorkersRelayAndStopWithParent) {
    Fixture f;
    f.write("inner.luau", "Parent:Send('hi')");
    f.write("outer.luau", R"(
        local w = Worker.new("inner")
        w.OnMessage:Connect(function(v) Parent:Send("inner said " .. v) end)
        w.OnExit:Connect(function(code) Parent:Send("inner exit " .. code) end)
    )");
    f.write("spinner.luau", "while true do end");
    f.write("holder.luau", R"(
        Worker.new("spinner")
        Parent:Send("started")
        Parent.OnMessage:Connect(function() end)
    )");
    ASSERT_EQ(f.run(R"(
        local outer = Worker.new("outer")
        outer.OnMessage:Connect(function(v) record(v) end)
        outer.OnExit:Connect(function(code) record("outer exit", code) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(3));
    EXPECT_THAT(
        f.log, ElementsAre("inner said hi", "inner exit 0", "outer exit 0")
    );

    f.log.clear();
    ASSERT_EQ(f.run(R"(
        local holder = Worker.new("holder")
        holder.OnMessage:Connect(function() holder:Terminate() end)
        holder.OnExit:Connect(function(code) record("holder exit", code) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "holder exit 2");
}

TEST(Worker, IpcAndEnvWorkInsideWorker) {
    Fixture f(luau::kDefaultCapabilities | Capability::eEnv);
    f.write("ipc.luau", R"(
        local c = Ipc.Channel("x")
        c.Message:Connect(function(v) Parent:Send("ipc " .. v) end)
        c:Send(5)
        Process.SetEnv("VKLR_WORKER_ENV", "set")
        Parent:Send(Process.GetEnv("VKLR_WORKER_ENV"))
    )");
    ASSERT_EQ(f.run(R"(
        Worker.new("ipc").OnMessage:Connect(function(v) record(v) end)
        Ipc.Channel("x").Message:Connect(function() record("main got it") end)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_THAT(f.log, testing::UnorderedElementsAre("ipc 5", "set"));
    EXPECT_EQ(luau::ipc::channelCount(*f.main), 1u);
}

#ifndef _WIN32
TEST(Worker, ProcessSpawnRunsOnWorkerScheduler) {
    Fixture f(luau::kAllCapabilities);
    f.write("proc.luau", R"(
        local c = Process.Spawn({"/bin/sh", "-c", "echo out; exit 3"})
        local text = ""
        c.Output:Connect(function(s) text ..= s end)
        c.Exited:Connect(function(code) Parent:Send(text .. code) end)
    )");
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("proc")
        w.OnMessage:Connect(function(v) record(v) end)
        w.OnExit:Connect(function(code) record("exit", code) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_THAT(f.log, ElementsAre("out\n3", "exit 0"));
    EXPECT_EQ(luau::library::processLiveChildren(), 0u);
}
#endif

TEST(WorkerProfiler, WorkerSpansGoToNamedTrack) {
    Fixture f;
    f.write("prof.luau", "Parent.OnMessage:Connect(function() Parent:Send(1) end)");
    profiler::Recorder& r = profiler::recorder();
    r.setEnabled(true);
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("prof")
        w.OnMessage:Connect(function() w:Terminate() end)
        w.OnExit:Connect(function(code) record(code) end)
        w:Send(0)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    r.endFrame();
    std::optional<profiler::Frame> frame = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(frame);
    std::set<std::string_view> names;
    for (const profiler::Span& s : frame->spans) {
        if (s.thread == 0)
            continue;
        EXPECT_EQ(profiler::trackName(s.thread), "Worker /prof.luau");
        names.insert(s.name);
    }
    EXPECT_TRUE(names.contains("Script"));
    EXPECT_TRUE(names.contains("Tasks"));
    EXPECT_TRUE(names.contains("Message"));
}

TEST(WorkerProfiler, WorkerResumesAreNamedWithOwnChunk) {
    Fixture f;
    f.write(
        "wprof.luau",
        "local function onMsg(v) Parent:Send(v) end\n"
        "Parent.OnMessage:Connect(onMsg)"
    );
    profiler::Recorder& r = profiler::recorder();
    r.setEnabled(true);
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("wprof")
        w.OnMessage:Connect(function() w:Terminate() end)
        w.OnExit:Connect(function(code) record(code) end)
        w:Send(0)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    r.endFrame();
    std::optional<profiler::Frame> frame = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(frame);
    std::set<std::string_view> workerNames;
    std::set<std::string_view> mainNames;
    for (const profiler::Span& s : frame->spans)
        if (s.script)
            (s.thread == 0 ? mainNames : workerNames).insert(s.name);
    EXPECT_TRUE(workerNames.contains("wprof.luau:1"));
    EXPECT_TRUE(workerNames.contains("wprof.luau:1 onMsg"));
    for (std::string_view n : mainNames)
        EXPECT_FALSE(n.starts_with("wprof.luau")) << n;
}

TEST(WorkerProfiler, SamePathWorkersGetOwnTracksAndReuseThem) {
    Fixture f;
    f.write("two.luau", "Parent.OnMessage:Connect(function() Parent:Send(1) end)");
    profiler::Recorder& r = profiler::recorder();
    r.setEnabled(true);
    ASSERT_EQ(f.run(R"(
        local a = Worker.new("two")
        local b = Worker.new("two")
        local n = 0
        local function got()
            n += 1
            if n == 2 then
                a:Terminate()
                b:Terminate()
            end
        end
        a.OnMessage:Connect(got)
        b.OnMessage:Connect(got)
        a.OnExit:Connect(function() record("exit") end)
        b.OnExit:Connect(function() record("exit") end)
        a:Send(0)
        b:Send(0)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    r.endFrame();
    std::optional<profiler::Frame> frame = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(frame);
    std::set<std::string> names;
    for (const profiler::Span& s : frame->spans)
        if (s.thread != 0)
            names.insert(profiler::trackName(s.thread));
    EXPECT_THAT(
        names,
        testing::UnorderedElementsAre("Worker /two.luau", "Worker /two.luau #2")
    );

    r.setEnabled(true);
    ASSERT_EQ(f.run(R"(
        local c = Worker.new("two")
        c.OnMessage:Connect(function() c:Terminate() end)
        c.OnExit:Connect(function() record("exit") end)
        c:Send(0)
    )"), "");
    ASSERT_TRUE(f.waitLog(3));
    r.endFrame();
    frame = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(frame);
    names.clear();
    for (const profiler::Span& s : frame->spans)
        if (s.thread != 0)
            names.insert(profiler::trackName(s.thread));
    EXPECT_THAT(names, testing::Not(testing::Contains("Worker /two.luau #3")));
    EXPECT_FALSE(names.empty());
}

TEST(Worker, DebugBreakpointIsNoopInWorker) {
    Fixture f;
    f.write(
        "dbg.luau",
        "debug.breakpoint() Parent:Send(type(debug.breakpoint))"
    );
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("dbg")
        w.OnMessage:Connect(function(v) record(v) end)
        w.OnError:Connect(function(m) record("error", m) end)
        w.OnExit:Connect(function(code) record("exit", code) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_THAT(f.log, ElementsAre("function", "exit 0"));
}

TEST(WorkerProfiler, TracksAreReusedByName) {
    std::uint8_t a = profiler::registerTrack("Worker /same.luau");
    EXPECT_EQ(profiler::registerTrack("Worker /same.luau"), a);
    EXPECT_NE(profiler::registerTrack("Worker /other.luau"), a);
    EXPECT_EQ(profiler::trackName(a), "Worker /same.luau");
}

TEST(WorkerProfiler, CpuTotalCountsMainThreadOnly) {
    profiler::Frame f{.number = 1, .startNs = 0, .endNs = 1000};
    f.spans = {
        {"main", 0, 300, 0, profiler::Track::Cpu, 0},
        {"Script", 0, 5'000'000, 0, profiler::Track::Cpu, 7},
    };
    EXPECT_DOUBLE_EQ(*f.trackMs(profiler::Track::Cpu), 300 / 1e6);
}

TEST(WorkerProfiler, TimelineClipsLongWorkerSpans) {
    profiler::Frame f{.number = 1, .startNs = 1000, .endNs = 2000};
    f.spans = {
        {"main", 1000, 1500, 0, profiler::Track::Cpu, 0},
        {"Script", 0, 3000, 0, profiler::Track::Cpu, 7},
    };
    profiler::view::Timeline t = profiler::view::timeline(
        {0, 0, 200, 400}, std::span(&f, 1), {1000, 2000}, 20
    );
    ASSERT_EQ(t.blocks.size(), 2u);
    EXPECT_FLOAT_EQ(t.blocks[1].rect.x, 0);
    EXPECT_FLOAT_EQ(t.blocks[1].rect.right(), 200);
}

namespace {
    // 선언 순서상 Fixture보다 먼저 만들면 State를 닫을 때까지 정지가 이어짐
    struct PausedApp {
        PausedApp() { profiler::pauseGate().setPaused(true); }
        ~PausedApp() { profiler::pauseGate().setPaused(false); }
        PausedApp(const PausedApp&) = delete;
        PausedApp& operator=(const PausedApp&) = delete;
    };

    constexpr const char* kTicker = R"(
        local n = 0
        while true do
            n += 1
            Parent:Send(n)
            task.wait(0.005)
        end
    )";

    constexpr const char* kBusy = R"(
        Parent:Send("ready")
        local n = 0
        while true do
            n += 1
            if n % 200000 == 0 then Parent:Send(n) end
        end
    )";

    // 정지 중 한 번 전진: 대기 중인 워커가 한 바퀴씩 돌고 메시지가 메인에 닿음
    constexpr std::string_view kWatch = R"(
        local w = Worker.new("{}")
        w.OnMessage:Connect(function(v) record(v) end)
        w.OnExit:Connect(function(code) record("exit") end)
    )";

    std::string watch(std::string_view script) {
        return std::vformat(kWatch, std::make_format_args(script));
    }

    void stepOnce(Fixture& f) {
        profiler::PauseGate& gate = profiler::pauseGate();
        gate.beginStep();
        EXPECT_TRUE(gate.awaitStep(10s));
        gate.endStep();
        f.pumpFor(300ms);
    }

}

TEST(WorkerPause, PauseStopsWorkerAndResumeContinues) {
    Fixture f;
    f.write("tick.luau", kTicker);
    ASSERT_EQ(f.run(watch("tick")), "");
    ASSERT_TRUE(f.waitLog(5));

    PausedApp paused;
    f.pumpFor(300ms);
    std::size_t before = f.log.size();
    f.pumpFor(500ms);
    EXPECT_EQ(f.log.size(), before);

    profiler::pauseGate().setPaused(false);
    EXPECT_TRUE(f.waitLog(before + 5));
}

TEST(WorkerPause, NestedWorkerPausesToo) {
    Fixture f;
    f.write("tick.luau", kTicker);
    f.write("outer.luau", R"(
        local c = Worker.new("tick")
        c.OnMessage:Connect(function(v) Parent:Send(v) end)
    )");
    ASSERT_EQ(f.run(watch("outer")), "");
    ASSERT_TRUE(f.waitLog(5));

    PausedApp paused;
    f.pumpFor(300ms);
    std::size_t before = f.log.size();
    f.pumpFor(500ms);
    EXPECT_EQ(f.log.size(), before);

    profiler::pauseGate().setPaused(false);
    EXPECT_TRUE(f.waitLog(before + 5));
}

TEST(WorkerPause, BusyLoopWorkerStopsAndResumes) {
    Fixture f;
    f.write("busy.luau", kBusy);
    ASSERT_EQ(f.run(watch("busy")), "");
    ASSERT_TRUE(f.waitLog(4));

    PausedApp paused;
    f.pumpFor(500ms);
    std::size_t before = f.log.size();
    f.pumpFor(500ms);
    EXPECT_EQ(f.log.size(), before);

    profiler::pauseGate().setPaused(false);
    EXPECT_TRUE(f.waitLog(before + 3));
}

TEST(WorkerPause, StepDrainsQueuedMessagesOnceAndDeliversReplies) {
    Fixture f;
    f.write("echo2.luau", R"(
        Parent:Send("ready")
        Parent.OnMessage:Connect(function(v) Parent:Send(v) end)
    )");
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("echo2")
        w.OnMessage:Connect(function(v) record(v) end)
        task.delay(0.3, function()
            for i = 1, 3 do w:Send(i) end
        end)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    f.pumpFor(100ms);

    PausedApp paused;
    f.pumpFor(800ms);
    EXPECT_THAT(f.log, ElementsAre("ready"));

    stepOnce(f);
    EXPECT_THAT(f.log.size(), testing::AllOf(testing::Ge(3u), testing::Le(4u)));
    std::size_t after = f.log.size();
    f.pumpFor(300ms);
    EXPECT_EQ(f.log.size(), after);
}

TEST(WorkerPause, StepRunsOneLoopPassOnly) {
    Fixture f;
    f.write("chain.luau", R"(
        Parent:Send("ready")
        local n = 0
        local function f()
            n += 1
            Parent:Send(n)
            task.defer(f)
        end
        Parent.OnMessage:Connect(function() f() end)
    )");
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("chain")
        w.OnMessage:Connect(function(v) record(v) end)
        task.delay(0.3, function() w:Send(0) end)
    )"), "");
    ASSERT_TRUE(f.waitLog(1));
    f.pumpFor(100ms);

    PausedApp paused;
    f.pumpFor(800ms);
    EXPECT_EQ(f.log.size(), 1u);

    stepOnce(f);
    EXPECT_THAT(f.log, ElementsAre("ready", "1"));
    f.pumpFor(300ms);
    EXPECT_EQ(f.log.size(), 2u);

    stepOnce(f);
    EXPECT_THAT(f.log.size(), testing::AllOf(testing::Ge(3u), testing::Le(4u)));
    std::size_t after = f.log.size();
    f.pumpFor(300ms);
    EXPECT_EQ(f.log.size(), after);
}

TEST(WorkerPause, TerminateWhilePausedEndsWorker) {
    Fixture f;
    f.write("busy.luau", kBusy);
    ASSERT_EQ(f.run(R"(
        local w = Worker.new("busy")
        w.OnMessage:Connect(function(v) record(v) end)
        w.OnExit:Connect(function() record("exit") end)
        task.delay(1, function() w:Terminate() end)
    )"), "");
    ASSERT_TRUE(f.waitLog(2));

    PausedApp paused;
    ASSERT_TRUE(f.pumpUntil([&] {
        return std::ranges::find(f.log, "exit") != f.log.end();
    }));
}

TEST(WorkerPause, ClosingStateWhilePausedDoesNotDeadlock) {
    PausedApp paused;
    Fixture f;
    f.write("busy.luau", kBusy);
    ASSERT_EQ(f.run(watch("busy")), "");
    f.pumpFor(300ms);
    f.close();
    EXPECT_EQ(luau::worker::liveHandles(), 0u);
}

TEST(WorkerPause, WorkerSpawnedWhilePausedStartsOnResume) {
    Fixture f;
    f.write("hi.luau", "Parent:Send('hi')");
    PausedApp paused;
    ASSERT_EQ(f.run(watch("hi")), "");
    f.pumpFor(500ms);
    EXPECT_TRUE(f.log.empty());

    profiler::pauseGate().setPaused(false);
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "hi");
}

TEST(WorkerPause, TimersDoNotAdvanceWhilePaused) {
    Fixture f;
    f.write("late.luau", R"(
        Parent:Send("ready")
        task.delay(0.8, function() Parent:Send("late") end)
    )");
    ASSERT_EQ(f.run(watch("late")), "");
    ASSERT_TRUE(f.waitLog(1));

    profiler::PauseGate& gate = profiler::pauseGate();
    gate.setPaused(true);
    auto start = Clock::now();
    f.pumpFor(1500ms);
    EXPECT_EQ(f.log.size(), 1u);

    gate.addShift(Clock::now() - start);
    auto resumed = Clock::now();
    gate.setPaused(false);
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_GE(Clock::now() - resumed, 300ms);
}

TEST(WorkerPause, PausedWorkerRecordsNoSpan) {
    Fixture f;
    f.write("busy.luau", kBusy);
    profiler::Recorder& r = profiler::recorder();
    r.setEnabled(true);
    ASSERT_EQ(f.run(watch("busy")), "");
    ASSERT_TRUE(f.waitLog(3));

    PausedApp paused;
    f.pumpFor(500ms);
    r.restartFrame();
    f.pumpFor(500ms);
    r.endFrame();
    std::optional<profiler::Frame> frame = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(frame);
    for (const profiler::Span& s : frame->spans)
        EXPECT_EQ(s.thread, 0) << s.name;
}
