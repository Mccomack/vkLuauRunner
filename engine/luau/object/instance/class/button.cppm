module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.button;
import :object.event;
import :object.instance.core;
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

    enum class ButtonEvent : std::size_t {
        Click,
        Down,
        Up,
        Enter,
        Leave,
        Activated
    };

    // ButtonEvent 순서
    inline constexpr const char* kButtonEvents[] = {
        "MouseButton1Click",
        "MouseButton1Down",
        "MouseButton1Up",
        "MouseEnter",
        "MouseLeave",
        "Activated",
    };

    inline luau::Event& buttonEvent(Inst& i, ButtonEvent e) {
        return *i.events[std::to_underlying(e)];
    }

    inline constexpr const char* kButtonBases[] =
        {"GuiButton", "GuiObject", "GuiBase2d"};
}
