module;
#include <lua.h>

export module luau:object.instance.textLabel;
import :object.instance.core;
import :object.instance.guiObject;
import :object.instance.text;
import ui;

import std;

namespace luau::instance {
    inline constexpr std::span<const NodeProp> kTextLabelGroups[] = {
        kGuiObjectProps,
        kTextProps
    };

    inline constexpr const char* kTextLabelBases[] =
        {"GuiLabel", "GuiObject", "GuiBase2d"};

    inline constexpr ClassInfo kTextLabelClass{
        .name = "TextLabel",
        .kind = ui::Kind::Text,
        .nodeProps = kTextLabelGroups,
        .bases = kTextLabelBases,
        .init = [](ui::Node& n) { initText(n, "Label"); },
    };
}
