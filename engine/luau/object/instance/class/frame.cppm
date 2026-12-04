module;
#include <lua.h>

export module luau:object.instance.frame;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import :object.instance.guiObject;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kFrameGroups[] = {
        kGuiObjectProps
    };
}
