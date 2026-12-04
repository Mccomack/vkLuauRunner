module;
#include <lua.h>
#include <lualib.h>

export module luau:service.serviceProvider;
import :common;
import :object.registry;
import :service;

import std;

export namespace luau::service {
    // 실패는 예외. 돌려준 info는 State보다 오래 살아야 함
    using Factory = std::function<const objRegInfo&()>;

    // 처음 get에서 한 번만 만들고 여러 State가 같이 씀. 메인 스레드에서만 접근
    template <typename T>
    class Lazy {
       private:
        std::function<std::unique_ptr<T>()> make;
        std::unique_ptr<T> object;

       public:
        explicit Lazy(std::function<std::unique_ptr<T>()> make)
            : make(std::move(make)) {}

        Lazy(const Lazy&) = delete;
        Lazy& operator=(const Lazy&) = delete;

        // make가 던지면 만들지 않은 채로 남음
        T& get() {
            if (!object)
                object = make();
            return *object;
        }

        // 아직 없으면 nullptr
        T* find() const { return object.get(); }

        // 이 객체보다 먼저 State가 닫혀야 함
        Factory factory() {
            return [this]() -> const objRegInfo& { return get().info(); };
        }
    };

    // kServices 이름별 팩토리와 State별 userdata 캐시
    class ServiceProvider {
       private:
        // kServices와 같은 순서. 비면 아직 없는 서비스
        std::array<Factory, std::size(kServices)> factories;

       public:
        // 모르는 이름은 std::invalid_argument
        void add(std::string_view name, Factory factory);

        // 권한은 캐시보다 먼저, 호출마다 검사. 팩토리 예외는 그대로 전파
        int push(lua_State* L, int nameIdx);
    };
}

using luau::service::ServiceProvider;

namespace {
    const luau::service::Requirement* findService(std::string_view name) {
        for (const luau::service::Requirement& r : luau::service::kServices)
            if (r.name == name)
                return &r;
        return nullptr;
    }
}

void ServiceProvider::add(std::string_view name, Factory factory) {
    const Requirement* r = findService(name);
    if (!r)
        throw std::invalid_argument("unknown service: " + std::string(name));
    factories[r - std::begin(kServices)] = std::move(factory);
}

// 서비스마다 userdata 하나: 레지스트리[this][이름]에 보관
int ServiceProvider::push(lua_State* L, int nameIdx) {
    std::size_t len = 0;
    const char* name = luaL_checklstring(L, nameIdx, &len);

    const Requirement* r = findService({name, len});
    if (!r)
        luaL_argerror(
            L, nameIdx, lua_pushfstring(L, "unknown service '%s'", name)
        );

    if (!canAccess(L, r->level, r->cap)) {
        auto* env = static_cast<environmentContext*>(lua_getthreaddata(L));
        std::string_view perm = capabilityName(r->cap);
        luaL_error(
            L,
            "Cannot get service '%s'. required level: %d, current level: "
            "%d. %s%s%s",
            name,
            static_cast<int>(r->level),
            env ? static_cast<int>(env->secType) : 0,
            perm.empty() ? "" : "permission: \"",
            perm.empty() ? "" : perm.data(),
            perm.empty() ? "" : "\""
        );
    }

    lua_pushlightuserdata(L, this);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushlightuserdata(L, this);
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_REGISTRYINDEX);
    }

    lua_pushvalue(L, nameIdx);
    lua_rawget(L, -2);
    if (!lua_isnil(L, -1))
        return 1;
    lua_pop(L, 1);

    const Factory& factory = factories[r - std::begin(kServices)];
    if (!factory)
        luaL_error(L, "service '%s' is not available", name);

    pushObject(L, factory());
    lua_pushvalue(L, nameIdx);
    lua_pushvalue(L, -2);
    lua_rawset(L, -4);
    return 1;
}
