module;
#include <lua.h>
#include <lualib.h>

export module luau:library.process;
import :common;
import :taskScheduler;
import :object.event;
import logger;

import std;

export namespace luau::library {
    struct SpawnSpec {
        std::vector<std::string> args;
        std::optional<std::string> cwd;
        // nullopt 값은 제거
        std::vector<std::pair<std::string, std::optional<std::string>>> env;
        bool hasEnv = false;
        bool stdinPipe = false;
        bool mergeStderr = false;
    };

    // read, write, closeStdin은 IO 스레드에서만. wait, kill은 호출자가
    // 직렬화. 소멸은 IO 스레드 join 뒤
    class ChildProcess {
       public:
        virtual ~ChildProcess() = default;
        virtual std::int64_t pid() const = 0;
        // 0은 아직 데이터 없음, nullopt는 끝 또는 오류
        virtual std::optional<std::size_t>
        read(bool isStderr, std::span<char> buf) = 0;
        // nullopt는 자식이 stdin을 닫음
        virtual std::optional<std::size_t> write(std::string_view data) = 0;
        virtual void closeStdin() = 0;
        virtual bool kill(bool force) = 0;
        // block이 false면 아직 안 끝났을 때 nullopt
        virtual std::optional<int> wait(bool block) = 0;
    };

    // 모든 State의 스레드에서 동시에 불림
    class ProcessBackend {
       public:
        virtual ~ProcessBackend() = default;
        // 실패하면 std::runtime_error
        virtual std::unique_ptr<ChildProcess> spawn(const SpawnSpec& spec) = 0;
        virtual std::optional<std::string> getEnv(const char* name) = 0;
        // 실패 사유. value가 nullopt면 제거
        virtual std::optional<std::string> setEnv(
            const std::string& name, const std::optional<std::string>& value
        ) = 0;
    };

    // 모든 State보다 오래 살아야 함
    void setProcessBackend(ProcessBackend* backend);

    // 엔진은 OS API를 직접 못 써서 platform/이 시작할 때 넣음. 없으면 0
    void setProcessId(std::int64_t pid);

    // 전역 Process. 같은 State에 한 번만
    void registerProcess(lua_State* L);

    // 자식 출력 중 소유 State가 아직 전달하지 않은 바이트 합
    std::size_t processQueuedBytes();
    std::size_t processLiveChildren();

    // Process.Cwd 값. 끝 구분자 없음 (루트 제외)
    std::optional<std::string> currentDirectory();

    namespace process {
        inline constexpr std::size_t kChunkSize = 64 * 1024;
        inline constexpr std::size_t kMaxQueuedBytes = 1024 * 1024;
        inline constexpr std::size_t kMaxStdinBytes = 8 * 1024 * 1024;
        inline constexpr std::size_t kMaxChildren = 64;
        inline constexpr std::size_t kMaxArgs = 4096;
        inline constexpr Capability kEnvCap = Capability::eEnv;
        inline constexpr Capability kSpawnCap = Capability::eProcess;
    }
}

namespace {
    using luau::TaskScheduler;
    using luau::library::SpawnSpec;
    namespace limits = luau::library::process;

    constinit std::atomic<std::int64_t> currentPid{0};
    constinit std::atomic<luau::library::ProcessBackend*> processBackend{
        nullptr
    };

    luau::library::ProcessBackend& backend() {
        return *processBackend.load();
    }

    struct Child {
        // 소유 State의 스케줄러. 그 State가 닫히기 전에 IO 스레드 join
        TaskScheduler* scheduler;
        std::unique_ptr<luau::library::ChildProcess> proc;
        std::int64_t pid = 0;
        lua_State* main = nullptr;
        bool stdinPipe = false;
        bool mergeStderr = false;

        // 소유 State 스레드에서만 접근
        bool running = true;
        std::optional<int> exitCode;
        bool stdinClosedByScript = false;

        luau::Event output;
        luau::Event exited;

        explicit Child(TaskScheduler& s)
            : scheduler(&s),
              output(s),
              exited(s) {}

        // 아래는 m으로 보호. proc의 Wait, Kill도 m 안에서만
        std::mutex m;
        std::condition_variable cv;
        std::string stdinBuffer;
        bool closeStdin = false;
        bool stop = false;
        bool reaped = false;
        bool wake = false;

        std::atomic<std::size_t> queued{0};
        std::thread io;

        ~Child() {
            shutdown();
            scheduler->cancelOwner(this);
        }

        void notify() {
            {
                std::scoped_lock lock(m);
                wake = true;
            }
            cv.notify_one();
        }

