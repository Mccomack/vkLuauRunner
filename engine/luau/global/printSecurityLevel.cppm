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
}
