module;
#include <lua.h>

export module luau:object.instance.classes;
import :object.instance.core;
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
import :object.instance.window;

import std;

namespace {
    using luau::instance::ClassInfo;

    // Class 순서
    constexpr const ClassInfo* kClasses[] = {
        &luau::instance::kScreenGuiClass,
        &luau::instance::kFrameClass,
        &luau::instance::kTextLabelClass,
        &luau::instance::kTextButtonClass,
        &luau::instance::kImageLabelClass,
        &luau::instance::kImageButtonClass,
        &luau::instance::kUICornerClass,
        &luau::instance::kUIListLayoutClass,
        &luau::instance::kUIPaddingClass,
        &luau::instance::kUIStrokeClass,
        &luau::instance::kWindowClass,
    };
    static_assert(std::size(kClasses) == luau::instance::kClassCount);
}

namespace luau::instance {
    const ClassInfo& classOf(Class c) {
        return *kClasses[static_cast<std::size_t>(c)];
    }

    std::optional<Class> findClass(std::string_view name) {
        for (std::size_t k = 0; k < std::size(kClasses); k++)
            if (name == kClasses[k]->name)
                return static_cast<Class>(k);
        return std::nullopt;
    }
}
