module;
#include <lua.h>

export module luau:object.instance.textButton;
import :object.instance.core;
import :object.instance.guiObject;
import :object.instance.text;
import :object.instance.button;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kTextButtonGroups[] =
        {kGuiObjectProps, kTextProps, kButtonProps};

    inline constexpr ClassInfo kTextButtonClass{
        .name = "TextButton",
        .kind = ui::Kind::Button,
        .nodeProps = kTextButtonGroups,
        .events = kButtonEvents,
        .bases = kButtonBases,
        .init = [](ui::Node& n) { initText(n, "Button"); },
        .button = true,
    };
}
