module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.guiObject;
import :object.instance.core;
import :object.instance.values;
import ui;

import std;

namespace luau::instance {
    // Frame, TextLabel, TextButton, ImageLabel, ImageButton 공통
    inline constexpr NodeProp kGuiObjectProps[] = {
        {"Position",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushUDim2(L, n.position);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.position, luau::object::checkUDim2(L, i));
         }},
        {"Size",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushUDim2(L, n.size);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.size, luau::object::checkUDim2(L, i));
         }},
        {"AnchorPoint",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushVector2(L, n.anchorPoint);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.anchorPoint, luau::object::checkVector2(L, i));
         }},
        {"BackgroundColor3",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushColor3(L, n.backgroundColor);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.backgroundColor, luau::object::checkColor3(L, i));
         }},
        {"BackgroundTransparency",
         [](lua_State* L, const ui::Node& n) {
             lua_pushnumber(L, n.backgroundTransparency);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.backgroundTransparency, checkNumber(L, i));
         }},
        {"Visible",
         [](lua_State* L, const ui::Node& n) { lua_pushboolean(L, n.visible); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.visible, checkBool(L, i));
         }},
        {"Active",
         [](lua_State* L, const ui::Node& n) { lua_pushboolean(L, n.active); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.active, checkBool(L, i));
         }},
        {"Interactable",
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.interactable);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.interactable, checkBool(L, i));
         }},
        {"ZIndex",
         [](lua_State* L, const ui::Node& n) { lua_pushinteger(L, n.zIndex); },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.zIndex, checkInt(L, i, "ZIndex"));
         }},
        {"LayoutOrder",
         [](lua_State* L, const ui::Node& n) {
             lua_pushinteger(L, n.layoutOrder);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.layoutOrder, checkInt(L, i, "LayoutOrder"));
         }},
        {"ClipsDescendants",
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.clipsDescendants);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.clipsDescendants, checkBool(L, i));
         }},
        {"AbsolutePosition",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushVector2(L, ui::Vec2{n.abs.x, n.abs.y});
         },
         nullptr},
        {"AbsoluteSize",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushVector2(L, ui::Vec2{n.abs.w, n.abs.h});
         },
         nullptr},
    };

    inline void initBox(ui::Node& n) {
        n.size = {{0.0f, 100.0f}, {0.0f, 100.0f}};
    }
}
