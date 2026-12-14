export module ui:tree;

import std;
import :types;

export namespace ui {
    struct TextLine {
        std::string text;
        Rect rect;
    };

    // 공백에서 끊고, width를 넘는 단어는 글자 단위로 끊음.
    // width가 0 이하거나 NaN이면 줄바꿈 문자로만 나눔
    std::vector<std::string> wrapText(
        std::string_view text,
        float size,
        float width,
        const TextMeasure& measure
    );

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

        // measureKey: measure 결과가 바뀌면 다른 값. 없으면 줄바꿈 캐시 안 함
        void layout(
            Vec2 viewport,
            const TextMeasure& measure,
            float topInset = 0.0f,
            std::optional<std::uint64_t> measureKey = std::nullopt
        );
        DrawList build() const;
        // 없으면 null
        NodeId hitTest(Vec2 point) const;
        // build의 호버, 눌림 효과용
        void setPointer(NodeId hovered, NodeId pressed);

        struct WrapCache {
            std::string text;
            float size = 0.0f;
            float width = 0.0f;
            std::uint64_t key = 0;
            bool valid = false;
            std::vector<std::pair<std::string, Vec2>> lines;
        };

       private:
        struct Slot {
            Node node;
            WrapCache wrap;
            Kind kind = Kind::Frame;
            NodeId parent;
            std::vector<NodeId> children;
            std::uint32_t generation = 0;
            bool alive = false;
        };

        Slot& slot(NodeId id);
        const Slot& slot(NodeId id) const;
        std::vector<NodeId> paintOrder() const;
        void placeChildren(Slot& s, Rect area);
        // 조상 ClipsDescendants의 교집합. 없으면 nullopt
        std::optional<Rect> clipOf(NodeId parent) const;

        std::vector<Slot> slots_;
        std::vector<std::uint32_t> free_;
        std::vector<NodeId> roots_;
        std::size_t alive_ = 0;
        NodeId hovered_;
        NodeId pressed_;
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

        bool drawsImage(Kind kind) {
            return kind == Kind::Image || kind == Kind::ImageButton;
        }

        bool isButton(Kind kind) {
            return kind == Kind::Button || kind == Kind::ImageButton;
        }

        constexpr float kHoverShade = 0.15f;
        constexpr float kPressShade = 0.3f;
        constexpr float kDisabledAlpha = 0.5f;
        // 어두운 색은 곱해 어둡게 하면 변화가 안 보여 밝게 함
        constexpr float kDarkLuma = 0.5f;

        Color shade(const Color& c, float amount) {
            float luma = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
            if (luma < kDarkLuma)
                return {
                    c.r + (1.0f - c.r) * amount,
                    c.g + (1.0f - c.g) * amount,
                    c.b + (1.0f - c.b) * amount,
                };
            float k = 1.0f - amount;
            return {c.r * k, c.g * k, c.b * k};
        }

        Rect inset(const Rect& r, const Padding& p) {
            float left = p.left.scale * r.w + p.left.offset;
            float right = p.right.scale * r.w + p.right.offset;
            float top = p.top.scale * r.h + p.top.offset;
            float bottom = p.bottom.scale * r.h + p.bottom.offset;
            return Rect{
                r.x + left,
                r.y + top,
                std::max(r.w - left - right, 0.0f),
                std::max(r.h - top - bottom, 0.0f),
            };
        }

        Rect intersect(const Rect& a, const Rect& b) {
            float x0 = std::max(a.x, b.x);
            float y0 = std::max(a.y, b.y);
            float x1 = std::min(a.x + a.w, b.x + b.w);
            float y1 = std::min(a.y + a.h, b.y + b.h);
            return Rect{
                x0, y0, std::max(x1 - x0, 0.0f), std::max(y1 - y0, 0.0f)
            };
        }

        bool contains(const Rect& r, Vec2 p) {
            return p.x >= r.x && p.x < r.x + r.w && p.y >= r.y &&
                   p.y < r.y + r.h;
        }