        // 소유 State 스레드. IO 스레드가 강제 종료와 회수 후 끝남
        void shutdown() {
            {
                std::scoped_lock lock(m);
                stop = true;
                wake = true;
            }
            cv.notify_one();
            if (io.joinable()) {
                io.join();
                return;
            }

            std::scoped_lock lock(m);
            if (proc && !reaped) {
                proc->kill(true);
                proc->wait(true);
                reaped = true;
            }
        }

        bool kill(bool force) {
            std::scoped_lock lock(m);
            if (reaped)
                return false;
            return proc->kill(force);
        }

        void runIo(std::weak_ptr<Child> self);
    };

    // 모든 State가 공유. 항목의 Child는 소유 State 스레드에서만 사용
    std::mutex childrenMutex;

    std::vector<std::shared_ptr<Child>>& children() {
        static std::vector<std::shared_ptr<Child>> v;
        return v;
    }

    void reap(const std::shared_ptr<Child>& c) {
        {
            std::scoped_lock lock(childrenMutex);
            auto& list = children();
            auto it = std::ranges::find(list, c);
            if (it == list.end())
                return;
            list.erase(it);
        }
        if (c->io.joinable())
            c->io.join();
    }

    void Child::runIo(std::weak_ptr<Child> self) {
        bool in = stdinPipe;
        bool out = true;
        bool err = !mergeStderr;

        std::string writing;
        std::vector<char> buf(limits::kChunkSize);
        auto idle = std::chrono::milliseconds(1);
        TaskScheduler& scheduler = *this->scheduler;

        auto readFrom = [&](bool& open, bool isStderr) {
            if (!open || queued.load() >= limits::kMaxQueuedBytes)
                return false;

            std::optional<std::size_t> read = proc->read(isStderr, buf);
            if (!read)
                open = false;
            if (!read || *read == 0)
                return false;
            std::size_t n = *read;

            queued += n;
            output.fire(std::string(buf.data(), n), isStderr);
            // fire가 넣은 전달 작업 뒤에 실행: 전달된 만큼 읽기 재개
            scheduler.post(
                [self, n] {
                    if (auto c = self.lock()) {
                        c->queued -= n;
                        c->notify();
                    }
                },
                this
            );
            return true;
        };

        while (true) {
            bool progress = false;
            bool wantClose = false;
            {
                std::scoped_lock lock(m);
                if (stop)
                    break;
                if (in) {
                    writing += stdinBuffer;
                    stdinBuffer.clear();
                } else {
                    stdinBuffer.clear();
                }
                wantClose = closeStdin;
            }

            if (in && !writing.empty()) {
                std::optional<std::size_t> n = proc->write(writing);
                if (!n) {
                    writing.clear();
                    proc->closeStdin();
                    in = false;
                } else if (*n > 0) {
                    writing.erase(0, *n);
                    progress = true;
                }
            }
            if (in && wantClose && writing.empty()) {
                proc->closeStdin();
                in = false;
            }

            progress |= readFrom(out, false);
            progress |= readFrom(err, true);

            if (!out && !err) {
                std::optional<int> status;
                {
                    std::scoped_lock lock(m);
                    status = proc->wait(false);
                    if (status)
                        reaped = true;
                }
                if (status) {
                    int code = *status;
                    // 상태 갱신, Exited 전달, 회수 순서 (FIFO)
                    scheduler.post(
                        [self, code] {
                            if (auto c = self.lock()) {
                                c->running = false;
                                c->exitCode = code;
                            }
                        },
                        this
                    );
                    exited.fire(code);
                    scheduler.post(
                        [self] {
                            auto c = self.lock();
                            if (!c)
                                return;
                            // 앞선 fire는 전달됨. 핸들러가 잡은 Child 순환 해제
                            for (const luau::Event* e :
                                 {&c->output, &c->exited}) {
                                e->disconnectAll();
                                e->disconnectAllLater();
                            }
                            reap(c);
                        },
                        this
                    );
                    return;
                }
            }

            if (progress) {
                idle = std::chrono::milliseconds(1);
                continue;
            }

            std::unique_lock lock(m);
            cv.wait_for(lock, idle, [&] { return wake || stop; });
            wake = false;
            idle = std::min(idle * 2, std::chrono::milliseconds(8));
        }

        if (in)
            proc->closeStdin();

        std::scoped_lock lock(m);
        if (!reaped) {
            proc->kill(true);
            proc->wait(true);
            reaped = true;
        }
    }

