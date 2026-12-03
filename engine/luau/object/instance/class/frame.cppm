module;
#include <lua.h>

export module luau:object.instance.frame;
import :object.instance.core;
import :object.instance.guiObject;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kFrameGroups[] = {
        kGuiObjectProps
    };

    inline constexpr const char* kFrameBases[] = {"GuiObject", "GuiBase2d"};

    inline constexpr ClassInfo kFrameClass{
        .name = "Frame",
        .kind = ui::Kind::Frame,
        .nodeProps = kFrameGroups,
        .bases = kFrameBases,
        .init = initBox,
    };
}
