module;
#include <lua.h>
#include <lualib.h>

export module luau:library.worker;
import :common;
import :state;
import :taskScheduler;
import :runfile;
import :object._enum;
import :object.event;
import :object.registry;
import :library.value;
import :library.task;
import :library.platform;
import :library.process;
import :library.net;
import :library.fs;
import :library.path;
import :library.ipc;
import :global.print;
import :global.permission;
import :global.require;
import profiler;
import profilerPause;
import property;
import osinfo;
import vfs;

import std;

export namespace luau::worker {
    inline constexpr std::size_t kMaxWorkers = 256;
    inline constexpr std::size_t kMaxQueuedBytes = std::size_t{1} << 30;
    inline constexpr Capability kCap = Capability::eWorker;
    inline constexpr value::Limits kLimits{
        .who = "Worker",
        .maxDepth = 32,
        .maxEntries = std::size_t{1} << 20,
        .maxBytes = std::size_t{64} << 20,
    };

    inline constexpr int kExitOk = 0;
    inline constexpr int kExitError = 1;
    inline constexpr int kExitTerminated = 2;

    // 전역 Worker. 워커 State에도 넣어 중첩 허용
    void registerWorker(lua_State* L);

    // 이 State가 만든 워커 중 OnExit 전달 전인 수
    std::size_t runningWorkers(lua_State* main);

    // 소멸 전 WorkerHandle 수. 테스트용
    std::size_t liveHandles();

    // main이 만든 워커를 모두 멈추고 끝날 때까지 대기. State 닫기 전 종료용
    void closeWorkers(lua_State* main);
}

namespace {
    using luau::Event;
    using luau::Host;
    using luau::TaskScheduler;
    using luau::value::Message;
    namespace worker = luau::worker;

    // 루트 State와 그 아래 모든 워커가 공유
    struct Group {
        std::atomic<std::size_t> live{0};
    };

    struct Handle;

    struct Shared {
        // 스레드 시작 전에 정하고 이후 불변
        std::string name;
        std::string path;
        std::string source;
        std::shared_ptr<VFS> vfs;
        luau::Capability capabilities = luau::Capability::eNone;
        std::shared_ptr<Group> group;
        TaskScheduler* parentScheduler = nullptr;
        lua_State* parentMain = nullptr;
        std::weak_ptr<Handle> handle;

        TaskScheduler scheduler;

        // 워커 스레드에서만 접근
        Event* inbox = nullptr;

        // 아래는 m으로 보호. L, host는 워커 State가 살아 있는 동안만
        mutable std::mutex m;
        lua_State* L = nullptr;
        Host* host = nullptr;
        bool stopRequested = false;
        bool exited = false;
        std::size_t toWorkerBytes = 0;
        std::size_t toParentBytes = 0;

        bool running() const {
            std::scoped_lock lock(m);
            return !exited && !stopRequested;
        }

    };

    // 워커 스레드 전용
    thread_local profiler::PauseGate::Seat* currentSeat = nullptr;

    // 정지 중이면 대기, 종료 요청이면 safepoint마다 던짐: pcall 루프도 바깥
    // 루프에서 다시 걸림
    void onInterrupt(lua_State* L, int gc) {
        if (gc >= 0)
            return;
        Host* host = luau::hostOf(L);
        profiler::PauseGate& gate = profiler::pauseGate();
        if (host && currentSeat && gate.paused() &&
            gate.atSafepoint(*currentSeat, [host] { return host->terminate.load(); }))
            profiler::noteIdle();
        if (!host || !host->terminate.load())
            return;
        lua_rawcheckstack(L, 1);
        luaL_error(L, "worker terminated");
    }

    // 다른 스레드에서 호출 가능(lua.h의 interrupt 규약). Shared::m 안에서만
    void armInterrupt(lua_State* L) {
        lua_callbacks(L)->interrupt = onInterrupt;
    }

    void requestStop(Shared& s) {
        {
            std::scoped_lock lock(s.m);
            if (s.exited)
                return;
            s.stopRequested = true;
            if (s.host) {
                s.host->terminate = true;
                armInterrupt(s.L);
            }
        }
        s.scheduler.wake();
        profiler::pauseGate().wake();
    }

