export module ui:types;

import std;

export namespace ui {
    struct UDim {
        float scale = 0.0f;
        float offset = 0.0f;

        bool operator==(const UDim&) const = default;
    };

    struct UDim2 {
        UDim x;
        UDim y;

        bool operator==(const UDim2&) const = default;
    };

    struct Vec2 {
        float x = 0.0f;
        float y = 0.0f;

        bool operator==(const Vec2&) const = default;
    };

    // sRGB 0..1
    struct Color {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;

        bool operator==(const Color&) const = default;
    };

    struct Rect {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;

        bool operator==(const Rect&) const = default;
    };

    enum class Kind { Root, Frame, Text, Button };
    enum class AlignX { Left, Center, Right };
    enum class AlignY { Top, Center, Bottom };

    // 기본값은 null(어떤 노드도 가리키지 않음)
    struct NodeId {
        static constexpr std::uint32_t kNullIndex =
            std::numeric_limits<std::uint32_t>::max();

        std::uint32_t index = kNullIndex;
        std::uint32_t generation = 0;

        bool isNull() const { return index == kNullIndex; }
        bool operator==(const NodeId&) const = default;
    };

    enum class DrawKind { Rect, Text };

    struct DrawCmd {
        DrawKind kind = DrawKind::Rect;
        // Text는 글자 시작 좌상단과 잰 크기
        Rect rect;
        std::array<float, 4> rgba{};
        float radius = 0.0f;
        std::string text;
        float textSize = 0.0f;
    };

    using DrawList = std::vector<DrawCmd>;

    using TextMeasure = std::function<Vec2(std::string_view, float size)>;
}
