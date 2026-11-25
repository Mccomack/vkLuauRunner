module;
#include <lua.h>
#include <lualib.h>

#define SECURITY_TYPE_LIST \
    X(eNone)               \
    X(eUntrusted)          \
    X(eDefault)            \
    X(ePlugin)             \
    X(eEngineScript)

export module luau:common;
import property;
import logger;
import vfs;

import std;


namespace luau {
#define X(name) name,
    export enum SecurityType { SECURITY_TYPE_LIST };
#undef X

    struct environmentContext {
        SecurityType secType = SecurityType::eNone;

        std::shared_ptr<VFS> vfs;
    };

    export struct funcRegInfo {
        std::string_view name;
        SecurityType reqLevel = SecurityType::eDefault;
        lua_CFunction func;
    };

    export template <typename T>
    struct prop {
        std::string name;
        SecurityType readLevel = SecurityType::eDefault;
        SecurityType writeLevel = SecurityType::eDefault;
        Property<T>* value = nullptr;
    };

    export using anyProp = std::variant<
        prop<std::string>,
        prop<short>,
        prop<int>,
        prop<long long>,
        prop<float>,
        prop<double>,
        prop<bool> >;

    struct libRegInfo {
        std::string_view name;

        std::span<const funcRegInfo> methods;
    };

    export struct objRegInfo {
        std::string name;

        void* instance = nullptr;

        std::vector<funcRegInfo> methods;
        std::vector<anyProp> properties;
    };

    std::vector<objRegInfo*>& getDefaultObjects();

    void markMutableGlobal(std::string_view name);
    std::vector<std::string> mutableGlobalNames();

    int securityWrapper(lua_State* L);
    void registerFunction(
        lua_State* L,
        std::string_view name,
        lua_CFunction func,
        SecurityType requiredLevel
    );
    void registerLibrary(lua_State* L, const libRegInfo& regInfo);

    // objInfo는 State 수명 동안 유지
    export void registerObject(lua_State* L, const objRegInfo& objInfo);
}

std::vector<luau::objRegInfo*>& luau::getDefaultObjects() {
    static std::vector<objRegInfo*> defaultObjects;
    return defaultObjects;
}

int luau::securityWrapper(lua_State* L) {
    int requiredLevel = lua_tointeger(L, lua_upvalueindex(1));

    auto* envData =
        static_cast<struct environmentContext*>(lua_getthreaddata(L));
    int currentLevel = envData ? static_cast<int>(envData->secType) : 0;

    if (currentLevel < requiredLevel)
        luaL_error(
            L,
            "Cannot access. required level: %d, current level: %d. ",
            requiredLevel,
            currentLevel
        );

    lua_CFunction func = lua_tocfunction(L, lua_upvalueindex(2));
    return func(L);
}

void luau::registerFunction(
    lua_State* L,
    std::string_view name,
    lua_CFunction func,
    luau::SecurityType requiredLevel
) {
    lua_pushinteger(L, static_cast<int>(requiredLevel));
    lua_pushcfunction(L, func, name.data());
    lua_pushcclosure(L, &luau::securityWrapper, name.data(), 2);
    lua_setglobal(L, name.data());
}

void luau::registerLibrary(lua_State* L, const libRegInfo& libInfo) {
    lua_newtable(L);

    for (const luau::funcRegInfo& funcInfo : libInfo.methods) {
        lua_pushinteger(L, static_cast<int>(funcInfo.reqLevel));
        lua_pushcfunction(L, funcInfo.func, funcInfo.name.data());
        lua_pushcclosure(L, &luau::securityWrapper, funcInfo.name.data(), 2);
        lua_setfield(L, -2, funcInfo.name.data());
    }

    lua_setreadonly(L, -1, true);
    lua_setglobal(L, libInfo.name.data());
}

namespace {
    struct MutableGlobals {
        std::mutex mutex;
        std::set<std::string, std::less<>> names;
    };

    MutableGlobals& mutableGlobals() {
        static MutableGlobals g;
        return g;
    }
}

void luau::markMutableGlobal(std::string_view name) {
    MutableGlobals& g = mutableGlobals();
    std::scoped_lock lock(g.mutex);
    if (!g.names.contains(name))
        g.names.emplace(name);
}

std::vector<std::string> luau::mutableGlobalNames() {
    MutableGlobals& g = mutableGlobals();
    std::scoped_lock lock(g.mutex);
    return {g.names.begin(), g.names.end()};
}
