module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.screenGui;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import ui;

import std;

namespace luau::instance {
    inline constexpr NodeProp kScreenGuiProps[] = {
        {"Enabled",
         [](lua_State* L, const ui::Node& n) { lua_pushboolean(L, n.visible); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.visible, checkBool(L, i));
         }},
        {"DisplayOrder",
         [](lua_State* L, const ui::Node& n) {
             lua_pushinteger(L, n.displayOrder);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.displayOrder, checkInt(L, i, "DisplayOrder"));
         }},
        {"IgnoreGuiInset",
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.ignoreGuiInset);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.ignoreGuiInset, checkBool(L, i));
         }},
    };

    inline constexpr std::span<const NodeProp> kScreenGuiGroups[] = {
        kScreenGuiProps
    };
}
