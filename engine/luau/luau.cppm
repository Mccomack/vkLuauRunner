module;
#include <lua.h>
#include <luacode.h>
#include <lualib.h>

export module luau;
export import :global;
export import :library;
export import :object;
export import :service;
export import :service.serviceProvider;
export import :runfile;
export import :taskScheduler;
export import :object.event;
export import :common;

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

    // 닫기 전 작업, 핸들러 제거: 해제된 State 참조 방지
    static void shutdown(lua_State* L) {
        TaskScheduler::getInstance().cancelOwner(L);
        releaseEventsFor(L);
        runStateCloseHooks(L);
        lua_close(L);
    }

   public:
    struct environmentContext* __sharedEnvData = nullptr;  // optional

    State() {
        L = luaL_newstate();
        luaL_openlibs(L);

        lua_callbacks(L)->userthread = [](lua_State* parent, lua_State* child) {
            // Environment보다 오래 사는 스레드가 해제된 포인터를 쓰지 않도록
            // 생성 시점 스냅샷: 이후 envData 변경은 기존 스레드에 미반영
            if (parent)
                lua_setthreaddata(child, internContext(parent));
        };
    }

    State(SecurityType secType, std::uint32_t capabilities = 0)
        : State() {
        __sharedEnvData = new struct environmentContext {
            .secType = secType, .capabilities = capabilities
        };
    }

    State(const State&) = delete;

    State(State&& other) noexcept
        : L(other.L),
          __sharedEnvData(other.__sharedEnvData) {
        other.L = nullptr;
        other.__sharedEnvData = nullptr;
    }

    State& operator=(const State&) = delete;

    State& operator=(State&& other) noexcept {
        if (this != &other) {
            if (L)
                shutdown(L);
            delete __sharedEnvData;

            L = other.L;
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
        luau::SecurityType requiredLevel
    ) const {
        return luau::registerFunction(L, name, func, requiredLevel);
    };

    ~State() {
        if (L)
            shutdown(L);
        if (__sharedEnvData)
            delete __sharedEnvData;
    }
};

class luau::Environment {
   private:
    State* host;
    lua_State* thread = nullptr;

   public:
    struct environmentContext* envData = nullptr;

    Environment() = delete;
    Environment(State& _host)
        : host(&_host),
          thread(lua_newthread(*_host)) {
        if (_host.__sharedEnvData) {
            envData = new struct environmentContext {
                .secType = _host.__sharedEnvData->secType,
                .capabilities = _host.__sharedEnvData->capabilities
            };
        } else {
            envData = new struct environmentContext {
                .secType = SecurityType::eNone
            };
        }

        lua_setthreaddata(thread, envData);
    };
    Environment(State& _host, SecurityType _secType)
        : Environment(_host) {
        envData->secType = _secType;
    };

    Environment(const Environment&) = delete;
    Environment(Environment&& other) noexcept
        : host(other.host),
          thread(other.thread),
          envData(other.envData) {
        other.thread = nullptr;
        other.envData = nullptr;
    };

    Environment& operator=(const Environment&) = delete;
    Environment& operator=(Environment&& other) noexcept {
        if (this != &other) {
            delete envData;

            host = other.host;
            thread = other.thread;
            envData = other.envData;

            other.thread = nullptr;
            other.envData = nullptr;
        }

        return *this;
    }

    lua_State* operator*() const { return thread; }
    operator lua_State*() const { return thread; }

    void registerFunction(
        const std::string& name,
        lua_CFunction func,
        luau::SecurityType requiredLevel
    ) const {
        return luau::registerFunction(thread, name, func, requiredLevel);
    };

    ~Environment() {
        if (envData)
            delete envData;
    }
};

void luau::sandbox(const State& l) {
    luaL_sandbox(*l);
}

void luau::sandbox(const Environment& l) {
    luaL_sandboxthread(*l);
}