    std::atomic<std::size_t> liveHandleCount{0};

    struct Handle {
        std::shared_ptr<Shared> shared;
        Property<std::string> name;
        Property<std::string> path;
        Property<bool> running;
        Event onMessage;
        Event onError;
        Event onExit;
        luau::objRegInfo info;
        std::thread thread;

        Handle(std::shared_ptr<Shared> s, TaskScheduler& owner);
        ~Handle() {
            liveHandleCount--;
            if (!thread.joinable())
                return;
            requestStop(*shared);
            thread.join();
        }

        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
    };

    // 대상 스레드에서 실행. 핸들이 사라졌으면 버림
    void toParent(const Shared& s, std::function<void(Handle&)> f) {
        s.parentScheduler->post(
            [weak = s.handle, f = std::move(f)] {
                if (auto h = weak.lock())
                    f(*h);
            },
            s.parentMain
        );
    }

    void reportError(
        const Shared& s,
        const std::string& message,
        const std::string& trace
    ) {
        toParent(s, [message, trace](Handle& h) {
            h.onError.fire(message, trace);
        });
    }

    struct StateWorkers {
        std::shared_ptr<Group> group;
        std::vector<std::shared_ptr<Handle>> handles;
    };

    // 락 순서: workersMutex -> Shared::m. 핸들 소멸(join)은 락 밖에서
    std::mutex workersMutex;

    std::map<lua_State*, StateWorkers>& workers() {
        static std::map<lua_State*, StateWorkers> m;
        return m;
    }

    std::shared_ptr<Group> groupOf(lua_State* main) {
        std::scoped_lock lock(workersMutex);
        StateWorkers& entry = workers()[main];
        if (!entry.group)
            entry.group = std::make_shared<Group>();
        return entry.group;
    }

    void closeWorkersOf(lua_State* main) {
        StateWorkers dropped;
        {
            std::scoped_lock lock(workersMutex);
            auto it = workers().find(main);
            if (it == workers().end())
                return;
            dropped = std::move(it->second);
            workers().erase(it);
        }
        // 스크립트가 쥔 핸들은 여기서 안 죽으므로 join은 직접
        for (const auto& h : dropped.handles) {
            requestStop(*h->shared);
            if (h->thread.joinable())
                h->thread.join();
        }
    }

    // OnExit 전달 뒤 등록부에서 뺌. 이미 닫힌 State면 nullptr
    std::shared_ptr<Handle> releaseHandle(lua_State* main, const Handle& h) {
        std::scoped_lock lock(workersMutex);
        auto it = workers().find(main);
        if (it == workers().end())
            return nullptr;
        auto& handles = it->second.handles;
        auto found = std::ranges::find_if(handles, [&](const auto& p) {
            return p.get() == &h;
        });
        if (found == handles.end())
            return nullptr;
        auto owner = std::move(*found);
        handles.erase(found);
        return owner;
    }

    Handle& checkHandle(lua_State* L) {
        return *static_cast<Handle*>(
            luau::checkObjectInstance(L, 1, "WorkerHandle")
        );
    }

    int handleSend(lua_State* L) {
        Handle& h = checkHandle(L);
        Message msg = luau::value::copyValue(L, 2, worker::kLimits);
        Shared& s = *h.shared;

        bool accepted = false;
        bool full = false;
        {
            std::scoped_lock lock(s.m);
            if (!s.exited && !s.stopRequested) {
                full = s.toWorkerBytes + msg.bytes > worker::kMaxQueuedBytes;
                if (!full) {
                    s.toWorkerBytes += msg.bytes;
                    // 락 안에서 post: 워커의 종료 판정과 어긋나 유실되지 않게
                    s.scheduler.post(
                        [weak = std::weak_ptr<Shared>(h.shared), msg] {
                            auto s = weak.lock();
                            if (!s)
                                return;
                            profiler::Scope scope("Message");
                            {
                                std::scoped_lock lock(s->m);
                                s->toWorkerBytes -= msg.bytes;
                            }
                            if (s->inbox)
                                s->inbox->fire(msg);
                        }
                    );
                    accepted = true;
                }
            }
        }
        if (full)
            throw std::runtime_error("WorkerHandle:Send: too much data queued");
        lua_pushboolean(L, accepted);
        return 1;
    }

