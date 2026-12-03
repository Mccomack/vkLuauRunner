module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.uiStroke;
import :object.instance.core;
import :object.instance.values;
import :object.instance.uiCorner;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUIStrokeProps[] = {
        {"Color",
         [](lua_State* L, Inst& i) {
             luau::object::pushColor3(L, i.stroke.color);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.stroke.color, luau::object::checkColor3(L, idx));
         }},
        {"Thickness",
         [](lua_State* L, Inst& i) { lua_pushnumber(L, i.stroke.thickness); },
         [](lua_State* L, Inst& i, int idx) {
             float v = checkNumber(L, idx);
             if (!(v >= 0.0f && v <= 1000.0f))
                 luaL_error(L, "Thickness must be between 0 and 1000");
             return assign(i.stroke.thickness, v);
         }},
        {"Transparency",
         [](lua_State* L, Inst& i) {
             lua_pushnumber(L, i.stroke.transparency);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.stroke.transparency, checkNumber(L, idx));
         }},
        {"Enabled",
         [](lua_State* L, Inst& i) { lua_pushboolean(L, i.strokeEnabled); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.strokeEnabled, checkBool(L, idx));
         }},
    };

    inline constexpr ClassInfo kUIStrokeClass{
        .name = "UIStroke",
        .modProps = kUIStrokeProps,
        .bases = kModifierBases,
        .modify = [](const Inst* mod, ui::Node& n) {
            n.stroke = mod && mod->strokeEnabled ? std::optional(mod->stroke)
                                                 : std::nullopt;
        },
    };
}
