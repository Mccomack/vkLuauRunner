export module ui:tree;

import std;
import tree;
import :types;

export namespace ui {
    struct TextLine {
        std::string text;
        Rect rect;
    };

    // 줄바꿈 결과 캐시. 리졸버만 씀
    struct WrapCache {
        std::string text;
        float size = 0.0f;
        float width = 0.0f;
        std::uint64_t key = 0;
        bool valid = false;
        std::vector<std::pair<std::string, Vec2>> lines;
    };

    struct Node {
        Kind kind = Kind::Frame;
        UDim2 position;
        UDim2 size;
        Vec2 anchorPoint;
        Color backgroundColor{1.0f, 1.0f, 1.0f};
        float backgroundTransparency = 0.0f;
        bool visible = true;
        int zIndex = 1;
        // scale은 min(w, h) 기준
        UDim cornerRadius;
        std::string text;
        Color textColor;
        float textTransparency = 0.0f;
        float textSize = 14.0f;
        AlignX textAlignX = AlignX::Center;
        AlignY textAlignY = AlignY::Center;
        bool interactive = false;
        // 투명해도 사각형 안의 입력을 삼킴
        bool active = false;
        // Root만: 큰 값이 위
        int displayOrder = 0;
        // Root만: false면 topInset만큼 아래에서 시작
        bool ignoreGuiInset = true;
        bool textWrapped = false;
        int layoutOrder = 0;
        bool clipsDescendants = false;
        std::optional<ListLayout> listLayout;
        Padding padding;
        std::optional<Stroke> stroke;
        std::string image;
        Color imageColor{1.0f, 1.0f, 1.0f};
        float imageTransparency = 0.0f;
        // Button, ImageButton만 그리기에 반영
        bool autoButtonColor = true;
        // false면 입력을 받지 않음. 자손에는 영향 없음
        bool interactable = true;

        // 마지막 layout 결과. Root에 닿지 않는 노드는 갱신 안 됨
        Rect abs;
        Rect textAbs;
        // textWrapped일 때 줄별 위치
        std::vector<TextLine> textLines;
        // listLayout이 있을 때 자식이 차지한 크기
        Vec2 contentSize;
        WrapCache wrap;
    };

    using Tree = ::tree::Tree<Node>;

    // Button, ImageButton은 입력을 받고 Root는 배경이 투명
    inline NodeId createNode(Tree& tree, Kind kind) {
        Node n;
        n.kind = kind;
        n.interactive = kind == Kind::Button || kind == Kind::ImageButton;
        if (kind == Kind::Root)
            n.backgroundTransparency = 1.0f;
        return tree.create(std::move(n), kind == Kind::Root);
    }
}