    int handleTerminate(lua_State* L) {
        requestStop(*checkHandle(L).shared);
        return 0;
    }

    Handle::Handle(std::shared_ptr<Shared> s, TaskScheduler& owner)
        : shared(std::move(s)),
          onMessage(owner),
          onError(owner),
          onExit(owner) {
        liveHandleCount++;
        name = shared->name;
        path = shared->path;
        running.bindGet([raw = shared.get()](const bool&) {
            return raw->running();
        });

        info.name = "WorkerHandle";
        info.instance = this;
        info.methods = {
            luau::funcRegInfo{"Send", worker::kCap, handleSend},
            luau::funcRegInfo{"Terminate", worker::kCap, handleTerminate},
        };
        info.properties = {
            luau::prop<std::string>{
                "Name", luau::Capability::eNone, worker::kCap, &name, true
            },
            luau::prop<std::string>{
                "Path", luau::Capability::eNone, worker::kCap, &path, true
            },
            luau::prop<bool>{
                "Running",
                luau::Capability::eNone,
                worker::kCap,
                &running,
                true
            },
        };
        info.events = {
            luau::eventProp{"OnMessage", worker::kCap, &onMessage},
            luau::eventProp{"OnError", worker::kCap, &onError},
            luau::eventProp{"OnExit", worker::kCap, &onExit},
        };
    }

    // 워커 스레드 스택에 삶. 전역 Parent의 실체
    struct WorkerContext {
        std::shared_ptr<Shared> shared;
        Event inbox;
        luau::objRegInfo info;
        bool closeRequested = false;
        bool topDone = false;
        bool fatal = false;

        explicit WorkerContext(std::shared_ptr<Shared> s);
    };

    WorkerContext& checkParent(lua_State* L) {
        return *static_cast<WorkerContext*>(
            luau::checkObjectInstance(L, 1, "Parent")
        );
    }

    int parentSend(lua_State* L) {
        WorkerContext& ctx = checkParent(L);
        Message msg = luau::value::copyValue(L, 2, worker::kLimits);
        Shared& s = *ctx.shared;

        bool full;
        {
            std::scoped_lock lock(s.m);
            full = s.toParentBytes + msg.bytes > worker::kMaxQueuedBytes;
            if (!full)
                s.toParentBytes += msg.bytes;
        }
        if (full)
            throw std::runtime_error("Parent:Send: too much data queued");

        toParent(s, [msg](Handle& h) {
            {
                std::scoped_lock lock(h.shared->m);
                h.shared->toParentBytes -= msg.bytes;
            }
            h.onMessage.fire(msg);
        });
        return 0;
    }

    // 오류로 바로 빠져나감. terminate 중이라 OnError는 안 냄
    int parentClose(lua_State* L) {
        WorkerContext& ctx = checkParent(L);
        ctx.closeRequested = true;
        requestStop(*ctx.shared);
        luaL_error(L, "worker closed");
        return 0;
    }

    WorkerContext::WorkerContext(std::shared_ptr<Shared> s)
        : shared(std::move(s)),
          inbox(shared->scheduler) {
        info.name = "Parent";
        info.instance = this;
        info.methods = {
            luau::funcRegInfo{"Send", luau::Capability::eNone, parentSend},
            luau::funcRegInfo{"Close", luau::Capability::eNone, parentClose},
        };
        info.events = {
            luau::eventProp{"OnMessage", luau::Capability::eNone, &inbox},
        };
    }

    void registerNoopBreakpoint(lua_State* L) {
        lua_getglobal(L, "debug");
        if (lua_istable(L, -1) && !lua_getreadonly(L, -1)) {
            // 워커가 메인 Luau를 멈추면 안 됨
            lua_pushcfunction(
                L,
                [](lua_State*) { return 0; },
                "breakpoint"
            );
            lua_setfield(L, -2, "breakpoint");
        }
        lua_pop(L, 1);
    }

