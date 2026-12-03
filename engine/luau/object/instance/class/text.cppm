module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.text;
import :common;
import :object.instance.core;
import :object.instance.values;
import ui;

import std;

namespace luau::instance {
    // TextLabel, TextButton 공통
    inline constexpr NodeProp kTextProps[] = {
        {"Text",
         [](lua_State* L, const ui::Node& n) { pushString(L, n.text); },
         [](lua_State* L, ui::Node& n, int i) {
             std::size_t len;
             const char* s = luaL_checklstring(L, i, &len);
             return assign(n.text, std::string(s, len));
         }},
        {"TextColor3",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushColor3(L, n.textColor);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textColor, luau::object::checkColor3(L, i));
         }},
        {"TextTransparency",
         [](lua_State* L, const ui::Node& n) {
             lua_pushnumber(L, n.textTransparency);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textTransparency, checkNumber(L, i));
         }},
        {"TextSize",
         [](lua_State* L, const ui::Node& n) { lua_pushnumber(L, n.textSize); },
         [](lua_State* L, ui::Node& n, int i) {
             float v = checkNumber(L, i);
             if (!(v >= 0.0f && v <= 1000.0f))
                 luaL_error(L, "TextSize must be between 0 and 1000");
             return assign(n.textSize, v);
         }},
        {"TextXAlignment",
         [](lua_State* L, const ui::Node& n) {
             luau::pushEnum(L, n.textAlignX);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textAlignX, luau::checkEnum<ui::AlignX>(L, i));
         }},
        {"TextYAlignment",
         [](lua_State* L, const ui::Node& n) {
             luau::pushEnum(L, n.textAlignY);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textAlignY, luau::checkEnum<ui::AlignY>(L, i));
         }},
        {"TextWrapped",
         [](lua_State* L, const ui::Node& n) {
             lua_pushboolean(L, n.textWrapped);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.textWrapped, checkBool(L, i));
         }},
    };

    inline void initText(ui::Node& n, const char* text) {
        n.size = {{0.0f, 200.0f}, {0.0f, 50.0f}};
        n.text = text;
    }
}