    // 창 없는 앱이 자식보다 먼저 끝나지 않게 예약 작업 유지
    void keepAlive(std::weak_ptr<Child> weak) {
        auto c = weak.lock();
        if (!c)
            return;
        c->scheduler->postDelayed(
            std::chrono::milliseconds(50),
            [weak] {
                if (auto c = weak.lock(); c && c->running)
                    keepAlive(weak);
            },
            c.get()
        );
    }

    void closeChildrenOf(lua_State* main) {
        std::vector<std::shared_ptr<Child>> mine;
        {
            std::scoped_lock lock(childrenMutex);
            auto& list = children();
            for (auto& c : list)
                if (c->main == main)
                    mine.push_back(c);
            std::erase_if(list, [&](const auto& c) { return c->main == main; });
        }

        for (auto& c : mine) {
            c->shutdown();
            c->running = false;
        }
    }

    void ensureCloseHook() {
        static const int key = 0;
        [[maybe_unused]] static const bool added = [] {
            luau::addStateCloseHook(&key, closeChildrenOf, true);
            return true;
        }();
    }

    bool hasNul(std::string_view s) {
        return s.find('\0') != std::string_view::npos;
    }

    std::string checkedString(lua_State* L, int idx, const std::string& what) {
        if (lua_type(L, idx) != LUA_TSTRING)
            throw std::invalid_argument(what + " must be a string");
        std::size_t len;
        const char* s = lua_tolstring(L, idx, &len);
        std::string out(s, len);
        if (hasNul(out))
            throw std::invalid_argument(what + " must not contain NUL");
        return out;
    }

    void validateEnvName(const std::string& name) {
        if (name.empty() || name.find('=') != std::string::npos || hasNul(name))
            throw std::invalid_argument(
                std::format("invalid environment variable name '{}'", name)
            );
    }

    SpawnSpec parseSpawn(lua_State* L) {
        SpawnSpec spec;

        if (lua_type(L, 1) != LUA_TTABLE)
            throw std::invalid_argument(
                "Process.Spawn: command must be an array of strings"
            );
        int n = lua_objlen(L, 1);
        if (n < 1)
            throw std::invalid_argument("Process.Spawn: command is empty");
        if (static_cast<std::size_t>(n) > limits::kMaxArgs)
            throw std::invalid_argument("Process.Spawn: too many arguments");

        for (int i = 1; i <= n; i++) {
            lua_rawgeti(L, 1, i);
            spec.args.push_back(
                checkedString(L, -1, std::format("command[{}]", i))
            );
            lua_pop(L, 1);
        }
        if (spec.args[0].empty())
            throw std::invalid_argument("Process.Spawn: command[1] is empty");

        int t = lua_type(L, 2);
        if (t == LUA_TNIL || t == LUA_TNONE)
            return spec;
        if (t != LUA_TTABLE)
            throw std::invalid_argument("Process.Spawn: options must be a table");

        lua_pushnil(L);
        while (lua_next(L, 2)) {
            if (lua_type(L, -2) != LUA_TSTRING)
                throw std::invalid_argument("options keys must be strings");
            std::string key = lua_tostring(L, -2);

            if (key == "Cwd") {
                spec.cwd = checkedString(L, -1, "options.Cwd");
            } else if (key == "Stdin" || key == "MergeStderr") {
                if (lua_type(L, -1) != LUA_TBOOLEAN)
                    throw std::invalid_argument(
                        std::format("options.{} must be a boolean", key)
                    );
                (key == "Stdin" ? spec.stdinPipe : spec.mergeStderr) =
                    lua_toboolean(L, -1) != 0;
            } else if (key == "Env") {
                if (lua_type(L, -1) != LUA_TTABLE)
                    throw std::invalid_argument("options.Env must be a table");
                spec.hasEnv = true;
                int envIdx = lua_gettop(L);
                lua_pushnil(L);
                while (lua_next(L, envIdx)) {
                    std::string name = checkedString(L, -2, "options.Env key");
                    validateEnvName(name);
                    std::optional<std::string> value;
                    if (lua_type(L, -1) == LUA_TBOOLEAN && !lua_toboolean(L, -1))
                        value = std::nullopt;
                    else
                        value = checkedString(
                            L, -1, std::format("options.Env.{}", name)
                        );
                    spec.env.emplace_back(std::move(name), std::move(value));
                    lua_pop(L, 1);
                }
            } else {
                throw std::invalid_argument(
                    std::format("unknown option '{}'", key)
                );
            }
            lua_pop(L, 1);
        }
        return spec;
    }

    constexpr const char* kChildMeta = "vkluau.Process.Child";

    struct ChildHandle {
        std::shared_ptr<Child> child;
    };

    Child& checkChild(lua_State* L, int idx) {
        auto* h = static_cast<ChildHandle*>(luaL_checkudata(L, idx, kChildMeta));
        return *h->child;
    }