    void openWorkerLibraries(lua_State* L, WorkerContext& ctx) {
        static constexpr luau::funcRegInfo kGlobals[] = {
            {"print", luau::Capability::eNone, luau::global::lprint},
            {"warn", luau::Capability::eNone, luau::global::lwarn},
            {"printError", luau::Capability::eNone, luau::global::lprintError},
            {"hasPermission",
             luau::Capability::eNone,
             luau::global::lhasPermission},
            {"require", luau::Capability::eRequire, luau::global::lrequire},
        };
        for (const luau::funcRegInfo& f : kGlobals)
            luau::registerFunction(L, f.name, f.func, f.cap);

        luau::registerLibrary(L, luau::library::kTaskLibrary);
        luau::registerEnum(L);
        luau::library::registerPlatform(L, ::os::os);
        luau::library::registerProcess(L);
        luau::ipc::registerIpc(L);
        luau::library::registerNet(L);
        luau::library::registerFs(L);
        luau::library::registerPath(L);
        worker::registerWorker(L);
        luau::registerObject(L, ctx.info);
        registerNoopBreakpoint(L);
    }

    bool keepsRunning(lua_State* L, WorkerContext& ctx) {
        return !ctx.topDone || ctx.inbox.handlerCount() > 0 ||
               worker::runningWorkers(L) > 0;
    }

    // 스텝 한 바퀴면 true
    bool awaitTurn(Shared& s, Host& host) {
        auto turn = profiler::pauseGate().atLoop(*currentSeat, [&host] {
            return host.terminate.load();
        });
        if (turn.shift != std::chrono::nanoseconds::zero())
            s.scheduler.shiftTimers(turn.shift);
        if (turn.waited)
            profiler::noteIdle();
        return turn.stepped;
    }

    int runLoop(lua_State* L, Host& host, WorkerContext& ctx) {
        Shared& s = *ctx.shared;
        TaskScheduler& tasks = s.scheduler;
        while (true) {
            // 정지 중이면 여기서 대기. 정지한 시간만큼 타이머를 미룸
            bool stepped = awaitTurn(s, host);
            if (host.terminate)
                return ctx.closeRequested ? worker::kExitOk
                                          : worker::kExitTerminated;
            if (ctx.fatal)
                return worker::kExitError;

            {
                profiler::Scope scope("Tasks");
                tasks.drain();
                if (stepped)
                    for (int i = 1; i < profiler::PauseGate::kStepDrains &&
                                    tasks.hasReady() && !host.terminate;
                         i++)
                        tasks.drain();
            }
            if (host.terminate || ctx.fatal)
                continue;

            if (!keepsRunning(L, ctx)) {
                std::scoped_lock lock(s.m);
                if (!tasks.hasPending()) {
                    s.exited = true;
                    return worker::kExitOk;
                }
                continue;
            }

            if (profiler::pauseGate().paused())
                profiler::pauseGate().passDone(*currentSeat);
            auto due = tasks.nextDue();
            tasks.waitUntil(
                due.value_or(TaskScheduler::Clock::now() + std::chrono::hours(1))
            );
        }
    }

