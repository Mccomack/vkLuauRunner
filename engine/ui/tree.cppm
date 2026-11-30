export module ui:tree;

import std;
import :types;

export namespace ui {
    struct Node {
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

        // 마지막 layout 결과. Root에 닿지 않는 노드는 갱신 안 됨
        Rect abs;
        Rect textAbs;
    };

    // 파괴된 id를 받는 연산은 std::invalid_argument. valid()만 던지지 않음
    class Tree {
       public:
        NodeId create(Kind kind);
        // parent가 null이면 떼어냄. Root는 부모를 가질 수 없음
        void setParent(NodeId id, NodeId parent);
        void destroy(NodeId id);
        bool valid(NodeId id) const;

        Node& node(NodeId id);
        const Node& node(NodeId id) const;
        Kind kind(NodeId id) const;
        NodeId parent(NodeId id) const;
        // 추가한 순서
        std::span<const NodeId> children(NodeId id) const;
        std::span<const NodeId> roots() const { return roots_; }
        std::size_t size() const { return alive_; }

        void layout(
            Vec2 viewport,
            const TextMeasure& measure,
            float topInset = 0.0f
        );
        DrawList build() const;
        // 없으면 null
        NodeId hitTest(Vec2 point) const;

       private:
        struct Slot {
            Node node;
            Kind kind = Kind::Frame;
            NodeId parent;
            std::vector<NodeId> children;
            std::uint32_t generation = 0;
            bool alive = false;
        };

        Slot& slot(NodeId id);
        const Slot& slot(NodeId id) const;
        std::vector<NodeId> paintOrder() const;

        std::vector<Slot> slots_;
        std::vector<std::uint32_t> free_;
        std::vector<NodeId> roots_;
        std::size_t alive_ = 0;
    };
}

namespace ui {
    namespace {
        void detach(std::vector<NodeId>& list, NodeId id) {
            std::erase(list, id);
        }

        float alphaOf(float transparency) {
            float a = 1.0f - transparency;
            // NaN은 0
            if (!(a > 0.0f))
                return 0.0f;
            return std::min(a, 1.0f);
        }

        float place(float origin, float extent, float content, int align) {
            if (align == 0)
                return origin;
            if (align == 1)
                return origin + (extent - content) * 0.5f;
            return origin + extent - content;
        }

        bool drawsText(Kind kind) {
            return kind == Kind::Text || kind == Kind::Button;
        }
    }

    NodeId Tree::create(Kind kind) {
        std::uint32_t index;
        if (!free_.empty()) {
            index = free_.back();
            free_.pop_back();
        } else {
            if (slots_.size() >= NodeId::kNullIndex)
                throw std::length_error("ui::Tree: too many nodes");
            index = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        }
        Slot& s = slots_[index];
        s.node = Node{};
        s.node.interactive = kind == Kind::Button;
        if (kind == Kind::Root)
            s.node.backgroundTransparency = 1.0f;
        s.kind = kind;
        s.parent = NodeId{};
        s.children.clear();
        s.alive = true;
        alive_++;
        NodeId id{index, s.generation};
        if (kind == Kind::Root)
            roots_.push_back(id);
        return id;
    }

    bool Tree::valid(NodeId id) const {
        return id.index < slots_.size() && slots_[id.index].alive &&
               slots_[id.index].generation == id.generation;
    }

    Tree::Slot& Tree::slot(NodeId id) {
        if (!valid(id))
            throw std::invalid_argument("ui::Tree: invalid node id");
        return slots_[id.index];
    }

    const Tree::Slot& Tree::slot(NodeId id) const {
        if (!valid(id))
            throw std::invalid_argument("ui::Tree: invalid node id");
        return slots_[id.index];
    }

    Node& Tree::node(NodeId id) { return slot(id).node; }
    const Node& Tree::node(NodeId id) const { return slot(id).node; }
    Kind Tree::kind(NodeId id) const { return slot(id).kind; }
    NodeId Tree::parent(NodeId id) const { return slot(id).parent; }
    std::span<const NodeId> Tree::children(NodeId id) const {
        return slot(id).children;
    }

    void Tree::setParent(NodeId id, NodeId parent) {
        Slot& s = slot(id);
        if (!parent.isNull()) {
            slot(parent);
            if (s.kind == Kind::Root)
                throw std::invalid_argument("ui::Tree: Root cannot have a parent");
            for (NodeId p = parent; !p.isNull(); p = slots_[p.index].parent)
                if (p == id)
                    throw std::invalid_argument("ui::Tree: cycle");
        }
        if (s.parent == parent)
            return;
        if (!s.parent.isNull())
            detach(slots_[s.parent.index].children, id);
        s.parent = parent;
        if (!parent.isNull())
            slots_[parent.index].children.push_back(id);
    }