    int childWrite(lua_State* L) {
        Child& c = checkChild(L, 1);
        std::size_t len;
        const char* data = luaL_checklstring(L, 2, &len);

        if (!c.stdinPipe)
            luaL_error(L, "Child:Write: spawned without Stdin = true");
        if (c.stdinClosedByScript)
            luaL_error(L, "Child:Write: stdin is closed");
        if (!c.running) {
            lua_pushboolean(L, false);
            return 1;
        }

        bool full;
        {
            std::scoped_lock lock(c.m);
            full = c.stdinBuffer.size() + len > limits::kMaxStdinBytes;
            if (!full) {
                c.stdinBuffer.append(data, len);
                c.wake = true;
            }
        }
        if (full)
            luaL_error(L, "Child:Write: stdin buffer is full");
        c.cv.notify_one();

        lua_pushboolean(L, true);
        return 1;
    }

    int childCloseStdin(lua_State* L) {
        Child& c = checkChild(L, 1);
        c.stdinClosedByScript = true;
        {
            std::scoped_lock lock(c.m);
            c.closeStdin = true;
            c.wake = true;
        }
        c.cv.notify_one();
        return 0;
    }

    int childKill(lua_State* L) {
        Child& c = checkChild(L, 1);
        bool force = lua_toboolean(L, 2) != 0;
        lua_pushboolean(L, c.running && c.kill(force));
        return 1;
    }

    // upvalue 1: 메서드 테이블
    int childIndex(lua_State* L) {
        Child& c = checkChild(L, 1);
        const char* key = luaL_checkstring(L, 2);

        if (std::strcmp(key, "Pid") == 0) {
            lua_pushnumber(L, static_cast<double>(c.pid));
        } else if (std::strcmp(key, "Running") == 0) {
            lua_pushboolean(L, c.running);
        } else if (std::strcmp(key, "ExitCode") == 0) {
            if (c.exitCode)
                lua_pushinteger(L, *c.exitCode);
            else
                lua_pushnil(L);
        } else if (std::strcmp(key, "Output") == 0) {
            c.output.pushLuau(L, "Output", limits::kSpawnCap);
        } else if (std::strcmp(key, "Exited") == 0) {
            c.exited.pushLuau(L, "Exited", limits::kSpawnCap);
        } else {
            lua_pushstring(L, key);
            lua_rawget(L, lua_upvalueindex(1));
            if (lua_isnil(L, -1))
                luaL_error(L, "'%s' is not a valid member of Child", key);
        }
        return 1;
    }

    void destroyChildHandle(lua_State*, void* p) {
        std::destroy_at(static_cast<ChildHandle*>(p));
    }

    void pushChild(lua_State* L, std::shared_ptr<Child> child) {
        std::construct_at(
            static_cast<ChildHandle*>(
                lua_newuserdatadtor(L, sizeof(ChildHandle), destroyChildHandle)
            ),
            ChildHandle{std::move(child)}
        );

        if (luaL_newmetatable(L, kChildMeta)) {
            static constexpr luau::funcRegInfo kMethods[] = {
                {"Write", limits::kSpawnCap, childWrite},
                {"CloseStdin", limits::kSpawnCap, childCloseStdin},
                {"Kill", limits::kSpawnCap, childKill},
            };
            lua_newtable(L);
            for (const auto& f : kMethods) {
                lua_pushinteger(L, luau::encodeRequirement(f.cap));
                lua_pushcfunction(L, f.func, f.name.data());
                lua_pushcclosure(L, &luau::securityWrapper, f.name.data(), 2);
                lua_setfield(L, -2, f.name.data());
            }
            lua_setreadonly(L, -1, true);
            lua_pushcclosure(L, childIndex, "__index", 1);
            lua_setfield(L, -2, "__index");

            lua_pushcfunction(
                L,
                [](lua_State* L) -> int {
                    luaL_error(L, "Child is read-only");
                    return 0;
                },
                "__newindex"
            );
            lua_setfield(L, -2, "__newindex");

            lua_pushstring(L, "Child");
            lua_setfield(L, -2, "__type");
            lua_pushstring(L, "The metatable is locked");
            lua_setfield(L, -2, "__metatable");
            lua_setreadonly(L, -1, true);
        }
        lua_setmetatable(L, -2);
    }

