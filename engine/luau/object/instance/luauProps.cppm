module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.luauProps;
import :object.instance.instance;
import ui;

import std;

namespace luau::instance {
    struct NodeProp {
        const char* name;
        void (*get)(lua_State*, const ui::Node&);
        // null이면 읽기 전용. 값이 바뀌면 true
        bool (*set)(lua_State*, ui::Node&, int idx);
    };

    // 값은 Inst::mod에 두는 속성(수식자)
    struct ModProp {
        const char* name;
        void (*get)(lua_State*, Inst&);
        // null이면 읽기 전용. 값이 바뀌면 true
        bool (*set)(lua_State*, Inst&, int idx);
    };

    bool checkBool(lua_State* L, int idx);
    float checkNumber(lua_State* L, int idx);
    int checkInt(lua_State* L, int idx, const char* name);
    void pushString(lua_State* L, std::string_view s);
}

namespace luau::instance {
    bool checkBool(lua_State* L, int idx) {
        luaL_checktype(L, idx, LUA_TBOOLEAN);
        return lua_toboolean(L, idx) != 0;
    }

    float checkNumber(lua_State* L, int idx) {
        return static_cast<float>(luaL_checknumber(L, idx));
    }

    int checkInt(lua_State* L, int idx, const char* name) {
        double d = luaL_checknumber(L, idx);
        if (d != std::trunc(d) || !(d >= -2147483648.0 && d < 2147483648.0))
            luaL_error(L, "%s must be an integer", name);
        return static_cast<int>(d);
    }

    void pushString(lua_State* L, std::string_view s) {
        lua_pushlstring(L, s.data(), s.size());
    }
}
