export module luau:object.instance.classes;
import ui;

import std;

namespace luau::instance {
    enum class Class {
        ScreenGui,
        Frame,
        TextLabel,
        TextButton,
        ImageLabel,
        ImageButton,
        UICorner,
        UIListLayout,
        UIPadding,
        UIStroke,
        Window
    };

    constexpr std::size_t kClassCount = 11;

    // 수식자 Instance가 들고 있는 값
    struct Modifiers {
        ui::UDim corner{0.0f, 8.0f};
        ui::ListLayout list;
        ui::Padding padding;
        ui::Stroke stroke;
        bool strokeEnabled = true;
    };

    enum class ButtonEvent : std::size_t {
        Click,
        Down,
        Up,
        Enter,
        Leave,
        Activated
    };

    // ButtonEvent 순서
    inline constexpr const char* kButtonEvents[] = {
        "MouseButton1Click",
        "MouseButton1Down",
        "MouseButton1Up",
        "MouseEnter",
        "MouseLeave",
        "Activated",
    };

    struct ClassInfo {
        const char* name;
        // 노드 없는 클래스(수식자, Window)는 nullopt
        std::optional<ui::Kind> kind = std::nullopt;
        // 공통 이벤트 뒤의 클래스 이벤트
        std::span<const char* const> events = {};
        // 자기 이름 밖의 IsA 대상
        std::span<const char* const> bases = {};
        void (*init)(ui::Node&) = nullptr;
        // 수식자만. 부모 노드에 반영, mod가 null이면 기본값
        void (*modify)(const Modifiers* mod, ui::Node&) = nullptr;
        bool button = false;
    };

    const ClassInfo& classOf(Class c);
    std::optional<Class> findClass(std::string_view name);

    inline const char* nameOf(Class c) {
        return classOf(c).name;
    }

    inline bool hasNode(Class c) {
        return classOf(c).kind.has_value();
    }

    inline bool isModifier(Class c) {
        return classOf(c).modify != nullptr;
    }
}

namespace {
    using luau::instance::ClassInfo;
    using luau::instance::Modifiers;

    void initBox(ui::Node& n) {
        n.size = {{0.0f, 100.0f}, {0.0f, 100.0f}};
    }

    void initText(ui::Node& n, const char* text) {
        n.size = {{0.0f, 200.0f}, {0.0f, 50.0f}};
        n.text = text;
    }

    constexpr const char* kScreenGuiBases[] =
        {"LayerCollector", "GuiBase2d", "Instance"};
    constexpr const char* kFrameBases[] =
        {"GuiObject", "GuiBase2d", "Instance"};
    constexpr const char* kLabelBases[] =
        {"GuiLabel", "GuiObject", "GuiBase2d", "Instance"};
    constexpr const char* kButtonBases[] =
        {"GuiButton", "GuiObject", "GuiBase2d", "Instance"};
    constexpr const char* kModifierBases[] = {"UIComponent", "Instance"};
    constexpr const char* kListLayoutBases[] =
        {"UIGridStyleLayout", "UILayout", "UIComponent", "Instance"};
    constexpr const char* kInstanceBases[] = {"Instance"};

    // Class 순서
    constexpr ClassInfo kClasses[] = {
        {
            .name = "ScreenGui",
            .kind = ui::Kind::Root,
            .bases = kScreenGuiBases,
        },
        {
            .name = "Frame",
            .kind = ui::Kind::Frame,
            .bases = kFrameBases,
            .init = initBox,
        },
        {
            .name = "TextLabel",
            .kind = ui::Kind::Text,
            .bases = kLabelBases,
            .init = [](ui::Node& n) { initText(n, "Label"); },
        },
        {
            .name = "TextButton",
            .kind = ui::Kind::Button,
            .events = luau::instance::kButtonEvents,
            .bases = kButtonBases,
            .init = [](ui::Node& n) { initText(n, "Button"); },
            .button = true,
        },
        {
            .name = "ImageLabel",
            .kind = ui::Kind::Image,
            .bases = kLabelBases,
            .init = initBox,
        },
        {
            .name = "ImageButton",
            .kind = ui::Kind::ImageButton,
            .events = luau::instance::kButtonEvents,
            .bases = kButtonBases,
            .init = initBox,
            .button = true,
        },
        {
            .name = "UICorner",
            .bases = kModifierBases,
            .modify =
                [](const Modifiers* mod, ui::Node& n) {
                    n.cornerRadius = mod ? mod->corner : ui::UDim{};
                },
        },
        {
            .name = "UIListLayout",
            .bases = kListLayoutBases,
            .modify =
                [](const Modifiers* mod, ui::Node& n) {
                    n.listLayout =
                        mod ? std::optional(mod->list) : std::nullopt;
                },
        },
        {
            .name = "UIPadding",
            .bases = kModifierBases,
            .modify =
                [](const Modifiers* mod, ui::Node& n) {
                    n.padding = mod ? mod->padding : ui::Padding{};
                },
        },
        {
            .name = "UIStroke",
            .bases = kModifierBases,
            .modify =
                [](const Modifiers* mod, ui::Node& n) {
                    n.stroke = mod && mod->strokeEnabled
                                   ? std::optional(mod->stroke)
                                   : std::nullopt;
                },
        },
        {
            .name = "Window",
            .bases = kInstanceBases,
        },
    };
    static_assert(std::size(kClasses) == luau::instance::kClassCount);
}

namespace luau::instance {
    const ClassInfo& classOf(Class c) {
        return kClasses[static_cast<std::size_t>(c)];
    }

    std::optional<Class> findClass(std::string_view name) {
        for (std::size_t k = 0; k < std::size(kClasses); k++)
            if (name == kClasses[k].name)
                return static_cast<Class>(k);
        return std::nullopt;
    }
}