    int runScript(const std::shared_ptr<Shared>& sp) {
        Shared& s = *sp;
        WorkerContext ctx(sp);
        Host host;
        host.scheduler = &s.scheduler;
        host.errorSink = [&](const std::string& msg, const std::string& trace) {
            if (!host.terminate)
                reportError(s, msg, trace);
        };

        luau::State state(s.capabilities);
        lua_State* L = state;
        luau::setHost(L, &host);
        armInterrupt(L);
        profiler::PauseGate::Seat seat;
        profiler::pauseGate().join(seat);
        currentSeat = &seat;
        struct SeatGuard {
            profiler::PauseGate::Seat& seat;
            ~SeatGuard() {
                profiler::pauseGate().leave(seat);
                currentSeat = nullptr;
            }
        } seatGuard{seat};
        {
            std::scoped_lock lock(workersMutex);
            workers()[L].group = s.group;
        }
        openWorkerLibraries(L, ctx);
        luau::sandbox(state);

        luau::Environment env(state);
        luau::sandbox(env);
        env.envData->vfs = s.vfs;
        lua_State* top = env;

        struct Attach {
            Shared& s;
            Attach(Shared& s, lua_State* L, Host& host)
                : s(s) {
                std::scoped_lock lock(s.m);
                s.L = L;
                s.host = &host;
                if (s.stopRequested) {
                    host.terminate = true;
                    armInterrupt(L);
                }
            }
            ~Attach() {
                std::scoped_lock lock(s.m);
                s.exited = true;
                s.L = nullptr;
                s.host = nullptr;
                s.inbox = nullptr;
            }
        } attach(s, L, host);
        s.inbox = &ctx.inbox;

        // 정지 중에 생긴 워커는 재개나 스텝까지 시작하지 않음
        awaitTurn(s, host);

        std::string loadErr;
        std::string chunkName = "@" + s.path.substr(1);
        if (!luau::run::loadLuau(top, s.source, chunkName, loadErr)) {
            reportError(s, loadErr, "");
            return worker::kExitError;
        }

        luau::watchThread(top, [&ctx](lua_State*, int status) {
            if (status != LUA_OK)
                ctx.fatal = true;
        });
        {
            profiler::Scope scope("Script");
            luau::resumeThread(top, 0);
        }
        ctx.topDone = true;

        int code = runLoop(L, host, ctx);
        luau::unwatchThread(top);
        return code;
    }

    // 같은 경로의 살아 있는 워커마다 다른 번호, 종료하면 반납해 재사용
    // 트랙 번호가 255까지라 경로당 kLanesPerPath개, 넘치면 마지막 줄 공유
    constexpr int kLanesPerPath = 8;
    std::mutex laneMutex;
    std::map<std::string, std::set<int>> laneInstances;

    struct LaneLease {
        std::string path;
        int instance = 1;
        bool owned = false;

        explicit LaneLease(std::string p)
            : path(std::move(p)) {
            std::scoped_lock lock(laneMutex);
            std::set<int>& used = laneInstances[path];
            while (instance < kLanesPerPath && used.contains(instance))
                instance++;
            owned = used.insert(instance).second;
        }
        ~LaneLease() {
            if (!owned)
                return;
            std::scoped_lock lock(laneMutex);
            laneInstances[path].erase(instance);
        }
        LaneLease(const LaneLease&) = delete;
        LaneLease& operator=(const LaneLease&) = delete;

        std::string trackName() const {
            std::string name = "Worker " + path;
            return instance == 1 ? name : name + " #" + std::to_string(instance);
        }
    };

    void runWorker(std::shared_ptr<Shared> s) {
        int code = worker::kExitError;
        {
            // 부모가 종료를 보기 전에 반납
            LaneLease lease(s->path);
            profiler::bindThreadTrack(
                profiler::registerTrack(lease.trackName())
            );
            try {
                code = runScript(s);
            } catch (const std::exception& e) {
                reportError(*s, e.what(), "");
            } catch (...) {
                reportError(*s, "worker failed", "");
            }
        }
        {
            std::scoped_lock lock(s->m);
            s->exited = true;
        }

        s->group->live--;
        toParent(*s, [code](Handle& h) {
            // 워커 스레드는 이 post 직후 끝남
            if (h.thread.joinable())
                h.thread.join();
            h.onExit.fire(code);
            luau::forgetObject(h.shared->parentMain, h.info);
            auto owner = releaseHandle(h.shared->parentMain, h);
            if (!owner)
                return;
            // 앞선 fire가 전달된 뒤 끊음. 핸들러가 잡은 핸들 순환 해제
            h.shared->parentScheduler->post(
                [owner] {
                    for (const luau::Event* e :
                         {&owner->onMessage, &owner->onError, &owner->onExit}) {
                        e->disconnectAll();
                        e->disconnectAllLater();
                    }
                },
                h.shared->parentMain
            );
        });
    }

    // 옵션이나 Permissions가 없으면 nullopt
    std::optional<luau::Capability> checkPermissions(lua_State* L, int idx) {
        if (lua_isnoneornil(L, idx))
            return std::nullopt;
        luaL_checktype(L, idx, LUA_TTABLE);

        lua_getfield(L, idx, "Permissions");
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            return std::nullopt;
        }
        if (!lua_istable(L, -1))
            luaL_argerror(L, idx, "Permissions must be an array of strings");