        Vec2 sizeIn(const Node& n, const Rect& area) {
            return {
                n.size.x.scale * area.w + n.size.x.offset,
                n.size.y.scale * area.h + n.size.y.offset,
            };
        }

        // 다음 UTF-8 글자 시작
        std::size_t nextChar(std::string_view s, std::size_t i) {
            i++;
            while (i < s.size() &&
                   (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80)
                i++;
            return i;
        }

        void wrapParagraph(
            std::string_view para,
            float size,
            float width,
            const TextMeasure& measure,
            std::vector<std::string>& out
        ) {
            auto fits = [&](std::string_view s) {
                return measure(s, size).x <= width;
            };
            const std::size_t before = out.size();
            std::string line;
            for (auto part : std::views::split(para, ' ')) {
                std::string_view word(part.begin(), part.end());
                if (word.empty())
                    continue;
                if (!line.empty()) {
                    std::string joined = line + " " + std::string(word);
                    if (fits(joined)) {
                        line = std::move(joined);
                        continue;
                    }
                    out.push_back(std::move(line));
                    line.clear();
                }
                // 한 줄에 최소 한 글자. 남은 부분 전체를 다시 재면 제곱 비용
                if (!word.empty() && !fits(word)) {
                    for (;;) {
                        std::size_t cut = nextChar(word, 0);
                        while (cut < word.size() &&
                               fits(word.substr(0, nextChar(word, cut))))
                            cut = nextChar(word, cut);
                        if (cut == word.size())
                            break;
                        out.emplace_back(word.substr(0, cut));
                        word.remove_prefix(cut);
                    }
                }
                line = std::string(word);
            }
            if (!line.empty() || out.size() == before)
                out.push_back(std::move(line));
        }

        void layoutText(
            Node& n,
            const Rect& area,
            const TextMeasure& measure,
            Tree::WrapCache& cache,
            std::optional<std::uint64_t> key
        ) {
            n.textLines.clear();
            if (n.textWrapped && !n.text.empty() && measure) {
                bool hit = key && cache.valid && cache.key == *key &&
                           cache.size == n.textSize &&
                           cache.width == area.w && cache.text == n.text;
                if (!hit) {
                    cache.valid = false;
                    cache.lines.clear();
                    for (std::string& t :
                         wrapText(n.text, n.textSize, area.w, measure)) {
                        Vec2 m = measure(t, n.textSize);
                        cache.lines.emplace_back(std::move(t), m);
                    }
                    if (key) {
                        cache.text = n.text;
                        cache.size = n.textSize;
                        cache.width = area.w;
                        cache.key = *key;
                        cache.valid = true;
                    }
                }
                float height = 0.0f;
                for (const auto& [t, m] : cache.lines) {
                    n.textLines.push_back({t, Rect{0.0f, height, m.x, m.y}});
                    height += m.y;
                }
                if (!key) {
                    cache.lines.clear();
                    cache.lines.shrink_to_fit();
                }
                float top = place(
                    area.y, area.h, height, static_cast<int>(n.textAlignY)
                );
                float left = std::numeric_limits<float>::max();
                float right = std::numeric_limits<float>::lowest();
                for (TextLine& l : n.textLines) {
                    l.rect.x = place(
                        area.x, area.w, l.rect.w, static_cast<int>(n.textAlignX)
                    );
                    l.rect.y += top;
                    left = std::min(left, l.rect.x);
                    right = std::max(right, l.rect.x + l.rect.w);
                }
                n.textAbs = Rect{left, top, right - left, height};
                return;
            }
            Vec2 m{};
            if (!n.text.empty() && measure)
                m = measure(n.text, n.textSize);
            n.textAbs = Rect{
                place(area.x, area.w, m.x, static_cast<int>(n.textAlignX)),
                place(area.y, area.h, m.y, static_cast<int>(n.textAlignY)),
                m.x,
                m.y
            };
        }
    }

