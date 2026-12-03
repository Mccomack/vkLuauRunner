module;
#include <lua.h>

export module luau:object.instance.imageButton;
import :object.instance.core;
import :object.instance.guiObject;
import :object.instance.image;
import :object.instance.button;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kImageButtonGroups[] =
        {kGuiObjectProps, kImageProps, kButtonProps};

    inline constexpr ClassInfo kImageButtonClass{
        .name = "ImageButton",
        .kind = ui::Kind::ImageButton,
        .nodeProps = kImageButtonGroups,
        .events = kButtonEvents,
        .bases = kButtonBases,
        .init = initBox,
        .button = true,
    };
}