        luau::Capability mask = luau::Capability::eNone;
        const int n = lua_objlen(L, -1);
        for (int i = 1; i <= n; i++) {
            lua_rawgeti(L, -1, i);
            if (lua_type(L, -1) != LUA_TSTRING)
                luaL_argerror(
                    L, idx, "Permissions must be an array of strings"
                );
            std::size_t len = 0;
            const char* perm = lua_tolstring(L, -1, &len);
            auto cap = luau::capabilityByName({perm, len});
            if (!cap)
                luaL_argerror(
                    L,
                    idx,
                    lua_pushfstring(L, "unknown permission '%s'", perm)
                );
            mask |= *cap;
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        return mask;
    }

    int lNew(lua_State* L) {
        if (lua_type(L, 1) != LUA_TSTRING)
            throw std::invalid_argument("Worker.new: path must be a string");
        const std::optional<luau::Capability> requested =
            checkPermissions(L, 2);
        std::string name = lua_tostring(L, 1);

        auto* ctx =
            static_cast<luau::environmentContext*>(lua_getthreaddata(L));
        if (!ctx || !ctx->vfs)
            throw std::runtime_error(
                "Worker.new: scripts are not available in this environment"
            );

        static constexpr std::string_view kSuffixes[] = {
            "", ".luau", ".lua", "/init.luau", "/init.lua"
        };
        auto location =
            luau::global::resolveScript(L, *ctx->vfs, name, kSuffixes);
        if (!location)
            throw std::runtime_error(
                std::format("Worker.new: script '{}' not found", name)
            );
        auto source = location->vfs.readFile(location->path);
        if (!source)
            throw std::runtime_error(
                std::format("Worker.new: cannot read '{}'", name)
            );

        lua_State* main = lua_mainthread(L);
        std::shared_ptr<Group> group = groupOf(main);

        std::filesystem::path file(location->path);
        auto s = std::make_shared<Shared>();
        s->name = file.stem().string();
        s->path = location->path;
        s->source = std::move(*source);
        s->vfs = std::make_shared<VFS>(location->vfs);
        s->vfs->moveTo(file.parent_path().generic_string());
        const luau::Capability inherited =
            luau::global::capabilitiesFor(*location, ctx->capabilities);
        s->capabilities =
            requested ? luau::narrow(inherited, *requested) : inherited;
        s->group = group;
        s->parentScheduler = &luau::schedulerOf(L);
        s->parentMain = main;

        auto handle = std::make_shared<Handle>(s, luau::schedulerOf(L));
        s->handle = handle;
        if (group->live.fetch_add(1) >= worker::kMaxWorkers) {
            group->live--;
            throw std::runtime_error("Worker.new: too many workers");
        }
        try {
            {
                std::scoped_lock lock(workersMutex);
                workers()[main].handles.push_back(handle);
            }
            handle->thread = std::thread(runWorker, s);
        } catch (...) {
            group->live--;
            std::scoped_lock lock(workersMutex);
            std::erase(workers()[main].handles, handle);
            throw;
        }

        luau::pushObject(L, handle->info, handle);
        return 1;
    }
}

std::size_t luau::worker::runningWorkers(lua_State* main) {
    std::scoped_lock lock(workersMutex);
    auto it = workers().find(main);
    if (it == workers().end())
        return 0;
    return it->second.handles.size();
}

std::size_t luau::worker::liveHandles() {
    return liveHandleCount.load();
}

void luau::worker::closeWorkers(lua_State* main) {
    closeWorkersOf(main);
}

void luau::worker::registerWorker(lua_State* L) {
    static const int key = 0;
    [[maybe_unused]] static const bool hooked = [] {
        luau::addStateCloseHook(&key, closeWorkersOf, true);
        return true;
    }();

    static constexpr funcRegInfo kMethods[] = {
        {"new", kCap, lNew},
    };
    luau::registerLibrary(L, libRegInfo{"Worker", kMethods});
}