    std::vector<std::string> wrapText(
        std::string_view text,
        float size,
        float width,
        const TextMeasure& measure
    ) {
        std::vector<std::string> out;
        for (auto part : std::views::split(text, '\n')) {
            std::string_view para(part.begin(), part.end());
            if (!(width > 0.0f) || !measure)
                out.emplace_back(para);
            else
                wrapParagraph(para, size, width, measure, out);
        }
        return out;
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
        s.node.interactive = kind == Kind::Button || kind == Kind::ImageButton;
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
            s.wrap = WrapCache{};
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
        float topInset,
        std::optional<std::uint64_t> measureKey
    ) {
        for (NodeId r : roots_) {
            Node& n = slots_[r.index].node;
            float top = n.ignoreGuiInset ? 0.0f : topInset;
            n.abs = Rect{0.0f, top, viewport.x,
                          std::max(viewport.y - top, 0.0f)};
        }
        std::vector<NodeId> stack(roots_.rbegin(), roots_.rend());
        while (!stack.empty()) {
            NodeId cur = stack.back();
            stack.pop_back();
            Slot& s = slots_[cur.index];
            Rect area = inset(s.node.abs, s.node.padding);
            if (drawsText(s.kind))
                layoutText(s.node, area, measure, s.wrap, measureKey);
            placeChildren(s, area);
            stack.insert(stack.end(), s.children.rbegin(), s.children.rend());
        }
    }

    void Tree::placeChildren(Slot& s, Rect area) {
        Node& parent = s.node;
        parent.contentSize = {};
        if (!parent.listLayout) {
            for (NodeId c : s.children) {
                Node& n = slots_[c.index].node;
                Vec2 size = sizeIn(n, area);
                n.abs = Rect{
                    area.x + n.position.x.scale * area.w + n.position.x.offset -
                        n.anchorPoint.x * size.x,
                    area.y + n.position.y.scale * area.h + n.position.y.offset -
                        n.anchorPoint.y * size.y,
                    size.x,
                    size.y,
                };
            }
            return;
        }

        const ListLayout& list = *parent.listLayout;
        std::vector<NodeId> order(s.children.begin(), s.children.end());
        if (list.sortOrder == SortOrder::LayoutOrder)
            std::ranges::stable_sort(order, {}, [&](NodeId c) {
                return slots_[c.index].node.layoutOrder;
            });

        bool vertical = list.direction == FillDirection::Vertical;
        float gap =
            list.padding.scale * (vertical ? area.h : area.w) +
            list.padding.offset;
        float total = 0.0f;
        float cross = 0.0f;
        int shown = 0;
        for (NodeId c : order) {
            const Node& n = slots_[c.index].node;
            if (!n.visible)
                continue;
            Vec2 size = sizeIn(n, area);
            total += vertical ? size.y : size.x;
            cross = std::max(cross, vertical ? size.x : size.y);
            shown++;
        }
        if (shown > 1)
            total += gap * static_cast<float>(shown - 1);
        parent.contentSize = vertical ? Vec2{cross, total} : Vec2{total, cross};

        int alignX = static_cast<int>(list.alignX);
        int alignY = static_cast<int>(list.alignY);
        float cursor = vertical ? place(area.y, area.h, total, alignY)
                                : place(area.x, area.w, total, alignX);
        // 보이지 않는 자식은 자리를 차지하지 않음
        for (NodeId c : order) {
            Node& n = slots_[c.index].node;
            Vec2 size = sizeIn(n, area);
            if (vertical) {
                float x = place(area.x, area.w, size.x, alignX);
                n.abs = Rect{x, cursor, size.x, size.y};
                if (n.visible)
                    cursor += size.y + gap;
            } else {
                float y = place(area.y, area.h, size.y, alignY);
                n.abs = Rect{cursor, y, size.x, size.y};
                if (n.visible)
                    cursor += size.x + gap;
            }
        }
    }

