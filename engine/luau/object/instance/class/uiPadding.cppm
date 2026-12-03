module;
#include <lua.h>

export module luau:object.instance.uiPadding;
import :object.instance.core;
import :object.instance.values;
import :object.instance.uiCorner;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUIPaddingProps[] = {
        {"PaddingTop",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.padding.top);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.top, luau::object::checkUDim(L, idx));
         }},
        {"PaddingBottom",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.padding.bottom);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.bottom, luau::object::checkUDim(L, idx));
         }},
        {"PaddingLeft",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.padding.left);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.left, luau::object::checkUDim(L, idx));
         }},
        {"PaddingRight",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.padding.right);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.padding.right, luau::object::checkUDim(L, idx));
         }},
    };

    inline constexpr ClassInfo kUIPaddingClass{
        .name = "UIPadding",
        .modProps = kUIPaddingProps,
        .bases = kModifierBases,
        .modify = [](const Inst* mod, ui::Node& n) {
            n.padding = mod ? mod->padding : ui::Padding{};
        },
    };
}