    void Tree::destroy(NodeId id) {
        Slot& top = slot(id);
        if (!top.parent.isNull())
            detach(slots_[top.parent.index].children, id);
        if (top.kind == Kind::Root)
            detach(roots_, id);

        std::vector<NodeId> stack{id};
        while (!stack.empty()) {
            NodeId cur = stack.back();
            stack.pop_back();
            Slot& s = slots_[cur.index];
            stack.insert(stack.end(), s.children.begin(), s.children.end());
            s.children.clear();
            s.children.shrink_to_fit();
            s.node = Node{};
            s.parent = NodeId{};
            s.alive = false;
            s.generation++;
            free_.push_back(cur.index);
            alive_--;
        }
    }

    void Tree::layout(
        Vec2 viewport,
        const TextMeasure& measure,
        float topInset
    ) {
        std::vector<NodeId> stack(roots_.rbegin(), roots_.rend());
        while (!stack.empty()) {
            NodeId cur = stack.back();
            stack.pop_back();
            Slot& s = slots_[cur.index];
            Node& n = s.node;
            if (s.kind == Kind::Root) {
                float top = n.ignoreGuiInset ? 0.0f : topInset;
                n.abs = Rect{0.0f, top, viewport.x,
                              std::max(viewport.y - top, 0.0f)};
            } else {
                const Rect& pa = slots_[s.parent.index].node.abs;
                float w = n.size.x.scale * pa.w + n.size.x.offset;
                float h = n.size.y.scale * pa.h + n.size.y.offset;
                float x = pa.x + n.position.x.scale * pa.w +
                          n.position.x.offset - n.anchorPoint.x * w;
                float y = pa.y + n.position.y.scale * pa.h +
                          n.position.y.offset - n.anchorPoint.y * h;
                n.abs = Rect{x, y, w, h};
            }
            if (drawsText(s.kind)) {
                Vec2 m{};
                if (!n.text.empty() && measure)
                    m = measure(n.text, n.textSize);
                n.textAbs = Rect{
                    place(n.abs.x, n.abs.w, m.x, static_cast<int>(n.textAlignX)),
                    place(n.abs.y, n.abs.h, m.y, static_cast<int>(n.textAlignY)),
                    m.x, m.y};
            }
            stack.insert(stack.end(), s.children.rbegin(), s.children.rend());
        }
    }

    std::vector<NodeId> Tree::paintOrder() const {
        std::vector<NodeId> order;
        std::vector<NodeId> stack;
        auto pushSorted = [&](std::span<const NodeId> list) {
            std::vector<NodeId> sorted(list.begin(), list.end());
            std::ranges::stable_sort(sorted, {}, [&](NodeId c) {
                const Slot& cs = slots_[c.index];
                return cs.kind == Kind::Root ? cs.node.displayOrder
                                             : cs.node.zIndex;
            });
            stack.insert(stack.end(), sorted.rbegin(), sorted.rend());
        };
        pushSorted(roots_);
        while (!stack.empty()) {
            NodeId cur = stack.back();
            stack.pop_back();
            const Slot& s = slots_[cur.index];
            if (!s.node.visible)
                continue;
            order.push_back(cur);
            pushSorted(s.children);
        }
        return order;
    }

    DrawList Tree::build() const {
        DrawList out;
        for (NodeId id : paintOrder()) {
            const Slot& s = slots_[id.index];
            const Node& n = s.node;
            if (s.kind == Kind::Root)
                continue;
            float bgAlpha = alphaOf(n.backgroundTransparency);
            if (bgAlpha > 0.0f && n.abs.w > 0.0f && n.abs.h > 0.0f) {
                const Color& c = n.backgroundColor;
                float shorter = std::min(n.abs.w, n.abs.h);
                float radius = n.cornerRadius.scale * shorter + n.cornerRadius.offset;
                out.push_back(DrawCmd{
                    .kind = DrawKind::Rect,
                    .rect = n.abs,
                    .rgba = {c.r, c.g, c.b, bgAlpha},
                    .radius = std::max(radius, 0.0f),
                });
            }
            float textAlpha = alphaOf(n.textTransparency);
            if (drawsText(s.kind) && !n.text.empty() && textAlpha > 0.0f) {
                const Color& c = n.textColor;
                out.push_back(DrawCmd{
                    .kind = DrawKind::Text,
                    .rect = n.textAbs,
                    .rgba = {c.r, c.g, c.b, textAlpha},
                    .text = n.text,
                    .textSize = n.textSize,
                });
            }
        }
        return out;
    }

    NodeId Tree::hitTest(Vec2 point) const {
        std::vector<NodeId> order = paintOrder();
        for (NodeId id : std::views::reverse(order)) {
            const Node& n = slots_[id.index].node;
            if (!n.interactive && !n.active)
                continue;
            const Rect& r = n.abs;
            if (point.x >= r.x && point.x < r.x + r.w && point.y >= r.y &&
                point.y < r.y + r.h)
                return id;
        }
        return NodeId{};
    }
}
