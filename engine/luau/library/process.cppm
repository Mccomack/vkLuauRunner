module;
#include <SDL3/SDL.h>
#include <lua.h>
#include <lualib.h>

export module luau:library.process;
import :common;
import :taskScheduler;
import :object.event;
import logger;

import std;

export namespace luau::library {
    // 엔진은 OS API를 직접 못 써서 platform/이 시작할 때 넣음. 없으면 0
    void setProcessId(std::int64_t pid);

    // 전역 Process. 같은 State에 한 번만
    void registerProcess(lua_State* L);

    // 자식 출력 중 소유 State가 아직 전달하지 않은 바이트 합
    std::size_t processQueuedBytes();
    std::size_t processLiveChildren();

    namespace process {
        inline constexpr std::size_t kChunkSize = 64 * 1024;
        inline constexpr std::size_t kMaxQueuedBytes = 1024 * 1024;
        inline constexpr std::size_t kMaxStdinBytes = 8 * 1024 * 1024;
        inline constexpr std::size_t kMaxChildren = 64;
        inline constexpr std::size_t kMaxArgs = 4096;
        inline constexpr SecurityType kEnvLevel = SecurityType::ePlugin;
        inline constexpr SecurityType kSpawnLevel = SecurityType::eEngineScript;
        inline constexpr Capability kEnvCap = Capability::eEnv;
        inline constexpr Capability kSpawnCap = Capability::eProcess;
    }
}

namespace {
    using luau::SecurityType;
    using luau::TaskScheduler;
    namespace limits = luau::library::process;

    constinit std::atomic<std::int64_t> currentPid{0};

    struct SpawnSpec {
        std::vector<std::string> args;
        std::optional<std::string> cwd;
        // nullopt 값은 제거
        std::vector<std::pair<std::string, std::optional<std::string>>> env;
        bool hasEnv = false;
        bool stdinPipe = false;
        bool mergeStderr = false;
    };

