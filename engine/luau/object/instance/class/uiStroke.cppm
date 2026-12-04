module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.uiStroke;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import :object.instance.luauValues;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUIStrokeProps[] = {
        {"Color",
         [](lua_State* L, Inst& i) {
             luau::object::pushColor3(L, i.mod.stroke.color);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.stroke.color, luau::object::checkColor3(L, idx));
         }},
        {"Thickness",
         [](lua_State* L, Inst& i) { lua_pushnumber(L, i.mod.stroke.thickness); },
         [](lua_State* L, Inst& i, int idx) {
             float v = checkNumber(L, idx);
             if (!(v >= 0.0f && v <= 1000.0f))
                 luaL_error(L, "Thickness must be between 0 and 1000");
             return assign(i.mod.stroke.thickness, v);
         }},
        {"Transparency",
         [](lua_State* L, Inst& i) {
             lua_pushnumber(L, i.mod.stroke.transparency);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.stroke.transparency, checkNumber(L, idx));
         }},
        {"Enabled",
         [](lua_State* L, Inst& i) { lua_pushboolean(L, i.mod.strokeEnabled); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.strokeEnabled, checkBool(L, idx));
         }},
    };
}
