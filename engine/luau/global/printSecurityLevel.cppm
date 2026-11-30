module;
#include <lua.h>
#include <lualib.h>

export module luau:global.printSecurityLevel;
import :common;
import logger;
import std;


namespace luau::global {
    int lprintSecurityLevel(lua_State* L) {
        auto* envData =
            static_cast<struct luau::environmentContext*>(lua_getthreaddata(L));
        int currentLevel = envData ? static_cast<int>(envData->secType) : 0;

        Logger::Logf("Current level: {}", currentLevel);

        return 0;
    }

    int lgetSecurityLevel(lua_State* L) {
        auto* envData =
            static_cast<struct luau::environmentContext*>(lua_getthreaddata(L));
        lua_pushinteger(L, envData ? static_cast<int>(envData->secType) : 0);
        return 1;
    }

    int lhasPermission(lua_State* L) {
        std::size_t len = 0;
        const char* s = luaL_checklstring(L, 1, &len);
        auto cap = luau::capabilityByName({s, len});
        if (!cap)
            luaL_argerror(L, 1, "unknown permission");

        auto* envData =
            static_cast<struct luau::environmentContext*>(lua_getthreaddata(L));
        auto bit = static_cast<std::uint32_t>(*cap);
        lua_pushboolean(L, envData && (envData->capabilities & bit) == bit);
        return 1;
    }
}
