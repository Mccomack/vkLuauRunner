module;
#include <lua.h>

export module luau:object.instance.textLabel;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.luauProps;
import :object.instance.guiObject;
import :object.instance.text;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kTextLabelGroups[] = {
        kGuiObjectProps,
        kTextProps
    };
}
