module;
#include <lua.h>

export module luau:object.instance.uiListLayout;
import :common;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import :object.instance.luauValues;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUIListLayoutProps[] = {
        {"FillDirection",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.mod.list.direction); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.mod.list.direction, luau::checkEnum<ui::FillDirection>(L, idx)
             );
         }},
        {"Padding",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.mod.list.padding);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.list.padding, luau::object::checkUDim(L, idx));
         }},
        {"HorizontalAlignment",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.mod.list.alignX); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.list.alignX, luau::checkEnum<ui::AlignX>(L, idx));
         }},
        {"VerticalAlignment",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.mod.list.alignY); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.mod.list.alignY, luau::checkEnum<ui::AlignY>(L, idx));
         }},
        {"SortOrder",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.mod.list.sortOrder); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.mod.list.sortOrder, luau::checkEnum<ui::SortOrder>(L, idx)
             );
         }},
        {"AbsoluteContentSize",
         [](lua_State* L, Inst& i) {
             ui::Vec2 size{};
             if (i.parent && i.parent->tree &&
                 firstChildOf(*i.parent, Class::UIListLayout) == &i)
                 size = withNode(*i.parent, [](const ui::Node& n) {
                     return n.contentSize;
                 });
             luau::object::pushVector2(L, size);
         },
         nullptr},
    };
}
