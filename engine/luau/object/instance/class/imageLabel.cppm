module;
#include <lua.h>

export module luau:object.instance.imageLabel;
import :object.instance.core;
import :object.instance.guiObject;
import :object.instance.image;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kImageLabelGroups[] = {
        kGuiObjectProps,
        kImageProps
    };

    inline constexpr const char* kImageLabelBases[] =
        {"GuiLabel", "GuiObject", "GuiBase2d"};

    inline constexpr ClassInfo kImageLabelClass{
        .name = "ImageLabel",
        .kind = ui::Kind::Image,
        .nodeProps = kImageLabelGroups,
        .bases = kImageLabelBases,
        .init = initBox,
    };
}
