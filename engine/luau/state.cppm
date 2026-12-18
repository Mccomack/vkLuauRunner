module;
#include <lua.h>
#include <lualib.h>

export module luau:state;
import :common;
import :object.event;
import :taskScheduler;

import std;

export namespace luau {
    class State;
    class Environment;

    void sandbox(const State& l);
    void sandbox(const Environment& l);
}

class luau::State {
   private:
    lua_State* L = nullptr;
    // Environment가 State보다 오래 살았는지 판별
    std::shared_ptr<void> alive;

    friend class Environment;

    // 닫기 전 작업, 핸들러 제거: 해제된 State 참조 방지
    // 자기 스케줄러가 있는 격리 State는 anyThread close hook만
    static void shutdown(lua_State* L) {
        Host* host = hostOf(L);
        schedulerOf(L).cancelOwner(L);
        releaseEventsFor(L);
        runStateCloseHooks(L, host && host->scheduler);
        lua_close(L);
    }

   public:
    struct environmentContext* __sharedEnvData = nullptr;

    State() {
        L = luaL_newstate();
        alive = std::make_shared<char>();
        luaL_openlibs(L);

        lua_callbacks(L)->userthread = [](lua_State* parent, lua_State* child) {
            // Environment보다 오래 사는 스레드가 해제된 포인터를 쓰지 않도록
            // 생성 시점 스냅샷: 이후 envData 변경은 기존 스레드에 미반영
            if (parent)
                setContext(child, snapshotContext(parent));
            else {
                setContext(child, {});
                forgetThread(child);
            }
        };
    }

    State(Capability capabilities)
        : State() {
        __sharedEnvData =
            new struct environmentContext{.capabilities = capabilities};
    }

    State(const State&) = delete;

    State(State&& other) noexcept
        : L(other.L),
          alive(std::move(other.alive)),
          __sharedEnvData(other.__sharedEnvData) {
        other.L = nullptr;
        other.__sharedEnvData = nullptr;
    }

    State& operator=(const State&) = delete;

    State& operator=(State&& other) noexcept {
        if (this != &other) {
            alive.reset();
            if (L)
                shutdown(L);
            delete __sharedEnvData;

            L = other.L;
            alive = std::move(other.alive);
            __sharedEnvData = other.__sharedEnvData;
            other.L = nullptr;
            other.__sharedEnvData = nullptr;
        }

        return *this;
    }

    lua_State* operator*() const { return L; }
    operator lua_State*() const { return L; }

    void registerFunction(
        std::string_view name,
        lua_CFunction func,
        Capability required
    ) const {
        return luau::registerFunction(L, name, func, required);
    };

    ~State() {
        alive.reset();
        if (L)
            shutdown(L);
        if (__sharedEnvData)
            delete __sharedEnvData;
    }
};

class luau::Environment {
   private:
    lua_State* main = nullptr;
    std::weak_ptr<void> stateAlive;
    lua_State* thread = nullptr;
    int threadRef = 0;
    ContextRef context;

    void release() {
        if (thread && !stateAlive.expired()) {
            lua_unref(main, threadRef);
        }
        thread = nullptr;
        envData = nullptr;
        context = {};
    }

   public:
    struct environmentContext* envData = nullptr;

    Environment() = delete;
    Environment(State& _host)
        : main(*_host),
          stateAlive(_host.alive),
          thread(lua_newthread(*_host)) {
        threadRef = lua_ref(main, -1);
        lua_pop(main, 1);

        environmentContext init;
        if (_host.__sharedEnvData)
            init.capabilities = _host.__sharedEnvData->capabilities;

        context = newContext(init);
        envData = context.get();
        setContext(thread, context);
    };
    Environment(State& _host, Capability capabilities)
        : Environment(_host) {
        envData->capabilities = capabilities;
    };

    Environment(const Environment&) = delete;
    Environment(Environment&& other) noexcept
        : main(other.main),
          stateAlive(std::move(other.stateAlive)),
          thread(std::exchange(other.thread, nullptr)),
          threadRef(other.threadRef),
          context(std::move(other.context)),
          envData(std::exchange(other.envData, nullptr)) {};

    Environment& operator=(const Environment&) = delete;
    Environment& operator=(Environment&& other) noexcept {
        if (this != &other) {
            release();
            main = other.main;
            stateAlive = std::move(other.stateAlive);
            thread = std::exchange(other.thread, nullptr);
            threadRef = other.threadRef;
            context = std::move(other.context);
            envData = std::exchange(other.envData, nullptr);
        }

        return *this;
    }

    lua_State* operator*() const { return thread; }
    operator lua_State*() const { return thread; }

    void registerFunction(
        const std::string& name,
        lua_CFunction func,
        Capability required
    ) const {
        return luau::registerFunction(thread, name, func, required);
    };

    ~Environment() { release(); }
};

void luau::sandbox(const State& l) {
    luaL_sandbox(*l);
}

void luau::sandbox(const Environment& l) {
    luaL_sandboxthread(*l);
}
