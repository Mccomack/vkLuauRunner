module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.button;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import ui;

import std;

namespace luau::instance {
    // TextButton, ImageButton 공통
    inline constexpr NodeProp kButtonProps[] = {
        {"AutoButtonColor",
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.autoButtonColor);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.autoButtonColor, checkBool(L, i));
         }},
    };
}
