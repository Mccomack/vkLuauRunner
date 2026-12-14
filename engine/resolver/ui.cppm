export module resolver.ui;

import std;
import tree;
import ui;

using namespace ui;

namespace resolver {
    // 공백에서 끊고, width를 넘는 단어는 글자 단위로 끊음.
    // width가 0 이하거나 NaN이면 줄바꿈 문자로만 나눔
    export std::vector<std::string> wrapText(
        std::string_view text,
        float size,
        float width,
        const TextMeasure& measure
    );

    namespace {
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
            ui::Node& n,
            const Rect& area,
            const TextMeasure& measure,
            WrapCache& cache,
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

    namespace {
        void placeChildren(Tree& tree, NodeId id, Rect area) {
            Node& parent = tree.node(id);
            std::span<const NodeId> children = tree.children(id);
            parent.contentSize = {};
            if (!parent.listLayout) {
                for (NodeId c : children) {
                    Node& n = tree.node(c);
                    Vec2 size = sizeIn(n, area);
                    n.abs = Rect{
                        area.x + n.position.x.scale * area.w +
                            n.position.x.offset - n.anchorPoint.x * size.x,
                        area.y + n.position.y.scale * area.h +
                            n.position.y.offset - n.anchorPoint.y * size.y,
                        size.x,
                        size.y,
                    };
                }
                return;
            }

            const ListLayout& list = *parent.listLayout;
            std::vector<NodeId> order(children.begin(), children.end());
            if (list.sortOrder == SortOrder::LayoutOrder)
                std::ranges::stable_sort(order, {}, [&](NodeId c) {
                    return tree.node(c).layoutOrder;
                });

            bool vertical = list.direction == FillDirection::Vertical;
            float gap =
                list.padding.scale * (vertical ? area.h : area.w) +
                list.padding.offset;
            float total = 0.0f;
            float cross = 0.0f;
            int shown = 0;
            for (NodeId c : order) {
                const Node& n = tree.node(c);
                if (!n.visible)
                    continue;
                Vec2 size = sizeIn(n, area);
                total += vertical ? size.y : size.x;
                cross = std::max(cross, vertical ? size.x : size.y);
                shown++;
            }
            if (shown > 1)
                total += gap * static_cast<float>(shown - 1);
            parent.contentSize =
                vertical ? Vec2{cross, total} : Vec2{total, cross};

            int alignX = static_cast<int>(list.alignX);
            int alignY = static_cast<int>(list.alignY);
            float cursor = vertical ? place(area.y, area.h, total, alignY)
                                    : place(area.x, area.w, total, alignX);
            // 보이지 않는 자식은 자리를 차지하지 않음
            for (NodeId c : order) {
                Node& n = tree.node(c);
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

        // 조상 ClipsDescendants의 교집합. 없으면 nullopt
        std::optional<Rect> clipOf(const Tree& tree, NodeId parent) {
            std::optional<Rect> clip;
            for (NodeId p = parent; !p.isNull(); p = tree.parent(p)) {
                const Node& n = tree.node(p);
                if (n.clipsDescendants)
                    clip = clip ? intersect(*clip, n.abs) : n.abs;
            }
            return clip;
        }

        std::vector<NodeId> paintOrder(const Tree& tree) {
            std::vector<NodeId> order;
            std::vector<NodeId> stack;
            auto pushSorted = [&](std::span<const NodeId> list) {
                std::vector<NodeId> sorted(list.begin(), list.end());
                std::ranges::stable_sort(sorted, {}, [&](NodeId c) {
                    const Node& n = tree.node(c);
                    return n.kind == Kind::Root ? n.displayOrder : n.zIndex;
                });
                stack.insert(stack.end(), sorted.rbegin(), sorted.rend());
            };
            pushSorted(tree.roots());
            while (!stack.empty()) {
                NodeId cur = stack.back();
                stack.pop_back();
                if (!tree.node(cur).visible)
                    continue;
                order.push_back(cur);
                pushSorted(tree.children(cur));
            }
            return order;
        }
    }

    export void layout(
        Tree& tree,
        Vec2 viewport,
        const TextMeasure& measure,
        float topInset = 0.0f,
        std::optional<std::uint64_t> measureKey = std::nullopt
    ) {
        for (NodeId r : tree.roots()) {
            Node& n = tree.node(r);
            float top = n.ignoreGuiInset ? 0.0f : topInset;
            n.abs = Rect{0.0f, top, viewport.x,
                          std::max(viewport.y - top, 0.0f)};
        }
        std::vector<NodeId> stack(tree.roots().rbegin(), tree.roots().rend());
        while (!stack.empty()) {
            NodeId cur = stack.back();
            stack.pop_back();
            Node& n = tree.node(cur);
            Rect area = inset(n.abs, n.padding);
            if (drawsText(n.kind))
                layoutText(n, area, measure, n.wrap, measureKey);
            placeChildren(tree, cur, area);
            std::span<const NodeId> children = tree.children(cur);
            stack.insert(stack.end(), children.rbegin(), children.rend());
        }
    }

    export DrawList build(const Tree& tree, Pointer pointer = {}) {
        DrawList out;
        for (NodeId id : paintOrder(tree)) {
            const Node& n = tree.node(id);
            if (n.kind == Kind::Root)
                continue;
            std::optional<Rect> clip = clipOf(tree, tree.parent(id));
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
            bool button = isButton(n.kind);
            if (button && !n.interactable) {
                bgAlpha *= kDisabledAlpha;
                strokeAlpha *= kDisabledAlpha;
                imageAlpha *= kDisabledAlpha;
                textAlpha *= kDisabledAlpha;
            } else if (button && n.autoButtonColor && id == pointer.hovered) {
                float amount = id == pointer.pressed ? kPressShade : kHoverShade;
                if (bgAlpha > 0.0f)
                    bgColor = shade(bgColor, amount);
                if (n.kind == Kind::ImageButton)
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

            if (drawsImage(n.kind) && hasArea && !n.image.empty() &&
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

            if (drawsText(n.kind) && !n.text.empty() && textAlpha > 0.0f) {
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

    export NodeId hitTest(const Tree& tree, Vec2 point) {
        std::vector<NodeId> order = paintOrder(tree);
        for (NodeId id : std::views::reverse(order)) {
            const Node& n = tree.node(id);
            bool takes = (n.interactive && n.interactable) || n.active;
            if (!takes || !contains(n.abs, point))
                continue;
            std::optional<Rect> clip = clipOf(tree, tree.parent(id));
            if (clip && !contains(*clip, point))
                continue;
            return id;
        }
        return NodeId{};
    }
}
