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

    enum class Kind { Root, Frame, Text, Button, Image, ImageButton };
    enum class AlignX { Left, Center, Right };
    enum class AlignY { Top, Center, Bottom };
    enum class FillDirection { Horizontal, Vertical };
    // Custom은 추가 순서
    enum class SortOrder { LayoutOrder, Custom };

    // UIListLayout. Padding scale은 진행 방향 크기 기준
    struct ListLayout {
        FillDirection direction = FillDirection::Vertical;
        UDim padding;
        AlignX alignX = AlignX::Left;
        AlignY alignY = AlignY::Top;
        SortOrder sortOrder = SortOrder::LayoutOrder;

        bool operator==(const ListLayout&) const = default;
    };

    // UIPadding. 위아래 scale은 높이, 좌우는 폭 기준
    struct Padding {
        UDim top;
        UDim bottom;
        UDim left;
        UDim right;

        bool operator==(const Padding&) const = default;
    };

    // UIStroke(Border). 테두리 바깥으로 thickness px
    struct Stroke {
        Color color;
        float thickness = 1.0f;
        float transparency = 0.0f;

        bool operator==(const Stroke&) const = default;
    };

    // 기본값은 null(어떤 노드도 가리키지 않음)
    struct NodeId {
        static constexpr std::uint32_t kNullIndex =
            std::numeric_limits<std::uint32_t>::max();

        std::uint32_t index = kNullIndex;
        std::uint32_t generation = 0;

        bool isNull() const { return index == kNullIndex; }
        bool operator==(const NodeId&) const = default;
    };

    enum class DrawKind { Rect, Text, Image };

    struct DrawCmd {
        DrawKind kind = DrawKind::Rect;
        // Text는 글자 시작 좌상단과 잰 크기
        Rect rect;
        // Image는 곱할 색과 알파
        std::array<float, 4> rgba{};
        float radius = 0.0f;
        std::string text;
        float textSize = 0.0f;
        // 콘텐츠 루트 기준 PNG 경로
        std::string image;
        float strokeWidth = 0.0f;
        std::array<float, 4> strokeRgba{};
        // 조상 ClipsDescendants 사각형의 교집합
        std::optional<Rect> clip;
    };

    using DrawList = std::vector<DrawCmd>;

    using TextMeasure = std::function<Vec2(std::string_view, float size)>;
}
