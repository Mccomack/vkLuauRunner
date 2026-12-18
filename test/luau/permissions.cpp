#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import vfs;

using namespace std::chrono_literals;
using luau::Capability;
using testing::AllOf;
using testing::HasSubstr;

namespace fs = std::filesystem;

namespace {
    // Logger 접두어("<시각> [파일:줄]: ") 제거
    std::string strip(const std::string& s) {
        static const std::regex prefix(R"(\d{4}-\d\d-\d\dT[\d:.]+Z \[[^\]]*\]: )");
        return std::regex_replace(s, prefix, "");
    }

    struct FakeShortcuts : luau::object::GlobalShortcutBackend {
        std::set<std::string> registered;

        bool supported() const override { return true; }
        bool add(std::string_view a) override {
            return registered.emplace(a).second;
        }
        bool remove(std::string_view a) override {
            return registered.erase(std::string(a)) > 0;
        }
        bool contains(std::string_view a) const override {
            return registered.contains(std::string(a));
        }
        void clear() override { registered.clear(); }
    };

    struct NamedCapability {
        std::string_view name;
        Capability cap;
    };

    constexpr NamedCapability kAllNamed[] = {
        {"process", Capability::eProcess},
        {"env", Capability::eEnv},
        {"shortcut", Capability::eShortcut},
        {"window", Capability::eWindow},
        {"clipboard", Capability::eClipboard},
        {"notification", Capability::eNotification},
        {"dialog", Capability::eDialog},
        {"tray", Capability::eTray},
        {"input", Capability::eInput},
        {"worker", Capability::eWorker},
        {"ipc", Capability::eIpc},
        {"instance", Capability::eInstance},
        {"engine", Capability::eEngine},
        {"require", Capability::eRequire},
        {"net", Capability::eNet},
        {"listen", Capability::eListen},
        {"storage", Capability::eStorage},
        {"fs-read", Capability::eFsRead},
        {"fs-write", Capability::eFsWrite},
        {"audio", Capability::eAudio},
    };

    bool outsideDefault(Capability c) {
        return c == Capability::eProcess || c == Capability::eEnv ||
               c == Capability::eShortcut || c == Capability::eNet ||
               c == Capability::eListen || c == Capability::eFsRead ||
               c == Capability::eFsWrite;
    }

    struct Fixture {
        FakeShortcuts fake;
        luau::object::GlobalShortcutObject shortcuts{fake};
        std::unique_ptr<luau::State> main;
        std::shared_ptr<VFS> vfs;

        explicit Fixture(Capability caps)
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::addService(**main, shortcuts.info());
            luau::sandbox(*main);
        }

        // handOver: GetService 없이 핸들을 전역으로 넘김
        std::string run(const std::string& src, bool handOver = false) {
            luau::Environment env(*main);
            luau::sandbox(env);
            env.envData->vfs = vfs;
            if (handOver) {
                luau::pushObject(*env, shortcuts.info());
                lua_setglobal(*env, "GlobalShortcut");
            }
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return strip(testing::internal::GetCapturedStdout());
        }

        std::string error(const std::string& src, bool handOver = false) {
            try {
                run(src, handOver);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 10s) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (std::chrono::steady_clock::now() < end) {
                s.drain();
                if (luau::library::processLiveChildren() == 0 &&
                    !s.hasPending())
                    break;
                std::this_thread::sleep_for(1ms);
            }
            return strip(testing::internal::GetCapturedStdout());
        }
    };

    constexpr const char* kShortcutCalls[] = {
        "GlobalShortcut:Register('Ctrl+Alt+K')",
        "GlobalShortcut:Unregister('Ctrl+Alt+K')",
        "GlobalShortcut:UnregisterAll()",
        "GlobalShortcut:IsRegistered('Ctrl+Alt+K')",
    };

    constexpr const char* kGetShortcut =
        "local GlobalShortcut = engine:GetService('GlobalShortcut') ";

    std::string hasPermissionLine() {
        std::string src = "print(";
        for (const NamedCapability& n : kAllNamed)
            src += std::format("hasPermission('{}'),", n.name);
        src.back() = ')';
        return src;
    }

    std::string expectedLine(const std::function<bool(Capability)>& held) {
        std::string line;
        for (const NamedCapability& n : kAllNamed)
            line += std::string(held(n.cap) ? "true" : "false") + "\t";
        line.back() = '\n';
        return line;
    }
}

