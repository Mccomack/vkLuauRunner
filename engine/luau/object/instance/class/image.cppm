module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.image;
import :object.instance.core;
import :object.instance.values;
import ui;

import std;

namespace luau::instance {
    // ImageLabel, ImageButton 공통
    inline constexpr NodeProp kImageProps[] = {
        {"Image",
         [](lua_State* L, const ui::Node& n) { pushString(L, n.image); },
         [](lua_State* L, ui::Node& n, int i) {
             std::size_t len;
             const char* s = luaL_checklstring(L, i, &len);
             return assign(n.image, std::string(s, len));
         }},
        {"ImageColor3",
         [](lua_State* L, const ui::Node& n) {
             luau::object::pushColor3(L, n.imageColor);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.imageColor, luau::object::checkColor3(L, i));
         }},
        {"ImageTransparency",
         [](lua_State* L, const ui::Node& n) {
             lua_pushnumber(L, n.imageTransparency);
         },
         [](lua_State* L, ui::Node& n, int i) {
             return assign(n.imageTransparency, checkNumber(L, i));
         }},
    };
}
