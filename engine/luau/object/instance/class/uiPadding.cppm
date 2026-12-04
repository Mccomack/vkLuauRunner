module;
#include <lua.h>

export module luau:object.instance.uiPadding;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import :object.instance.luauValues;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUIPaddingProps[] = {
        {"PaddingTop",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.mod.padding.top);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.padding.top, luau::object::checkUDim(L, idx));
         }},
        {"PaddingBottom",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.mod.padding.bottom);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.padding.bottom, luau::object::checkUDim(L, idx));
         }},
        {"PaddingLeft",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.mod.padding.left);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.padding.left, luau::object::checkUDim(L, idx));
         }},
        {"PaddingRight",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.mod.padding.right);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.padding.right, luau::object::checkUDim(L, idx));
         }},
    };
}