TEST(Permissions, NamesMapToCapabilities) {
    for (const NamedCapability& n : kAllNamed)
        EXPECT_EQ(luau::capabilityByName(n.name), n.cap) << n.name;
    EXPECT_EQ(luau::capabilityByName("Process"), std::nullopt);
    EXPECT_EQ(luau::capabilityByName("camera"), std::nullopt);
    EXPECT_EQ(luau::capabilityByName(""), std::nullopt);
}

TEST(Permissions, UnknownNamesAreCollectedAndIgnored) {
    std::vector<std::string> names{"env", "camera", "window", "env", "PROCESS"};
    std::vector<std::string> unknown;

    EXPECT_EQ(
        luau::capabilitiesFromNames(names, unknown),
        Capability::eEnv | Capability::eWindow
    );
    EXPECT_EQ(unknown, (std::vector<std::string>{"camera", "PROCESS"}));

    unknown.clear();
    EXPECT_EQ(luau::capabilitiesFromNames({}, unknown), Capability::eNone);
    EXPECT_TRUE(unknown.empty());
}

TEST(Permissions, AllCapabilitiesHoldEveryNamedBit) {
    Capability every = Capability::eNone;
    for (const NamedCapability& n : kAllNamed)
        every |= n.cap;
    EXPECT_EQ(luau::kAllCapabilities, every);
    EXPECT_EQ(~Capability::eNone, luau::kAllCapabilities);
}

TEST(Permissions, DefaultBundleExcludesProcessEnvAndShortcut) {
    for (const NamedCapability& n : kAllNamed)
        EXPECT_EQ(
            luau::hasAll(luau::kDefaultCapabilities, n.cap), !outsideDefault(n.cap)
        ) << n.name;
}

TEST(Permissions, HasAllNeedsEveryRequiredBit) {
    Capability held = Capability::eWindow | Capability::eTray;
    EXPECT_TRUE(luau::hasAll(held, Capability::eNone));
    EXPECT_TRUE(luau::hasAll(held, Capability::eWindow));
    EXPECT_TRUE(luau::hasAll(held, held));
    EXPECT_FALSE(luau::hasAll(held, Capability::eWindow | Capability::eIpc));
    EXPECT_FALSE(luau::hasAll(Capability::eNone, Capability::eWindow));
}

TEST(Permissions, NarrowIsIntersection) {
    Capability parent = Capability::eWindow | Capability::eTray;
    EXPECT_EQ(
        luau::narrow(parent, Capability::eWindow | Capability::eEnv),
        Capability::eWindow
    );
    EXPECT_EQ(luau::narrow(parent, Capability::eNone), Capability::eNone);
    EXPECT_EQ(luau::narrow(parent, luau::kAllCapabilities), parent);
}

TEST(Permissions, UndeclaredCapabilitiesStayBlocked) {
    Fixture f(luau::kDefaultCapabilities);
    EXPECT_THAT(
        f.error(R"(Process.GetEnv("PATH"))"),
        HasSubstr("Cannot access. permission: \"env\"")
    );
    EXPECT_THAT(
        f.error(R"(Process.SetEnv("A", "b"))"), HasSubstr("permission: \"env\"")
    );
    EXPECT_THAT(
        f.error(R"(Process.Spawn({"/bin/echo", "x"}))"),
        HasSubstr("permission: \"process\"")
    );
    EXPECT_THAT(
        f.error(kGetShortcut),
        AllOf(
            HasSubstr("Cannot get service 'GlobalShortcut'"),
            HasSubstr("permission: \"shortcut\"")
        )
    );
    for (const char* call : kShortcutCalls)
        EXPECT_THAT(f.error(call, true), HasSubstr("permission: \"shortcut\"")) << call;
    EXPECT_THAT(
        f.error("GlobalShortcut.Triggered:Connect(function() end)", true),
        AllOf(HasSubstr("Cannot connect"), HasSubstr("permission: \"shortcut\""))
    );
    EXPECT_TRUE(f.fake.registered.empty());
    EXPECT_EQ(luau::library::processLiveChildren(), 0u);
}