    std::optional<Rect> Tree::clipOf(NodeId parent) const {
        std::optional<Rect> clip;
        for (NodeId p = parent; !p.isNull(); p = slots_[p.index].parent) {
            const Node& n = slots_[p.index].node;
            if (n.clipsDescendants)
                clip = clip ? intersect(*clip, n.abs) : n.abs;
        }
        return clip;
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
            std::optional<Rect> clip = clipOf(s.parent);
            if (clip && (clip->w <= 0.0f || clip->h <= 0.0f))
                continue;
            bool hasArea = n.abs.w > 0.0f && n.abs.h > 0.0f;
            float shorter = std::min(n.abs.w, n.abs.h);
            float radius = std::max(
                n.cornerRadius.scale * shorter + n.cornerRadius.offset, 0.0f
            );

            float bgAlpha = alphaOf(n.backgroundTransparency);
            float strokeAlpha = 0.0f;
            if (n.stroke && n.stroke->thickness > 0.0f)
                strokeAlpha = alphaOf(n.stroke->transparency);
            float imageAlpha = alphaOf(n.imageTransparency);
            float textAlpha = alphaOf(n.textTransparency);
            Color bgColor = n.backgroundColor;
            Color imageColor = n.imageColor;
            Color textColor = n.textColor;
            bool button = isButton(s.kind);
            if (button && !n.interactable) {
                bgAlpha *= kDisabledAlpha;
                strokeAlpha *= kDisabledAlpha;
                imageAlpha *= kDisabledAlpha;
                textAlpha *= kDisabledAlpha;
            } else if (button && n.autoButtonColor && id == hovered_) {
                float amount = id == pressed_ ? kPressShade : kHoverShade;
                if (bgAlpha > 0.0f)
                    bgColor = shade(bgColor, amount);
                if (s.kind == Kind::ImageButton)
                    imageColor = shade(imageColor, amount);
                else if (bgAlpha <= 0.0f)
                    textColor = shade(textColor, amount);
            }
            if (hasArea && (bgAlpha > 0.0f || strokeAlpha > 0.0f)) {
                const Color& c = bgColor;
                DrawCmd cmd{
                    .kind = DrawKind::Rect,
                    .rect = n.abs,
                    .rgba = {c.r, c.g, c.b, bgAlpha},
                    .radius = radius,
                    .clip = clip,
                };
                if (strokeAlpha > 0.0f) {
                    const Color& sc = n.stroke->color;
                    cmd.strokeWidth = n.stroke->thickness;
                    cmd.strokeRgba = {sc.r, sc.g, sc.b, strokeAlpha};
                }
                out.push_back(std::move(cmd));
            }

            if (drawsImage(s.kind) && hasArea && !n.image.empty() &&
                imageAlpha > 0.0f) {
                const Color& c = imageColor;
                out.push_back(DrawCmd{
                    .kind = DrawKind::Image,
                    .rect = n.abs,
                    .rgba = {c.r, c.g, c.b, imageAlpha},
                    .radius = radius,
                    .image = n.image,
                    .clip = clip,
                });
            }

            if (drawsText(s.kind) && !n.text.empty() && textAlpha > 0.0f) {
                const Color& c = textColor;
                auto pushText = [&](const std::string& t, const Rect& r) {
                    if (t.empty())
                        return;
                    out.push_back(DrawCmd{
                        .kind = DrawKind::Text,
                        .rect = r,
                        .rgba = {c.r, c.g, c.b, textAlpha},
                        .text = t,
                        .textSize = n.textSize,
                        .clip = clip,
                    });
                };
                if (n.textWrapped)
                    for (const TextLine& l : n.textLines)
                        pushText(l.text, l.rect);
                else
                    pushText(n.text, n.textAbs);
            }
        }
        return out;
    }

    NodeId Tree::hitTest(Vec2 point) const {
        std::vector<NodeId> order = paintOrder();
        for (NodeId id : std::views::reverse(order)) {
            const Slot& s = slots_[id.index];
            const Node& n = s.node;
            bool takes = (n.interactive && n.interactable) || n.active;
            if (!takes || !contains(n.abs, point))
                continue;
            std::optional<Rect> clip = clipOf(s.parent);
            if (clip && !contains(*clip, point))
                continue;
            return id;
        }
        return NodeId{};
    }

    void Tree::setPointer(NodeId hovered, NodeId pressed) {
        hovered_ = hovered;
        pressed_ = pressed;
    }
}
