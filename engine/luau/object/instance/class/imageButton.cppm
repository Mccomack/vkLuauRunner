module;
#include <lua.h>

export module luau:object.instance.imageButton;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import :object.instance.guiObject;
import :object.instance.image;
import :object.instance.button;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kImageButtonGroups[] =
        {kGuiObjectProps, kImageProps, kButtonProps};
}
