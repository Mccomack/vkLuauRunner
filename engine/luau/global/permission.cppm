module;
#include <lua.h>
#include <lualib.h>

export module luau:global.permission;
import :common;
import std;


namespace luau::global {
    int lhasPermission(lua_State* L) {
        std::size_t len = 0;
        const char* s = luaL_checklstring(L, 1, &len);
        auto cap = luau::capabilityByName({s, len});
        if (!cap)
            luaL_argerror(L, 1, "unknown permission");

        lua_pushboolean(L, luau::canAccess(L, *cap));
        return 1;
    }
}
