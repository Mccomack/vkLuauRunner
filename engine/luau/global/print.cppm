module;
#include <lua.h>
#include <lualib.h>

export module luau:global.print;
import :common;
import logger;
import std;


export namespace luau::global {
    std::string joinArgs(lua_State* L, int first) {
        int n = lua_gettop(L);

        std::string tmp = "";

        for (int i = first; i <= n; i++) {
            tmp += luaL_tolstring(L, i, nullptr);

            if (i != n)
                tmp += "\t";

            lua_pop(L, 1);
        }

        return tmp;
    }

    // level이 비면 일반 로그
    int printWithLevel(lua_State* L, std::optional<std::string_view> level) {
        std::string tmp = joinArgs(L, 1);

        if (level)
            Logger::Log(tmp, *level);
        else
            Logger::Log(tmp);

        return 0;
    }

    int lprint(lua_State* L) { return printWithLevel(L, std::nullopt); }
    int lwarn(lua_State* L) { return printWithLevel(L, "Warn"); }
    int lprintError(lua_State* L) { return printWithLevel(L, "Error"); }
}