    int lSpawn(lua_State* L) {
        SpawnSpec spec = parseSpawn(L);

        {
            std::scoped_lock lock(childrenMutex);
            if (children().size() >= limits::kMaxChildren)
                throw std::runtime_error(
                    "Process.Spawn: too many running children"
                );
        }

        std::unique_ptr<luau::library::ChildProcess> proc =
            backend().spawn(spec);

        TaskScheduler& scheduler = luau::schedulerOf(L);
        auto child = std::make_shared<Child>(scheduler);
        child->pid = proc->pid();
        child->proc = std::move(proc);
        child->main = lua_mainthread(L);
        child->stdinPipe = spec.stdinPipe;
        child->mergeStderr = spec.mergeStderr;

        ensureCloseHook();
        {
            std::scoped_lock lock(childrenMutex);
            children().push_back(child);
        }
        // 지연 시작: 같은 실행 구간에서 Connect한 핸들러가 첫 출력부터 받음
        scheduler.post(
            [weak = std::weak_ptr<Child>(child)] {
                auto c = weak.lock();
                if (!c)
                    return;
                {
                    std::scoped_lock lock(c->m);
                    if (c->stop)
                        return;
                }
                c->io = std::thread([raw = c.get(), weak] { raw->runIo(weak); });
            },
            child.get()
        );
        keepAlive(child);

        pushChild(L, std::move(child));
        return 1;
    }

    int lGetEnv(lua_State* L) {
        const char* name = luaL_checkstring(L, 1);
        std::optional<std::string> value = backend().getEnv(name);
        if (value)
            lua_pushlstring(L, value->data(), value->size());
        else
            lua_pushnil(L);
        return 1;
    }

    int lSetEnv(lua_State* L) {
        std::string name = checkedString(L, 1, "Process.SetEnv: name");
        validateEnvName(name);

        std::optional<std::string> value;
        if (!lua_isnoneornil(L, 2))
            value = checkedString(L, 2, "Process.SetEnv: value");

        if (std::optional<std::string> error = backend().setEnv(name, value))
            throw std::runtime_error(std::format("Process.SetEnv: {}", *error));
        return 0;
    }

    int processIndex(lua_State* L) {
        const char* key = luaL_checkstring(L, 2);
        if (std::strcmp(key, "Cwd") != 0)
            luaL_error(L, "'%s' is not a valid member of Process", key);

        std::optional<std::string> cwd = luau::library::currentDirectory();
        if (cwd)
            lua_pushlstring(L, cwd->data(), cwd->size());
        else
            lua_pushnil(L);
        return 1;
    }
}

std::optional<std::string> luau::library::currentDirectory() {
    std::error_code ec;
    std::u8string u = std::filesystem::current_path(ec).u8string();
    if (ec)
        return std::nullopt;
    std::string out(u.begin(), u.end());
    std::size_t len = out.size();
    // 루트("/", "C:\")가 아니면 끝 구분자 제거
    if (len > 1 && (out[len - 1] == '/' || out[len - 1] == '\\') &&
        out[len - 2] != ':')
        out.pop_back();
    return out;
}

void luau::library::setProcessBackend(ProcessBackend* backend) {
    processBackend = backend;
}

void luau::library::setProcessId(std::int64_t pid) {
    currentPid = pid;
}

std::size_t luau::library::processQueuedBytes() {
    std::scoped_lock lock(childrenMutex);
    std::size_t total = 0;
    for (const auto& c : children())
        total += c->queued.load();
    return total;
}

std::size_t luau::library::processLiveChildren() {
    std::scoped_lock lock(childrenMutex);
    return children().size();
}

void luau::library::registerProcess(lua_State* L) {
    if (!processBackend.load())
        throw std::logic_error(
            "registerProcess: setProcessBackend not called"
        );
    static constexpr funcRegInfo kMethods[] = {
        {"GetEnv", limits::kEnvCap, lGetEnv},
        {"SetEnv", limits::kEnvCap, lSetEnv},
        {"Spawn", limits::kSpawnCap, lSpawn},
    };

    lua_newtable(L);
    for (const auto& f : kMethods) {
        lua_pushinteger(L, luau::encodeRequirement(f.cap));
        lua_pushcfunction(L, f.func, f.name.data());
        lua_pushcclosure(L, &luau::securityWrapper, f.name.data(), 2);
        lua_setfield(L, -2, f.name.data());
    }
    lua_pushnumber(L, static_cast<double>(currentPid.load()));
    lua_setfield(L, -2, "Pid");

    lua_newtable(L);
    lua_pushcfunction(L, processIndex, "__index");
    lua_setfield(L, -2, "__index");
    lua_pushstring(L, "The metatable is locked");
    lua_setfield(L, -2, "__metatable");
    lua_setreadonly(L, -1, true);
    lua_setmetatable(L, -2);

    lua_setreadonly(L, -1, true);
    lua_setglobal(L, "Process");
}
