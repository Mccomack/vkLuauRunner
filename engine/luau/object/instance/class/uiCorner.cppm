module;
#include <lua.h>

export module luau:object.instance.uiCorner;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import :object.instance.luauValues;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUICornerProps[] = {
        {"CornerRadius",
         [](lua_State* L, Inst& i) { luau::object::pushUDim(L, i.mod.corner); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.corner, luau::object::checkUDim(L, idx));
         }},
    };
}
