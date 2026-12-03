module;
#include <lua.h>

export module luau:object.instance.uiListLayout;
import :common;
import :object.instance.core;
import :object.instance.values;
import ui;

import std;

namespace luau::instance {
    inline constexpr ModProp kUIListLayoutProps[] = {
        {"FillDirection",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.list.direction); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.list.direction, luau::checkEnum<ui::FillDirection>(L, idx)
             );
         }},
        {"Padding",
         [](lua_State* L, Inst& i) {
             luau::object::pushUDim(L, i.list.padding);
         },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.list.padding, luau::object::checkUDim(L, idx));
         }},
        {"HorizontalAlignment",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.list.alignX); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.list.alignX, luau::checkEnum<ui::AlignX>(L, idx));
         }},
        {"VerticalAlignment",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.list.alignY); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(i.list.alignY, luau::checkEnum<ui::AlignY>(L, idx));
         }},
        {"SortOrder",
         [](lua_State* L, Inst& i) { luau::pushEnum(L, i.list.sortOrder); },
         [](lua_State* L, Inst& i, int idx) {
             return assign(
                 i.list.sortOrder, luau::checkEnum<ui::SortOrder>(L, idx)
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

    inline constexpr const char* kUIListLayoutBases[] =
        {"UIGridStyleLayout", "UILayout", "UIComponent"};

    inline constexpr ClassInfo kUIListLayoutClass{
        .name = "UIListLayout",
        .modProps = kUIListLayoutProps,
        .bases = kUIListLayoutBases,
        .modify = [](const Inst* mod, ui::Node& n) {
            n.listLayout = mod ? std::optional(mod->list) : std::nullopt;
        },
    };
}