    struct Child {
        // 소유 State의 스케줄러. 그 State가 닫히기 전에 IO 스레드 join
        TaskScheduler* scheduler;
        SDL_Process* proc = nullptr;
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
            if (proc)
                SDL_DestroyProcess(proc);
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
                SDL_KillProcess(proc, true);
                int code = 0;
                SDL_WaitProcess(proc, true, &code);
                reaped = true;
            }
        }

        bool kill(bool force) {
            std::scoped_lock lock(m);
            if (reaped)
                return false;
            return SDL_KillProcess(proc, force);
        }

        void runIo(std::weak_ptr<Child> self);
    };

    // 모든 State가 공유. 항목의 Child는 소유 State 스레드에서만 사용
    std::mutex childrenMutex;

    std::vector<std::shared_ptr<Child>>& children() {
        static std::vector<std::shared_ptr<Child>> v;
        return v;
    }

    // getenv, setenv 동시 호출 보호. SDL 전역 환경의 지연 생성도 포함
    std::mutex envMutex;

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
        SDL_IOStream* in = stdinPipe ? SDL_GetProcessInput(proc) : nullptr;
        SDL_IOStream* out = SDL_GetProcessOutput(proc);
        SDL_IOStream* err = mergeStderr
                                ? nullptr
                                : static_cast<SDL_IOStream*>(SDL_GetPointerProperty(
                                      SDL_GetProcessProperties(proc),
                                      SDL_PROP_PROCESS_STDERR_POINTER,
                                      nullptr
                                  ));

        std::string writing;
        std::vector<char> buf(limits::kChunkSize);
        auto idle = std::chrono::milliseconds(1);
        TaskScheduler& scheduler = *this->scheduler;

        auto readFrom = [&](SDL_IOStream*& s, bool isStderr) {
            if (!s || queued.load() >= limits::kMaxQueuedBytes)
                return false;

            std::size_t n = SDL_ReadIO(s, buf.data(), buf.size());
            if (n == 0) {
                SDL_IOStatus st = SDL_GetIOStatus(s);
                if (st == SDL_IO_STATUS_EOF || st == SDL_IO_STATUS_ERROR)
                    s = nullptr;
                return false;
            }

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
                std::size_t n = SDL_WriteIO(in, writing.data(), writing.size());
                if (n > 0) {
                    writing.erase(0, n);
                    progress = true;
                } else if (SDL_GetIOStatus(in) == SDL_IO_STATUS_ERROR) {
                    // 자식이 stdin을 닫음
                    writing.clear();
                    SDL_CloseIO(in);
                    in = nullptr;
                }
            }
            if (in && wantClose && writing.empty()) {
                SDL_CloseIO(in);
                in = nullptr;
            }

            progress |= readFrom(out, false);
            progress |= readFrom(err, true);

            if (!out && !err) {
                int code = 0;
                bool done;
                {
                    std::scoped_lock lock(m);
                    done = SDL_WaitProcess(proc, false, &code);
                    if (done)
                        reaped = true;
                }
                if (done) {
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
            SDL_CloseIO(in);

        std::scoped_lock lock(m);
        if (!reaped) {
            SDL_KillProcess(proc, true);
            int code = 0;
            SDL_WaitProcess(proc, true, &code);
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

    // 현재 SDL 환경(SetEnv 반영) 복사 뒤 덮어씀
    SDL_Environment* buildEnvironment(const SpawnSpec& spec) {
        SDL_Environment* env = SDL_CreateEnvironment(false);
        if (!env)
            throw std::runtime_error(SDL_GetError());

        std::unique_lock lock(envMutex);
        if (char** vars = SDL_GetEnvironmentVariables(SDL_GetEnvironment())) {
            for (char** p = vars; *p; p++) {
                std::string_view entry(*p);
                // Windows의 "=C:=C:\..." 항목은 이름이 '='로 시작
                std::size_t eq = entry.find('=', 1);
                if (eq == std::string_view::npos)
                    continue;
                std::string name(entry.substr(0, eq));
                std::string value(entry.substr(eq + 1));
                SDL_SetEnvironmentVariable(env, name.c_str(), value.c_str(), true);
            }
            SDL_free(vars);
        }
        lock.unlock();

        for (const auto& [name, value] : spec.env) {
            if (value)
                SDL_SetEnvironmentVariable(env, name.c_str(), value->c_str(), true);
            else
                SDL_UnsetEnvironmentVariable(env, name.c_str());
        }
        return env;
    }

    SDL_Process* startProcess(const SpawnSpec& spec) {
        std::vector<const char*> argv;
        for (const std::string& a : spec.args)
            argv.push_back(a.c_str());
        argv.push_back(nullptr);

        SDL_Environment* env = spec.hasEnv ? buildEnvironment(spec) : nullptr;

        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(
            props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data()
        );
        if (env)
            SDL_SetPointerProperty(
                props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env
            );
        if (spec.cwd)
            SDL_SetStringProperty(
                props,
                SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING,
                spec.cwd->c_str()
            );
        SDL_SetNumberProperty(
            props,
            SDL_PROP_PROCESS_CREATE_STDIN_NUMBER,
            spec.stdinPipe ? SDL_PROCESS_STDIO_APP : SDL_PROCESS_STDIO_NULL
        );
        SDL_SetNumberProperty(
            props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP
        );
        if (spec.mergeStderr)
            SDL_SetBooleanProperty(
                props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true
            );
        else
            SDL_SetNumberProperty(
                props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_APP
            );

        SDL_Process* proc = SDL_CreateProcessWithProperties(props);
        std::string error = proc ? "" : SDL_GetError();
        SDL_DestroyProperties(props);
        if (env)
            SDL_DestroyEnvironment(env);

        if (!proc)
            throw std::runtime_error(
                std::format("cannot start '{}': {}", spec.args[0], error)
            );
        return proc;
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
            c.output.pushLuau(
                L, "Output", limits::kSpawnLevel, limits::kSpawnCap
            );
        } else if (std::strcmp(key, "Exited") == 0) {
            c.exited.pushLuau(
                L, "Exited", limits::kSpawnLevel, limits::kSpawnCap
            );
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
                {"Write", limits::kSpawnLevel, childWrite, limits::kSpawnCap},
                {"CloseStdin",
                 limits::kSpawnLevel,
                 childCloseStdin,
                 limits::kSpawnCap},
                {"Kill", limits::kSpawnLevel, childKill, limits::kSpawnCap},
            };
            lua_newtable(L);
            for (const auto& f : kMethods) {
                lua_pushinteger(L, luau::encodeRequirement(f.reqLevel, f.cap));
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

        SDL_Process* proc = startProcess(spec);

        TaskScheduler& scheduler = luau::schedulerOf(L);
        auto child = std::make_shared<Child>(scheduler);
        child->proc = proc;
        child->pid = SDL_GetNumberProperty(
            SDL_GetProcessProperties(proc), SDL_PROP_PROCESS_PID_NUMBER, 0
        );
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
        std::optional<std::string> value;
        {
            std::scoped_lock lock(envMutex);
            if (const char* v =
                    SDL_GetEnvironmentVariable(SDL_GetEnvironment(), name))
                value = v;
        }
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

        bool ok;
        {
            std::scoped_lock lock(envMutex);
            SDL_Environment* env = SDL_GetEnvironment();
            ok = value ? SDL_SetEnvironmentVariable(
                             env, name.c_str(), value->c_str(), true
                         )
                       : SDL_UnsetEnvironmentVariable(env, name.c_str());
        }
        if (!ok)
            throw std::runtime_error(
                std::format("Process.SetEnv: {}", SDL_GetError())
            );
        return 0;
    }

    int processIndex(lua_State* L) {
        const char* key = luaL_checkstring(L, 2);
        if (std::strcmp(key, "Cwd") != 0)
            luaL_error(L, "'%s' is not a valid member of Process", key);

        char* cwd = SDL_GetCurrentDirectory();
        if (!cwd) {
            lua_pushnil(L);
            return 1;
        }
        std::size_t len = std::strlen(cwd);
        // 루트("/", "C:\")가 아니면 끝 구분자 제거
        if (len > 1 && (cwd[len - 1] == '/' || cwd[len - 1] == '\\') &&
            cwd[len - 2] != ':')
            len--;
        lua_pushlstring(L, cwd, len);
        SDL_free(cwd);
        return 1;
    }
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
    static constexpr funcRegInfo kMethods[] = {
        {"GetEnv", limits::kEnvLevel, lGetEnv, limits::kEnvCap},
        {"SetEnv", limits::kEnvLevel, lSetEnv, limits::kEnvCap},
        {"Spawn", limits::kSpawnLevel, lSpawn, limits::kSpawnCap},
    };

    lua_newtable(L);
    for (const auto& f : kMethods) {
        lua_pushinteger(L, luau::encodeRequirement(f.reqLevel, f.cap));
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
