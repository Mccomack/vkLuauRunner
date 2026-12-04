export module luau:object.instance.luauClasses;
import :object.instance.classes;
import :object.instance.luauProps;
import :object.instance.screenGui;
import :object.instance.frame;
import :object.instance.textLabel;
import :object.instance.textButton;
import :object.instance.imageLabel;
import :object.instance.imageButton;
import :object.instance.uiCorner;
import :object.instance.uiListLayout;
import :object.instance.uiPadding;
import :object.instance.uiStroke;

import std;

namespace luau::instance {
    // 클래스별 속성 표. 값 변환만 함
    struct LuauClass {
        std::span<const std::span<const NodeProp>> nodeProps = {};
        std::span<const ModProp> modProps = {};
    };

    const LuauClass& luauClassOf(Class c);
}

namespace {
    using luau::instance::LuauClass;

    // Class 순서
    constexpr LuauClass kLuauClasses[] = {
        {.nodeProps = luau::instance::kScreenGuiGroups},
        {.nodeProps = luau::instance::kFrameGroups},
        {.nodeProps = luau::instance::kTextLabelGroups},
        {.nodeProps = luau::instance::kTextButtonGroups},
        {.nodeProps = luau::instance::kImageLabelGroups},
        {.nodeProps = luau::instance::kImageButtonGroups},
        {.modProps = luau::instance::kUICornerProps},
        {.modProps = luau::instance::kUIListLayoutProps},
        {.modProps = luau::instance::kUIPaddingProps},
        {.modProps = luau::instance::kUIStrokeProps},
        {},
    };
    static_assert(std::size(kLuauClasses) == luau::instance::kClassCount);
}

namespace luau::instance {
    const LuauClass& luauClassOf(Class c) {
        return kLuauClasses[static_cast<std::size_t>(c)];
    }
}