TEST(Permissions, RemovingDefaultCapabilityBlocksIt) {
    Fixture noWorker(luau::kDefaultCapabilities & ~Capability::eWorker);
    EXPECT_THAT(
        noWorker.error("Worker.new('x')"),
        HasSubstr("Cannot access. permission: \"worker\"")
    );

    Fixture noRequire(luau::kDefaultCapabilities & ~Capability::eRequire);
    EXPECT_THAT(
        noRequire.error("require('x')"),
        HasSubstr("Cannot access. permission: \"require\"")
    );
}

TEST(Permissions, EnvAllowsOnlyEnvFunctions) {
    Fixture f(Capability::eEnv);
    EXPECT_EQ(
        f.run(R"(
            Process.SetEnv("VKLR_PERMISSION_TEST", "abc")
            print(Process.GetEnv("VKLR_PERMISSION_TEST"))
            Process.SetEnv("VKLR_PERMISSION_TEST", nil)
        )"),
        "abc\n"
    );
    EXPECT_THAT(
        f.error(R"(Process.Spawn({"/bin/echo", "x"}))"),
        HasSubstr("permission: \"process\"")
    );
    EXPECT_THAT(f.error(kGetShortcut), HasSubstr("Cannot get service"));
    EXPECT_THAT(
        f.error("GlobalShortcut:Register('Ctrl+Alt+K')", true),
        HasSubstr("permission: \"shortcut\"")
    );
}

TEST(Permissions, ProcessAllowsSpawnAndChildMembers) {
    Fixture f(Capability::eProcess);
    f.run(R"(
        local c = Process.Spawn({"/bin/echo", "hi"}, {Stdin = true})
        c:CloseStdin()
        c.Output:Connect(function(data) print("out=" .. data) end)
        c.Exited:Connect(function(code) print("exit=" .. code) end)
    )");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("out=hi"));
    EXPECT_THAT(out, HasSubstr("exit=0"));

    EXPECT_THAT(f.error(R"(Process.GetEnv("PATH"))"), HasSubstr("permission: \"env\""));
}

TEST(Permissions, ShortcutAllowsMethodsAndTriggered) {
    Fixture f(Capability::eShortcut);
    EXPECT_EQ(
        f.run(std::string(kGetShortcut) + R"(
            GlobalShortcut.Triggered:Connect(function() end)
            print(GlobalShortcut:Register('Ctrl+Alt+K'))
            print(GlobalShortcut:IsRegistered('Ctrl+Alt+K'))
            GlobalShortcut:Unregister('Ctrl+Alt+K')
            GlobalShortcut:UnregisterAll()
        )"),
        "true\ntrue\n"
    );
    EXPECT_THAT(f.error(R"(Process.GetEnv("PATH"))"), HasSubstr("permission: \"env\""));
}

TEST(Permissions, HasPermissionReportsEveryNameForDefaultBundle) {
    Fixture f(luau::kDefaultCapabilities);
    EXPECT_EQ(
        f.run(hasPermissionLine()),
        expectedLine([](Capability c) { return !outsideDefault(c); })
    );
}

TEST(Permissions, HasPermissionReportsEveryNameForAllAndNone) {
    Fixture all(luau::kAllCapabilities);
    EXPECT_EQ(all.run(hasPermissionLine()), expectedLine([](Capability) {
                  return true;
              }));

    Fixture none(Capability::eNone);
    EXPECT_EQ(none.run(hasPermissionLine()), expectedLine([](Capability) {
                  return false;
              }));
}

TEST(Permissions, HasPermissionRejectsBadArguments) {
    Fixture f(luau::kDefaultCapabilities);
    EXPECT_THAT(f.error("hasPermission('camera')"), HasSubstr("unknown permission"));
    EXPECT_THAT(f.error("hasPermission()"), HasSubstr("string expected"));
}

TEST(Permissions, CoroutinesAndRequiredModulesInherit) {
    fs::path base = fs::temp_directory_path() /
                    std::format(
                        "permissions_test_{}",
                        std::chrono::steady_clock::now().time_since_epoch().count()
                    );
    fs::create_directories(base);
    std::ofstream(base / "mod.luau")
        << "return { env = type(Process.GetEnv('PATH')), "
           "has = hasPermission('env') }";

    {
        Fixture f(luau::kDefaultCapabilities | Capability::eEnv);
        f.vfs = std::make_shared<VFS>(base);
        EXPECT_EQ(
            f.run(R"(
                local m = require('./mod')
                print(m.env, m.has)
                local co = coroutine.create(function()
                    return type(Process.GetEnv('PATH'))
                end)
                print(coroutine.resume(co))
                task.spawn(function() print(hasPermission('env')) end)
            )"),
            "string\ttrue\ntrue\tstring\ntrue\n"
        );
    }

    std::error_code ec;
    fs::remove_all(base, ec);
}

