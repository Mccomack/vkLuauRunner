module;
#include <lua.h>

export module luau:object.instance.uiCorner;
import :object.instance.core;
import :object.instance.values;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUICornerProps[] = {
        {"CornerRadius",
         [](lua_State* L, Inst& i) { luau::object::pushUDim(L, i.corner); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.corner, luau::object::checkUDim(L, idx));
         }},
    };

    inline constexpr const char* kModifierBases[] = {"UIComponent"};

    inline constexpr ClassInfo kUICornerClass{
        .name = "UICorner",
        .modProps = kUICornerProps,
        .bases = kModifierBases,
        .modify = [](const Inst* mod, ui::Node& n) {
            n.cornerRadius = mod ? mod->corner : ui::UDim{};
        },
    };
}