namespace {
    using Clock = std::chrono::steady_clock;

    int record(lua_State* L) {
        auto* log = static_cast<std::vector<std::string>*>(
            lua_tolightuserdata(L, lua_upvalueindex(1))
        );
        log->emplace_back(luaL_checkstring(L, 1));
        return 0;
    }

    struct WorkerFixture {
        fs::path base;
        std::vector<std::string> log;
        std::unique_ptr<luau::State> main;
        std::vector<luau::Environment> scripts;

        explicit WorkerFixture(Capability caps) {
            static std::atomic<int> counter = 0;
            base = fs::temp_directory_path() /
                   std::format(
                       "permissions_worker_{}_{}",
                       Clock::now().time_since_epoch().count(),
                       counter++
                   );
            fs::create_directories(base);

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

        ~WorkerFixture() {
            scripts.clear();
            main.reset();
            std::error_code ec;
            fs::remove_all(base, ec);
        }

        void write(const std::string& rel, const std::string& src) const {
            std::ofstream(base / rel) << src;
        }

        // 오류 메시지, 성공이면 빈 문자열
        std::string run(const std::string& src) {
            luau::Environment& env = scripts.emplace_back(*main);
            luau::sandbox(env);
            env.envData->vfs = std::make_shared<VFS>(base);
            try {
                luau::run::runLuau(*env, src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        bool waitLog(std::size_t n) {
            auto deadline = Clock::now() + 10s;
            auto& s = luau::TaskScheduler::getInstance();
            while (log.size() < n) {
                if (Clock::now() >= deadline)
                    return false;
                s.waitUntil(std::min(deadline, Clock::now() + 5ms));
                s.drain();
            }
            return true;
        }
    };

    constexpr const char* kReport =
        "Parent:Send(string.format('env=%s ipc=%s', "
        "tostring(hasPermission('env')), tostring(hasPermission('ipc'))))";

    std::string spawn(std::string_view options) {
        return std::format(
            "Worker.new('report'{}).OnMessage:Connect(record)", options
        );
    }
}

TEST(Permissions, WorkerPermissionsNarrowToRequested) {
    WorkerFixture f(luau::kDefaultCapabilities | Capability::eEnv);
    f.write("report.luau", kReport);
    ASSERT_EQ(f.run(spawn(", { Permissions = { 'worker', 'env' } }")), "");
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "env=true ipc=false");
}

TEST(Permissions, WorkerPermissionsCannotExceedCaller) {
    WorkerFixture f(luau::kDefaultCapabilities);
    f.write("report.luau", kReport);
    ASSERT_EQ(
        f.run(spawn(", { Permissions = { 'worker', 'env', 'ipc' } }")), ""
    );
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "env=false ipc=true");
}

TEST(Permissions, WorkerWithoutPermissionsOptionKeepsCallerMask) {
    WorkerFixture f(luau::kDefaultCapabilities | Capability::eEnv);
    f.write("report.luau", kReport);
    ASSERT_EQ(f.run(spawn("")), "");
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "env=true ipc=true");
}

TEST(Permissions, NestedWorkerCannotRegainDroppedPermission) {
    WorkerFixture f(luau::kDefaultCapabilities);
    f.write("report.luau", kReport);
    f.write(
        "outer.luau",
        "Worker.new('report', { Permissions = { 'worker', 'ipc' } })"
        ".OnMessage:Connect(function(v) Parent:Send(v) end)"
    );
    ASSERT_EQ(
        f.run(
            "Worker.new('outer', { Permissions = { 'worker' } })"
            ".OnMessage:Connect(record)"
        ),
        ""
    );
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_EQ(f.log[0], "env=false ipc=false");
}

TEST(Permissions, WorkerRejectsUnknownPermissionName) {
    WorkerFixture f(luau::kDefaultCapabilities);
    f.write("report.luau", kReport);
    EXPECT_THAT(
        f.run(spawn(", { Permissions = { 'worker', 'camera' } }")),
        AllOf(HasSubstr("invalid argument #2"), HasSubstr("camera"))
    );
    EXPECT_EQ(luau::worker::runningWorkers(*f.main), 0u);
}
