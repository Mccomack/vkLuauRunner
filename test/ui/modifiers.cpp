#include <gtest/gtest.h>
import std;
import ui;
import resolver.ui;

using ui::AlignX;
using ui::AlignY;
using ui::DrawKind;
using ui::FillDirection;
using ui::Kind;
using ui::NodeId;
using ui::Rect;
using ui::SortOrder;
using ui::Tree;
using ui::UDim2;

namespace {
    // 바이트당 size * 0.5 폭, 높이 size
    ui::Vec2 fakeMeasure(std::string_view text, float size) {
        return {static_cast<float>(text.size()) * size * 0.5f, size};
    }

    class UiModifierTest : public ::testing::Test {
       protected:
        Tree tree;
        NodeId root = ui::createNode(tree, Kind::Root);

        NodeId child(NodeId parent, UDim2 size, Kind kind = Kind::Frame) {
            NodeId id = ui::createNode(tree, kind);
            tree.node(id).size = size;
            tree.setParent(id, parent);
            return id;
        }

        NodeId box(NodeId parent, float w, float h, Kind kind = Kind::Frame) {
            return child(parent, {{0, w}, {0, h}}, kind);
        }

        void layout(float w = 1000.0f, float h = 1000.0f) {
            resolver::layout(tree, {w, h}, fakeMeasure);
        }

        void expectRect(NodeId id, Rect expected) {
            const Rect& r = tree.node(id).abs;
            EXPECT_FLOAT_EQ(r.x, expected.x);
            EXPECT_FLOAT_EQ(r.y, expected.y);
            EXPECT_FLOAT_EQ(r.w, expected.w);
            EXPECT_FLOAT_EQ(r.h, expected.h);
        }

        std::vector<ui::DrawCmd> drawn(DrawKind kind) {
            std::vector<ui::DrawCmd> out;
            for (ui::DrawCmd& c : resolver::build(tree))
                if (c.kind == kind)
                    out.push_back(std::move(c));
            return out;
        }
    };
}

TEST_F(UiModifierTest, VerticalListStacksInInsertionOrderWithPadding) {
    NodeId list = box(root, 200, 300);
    tree.node(list).listLayout = ui::ListLayout{.padding = {0, 5}};
    NodeId a = box(list, 50, 20);
    NodeId b = box(list, 80, 30);
    tree.node(a).position = {{0.5f, 100}, {0.5f, 100}};
    layout();
    expectRect(a, {0, 0, 50, 20});
    expectRect(b, {0, 25, 80, 30});
    EXPECT_EQ(tree.node(list).contentSize, (ui::Vec2{80, 55}));
}

TEST_F(UiModifierTest, HorizontalListUsesWidthForScalePadding) {
    NodeId list = box(root, 200, 100);
    tree.node(list).listLayout = ui::ListLayout{
        .direction = FillDirection::Horizontal, .padding = {0.1f, 0}
    };
    NodeId a = box(list, 30, 10);
    NodeId b = box(list, 40, 20);
    layout();
    expectRect(a, {0, 0, 30, 10});
    expectRect(b, {50, 0, 40, 20});
    EXPECT_EQ(tree.node(list).contentSize, (ui::Vec2{90, 20}));
}

TEST_F(UiModifierTest, ListSortsByLayoutOrderStably) {
    NodeId list = box(root, 100, 100);
    tree.node(list).listLayout = ui::ListLayout{};
    NodeId a = box(list, 10, 10);
    NodeId b = box(list, 10, 10);
    NodeId c = box(list, 10, 10);
    tree.node(a).layoutOrder = 2;
    tree.node(b).layoutOrder = 1;
    tree.node(c).layoutOrder = 2;
    layout();
    EXPECT_FLOAT_EQ(tree.node(b).abs.y, 0);
    EXPECT_FLOAT_EQ(tree.node(a).abs.y, 10);
    EXPECT_FLOAT_EQ(tree.node(c).abs.y, 20);

    tree.node(list).listLayout->sortOrder = SortOrder::Custom;
    layout();
    EXPECT_FLOAT_EQ(tree.node(a).abs.y, 0);
    EXPECT_FLOAT_EQ(tree.node(b).abs.y, 10);
    EXPECT_FLOAT_EQ(tree.node(c).abs.y, 20);
}

TEST_F(UiModifierTest, ListAlignsStackAndCrossAxis) {
    NodeId list = box(root, 100, 100);
    tree.node(list).listLayout = ui::ListLayout{
        .alignX = AlignX::Right, .alignY = AlignY::Center
    };
    NodeId a = box(list, 20, 10);
    NodeId b = box(list, 40, 30);
    layout();
    expectRect(a, {80, 30, 20, 10});
    expectRect(b, {60, 40, 40, 30});

    tree.node(list).listLayout->direction = FillDirection::Horizontal;
    tree.node(list).listLayout->alignX = AlignX::Center;
    tree.node(list).listLayout->alignY = AlignY::Bottom;
    layout();
    expectRect(a, {20, 90, 20, 10});
    expectRect(b, {40, 70, 40, 30});
}

TEST_F(UiModifierTest, InvisibleListChildTakesNoSpace) {
    NodeId list = box(root, 100, 100);
    tree.node(list).listLayout = ui::ListLayout{.padding = {0, 4}};
    NodeId a = box(list, 10, 10);
    NodeId hidden = box(list, 10, 50);
    NodeId c = box(list, 10, 10);
    tree.node(hidden).visible = false;
    layout();
    EXPECT_FLOAT_EQ(tree.node(a).abs.y, 0);
    EXPECT_FLOAT_EQ(tree.node(c).abs.y, 14);
    EXPECT_EQ(tree.node(list).contentSize, (ui::Vec2{10, 24}));
}

TEST_F(UiModifierTest, ListChildScaleUsesParentArea) {
    NodeId list = box(root, 200, 100);
    tree.node(list).listLayout = ui::ListLayout{};
    NodeId a = child(list, {{0.5f, 0}, {0.25f, 0}});
    NodeId grandchild = box(a, 10, 10);
    tree.node(grandchild).position = {{0, 3}, {0, 4}};
    tree.node(list).position = {{0, 7}, {0, 9}};
    layout();
    expectRect(a, {7, 9, 100, 25});
    expectRect(grandchild, {10, 13, 10, 10});
}

TEST_F(UiModifierTest, PaddingShrinksChildArea) {
    NodeId p = box(root, 200, 100);
    tree.node(p).padding = {
        .top = {0.1f, 0}, .bottom = {0, 10}, .left = {0, 20}, .right = {0.1f, 0}
    };
    NodeId c = child(p, {{1, 0}, {1, 0}});
    NodeId centered = child(p, {{0, 10}, {0, 10}});
    tree.node(centered).position = {{0.5f, 0}, {0.5f, 0}};
    tree.node(centered).anchorPoint = {0.5f, 0.5f};
    layout();
    expectRect(c, {20, 10, 160, 80});
    expectRect(centered, {95, 45, 10, 10});
}

TEST_F(UiModifierTest, PaddingLargerThanNodeClampsToZero) {
    NodeId p = box(root, 20, 20);
    tree.node(p).padding = {.left = {0, 15}, .right = {0, 15}};
    NodeId c = child(p, {{1, 0}, {1, 0}});
    layout();
    expectRect(c, {15, 0, 0, 20});
}

TEST_F(UiModifierTest, PaddingAndListCombine) {
    NodeId p = box(root, 100, 100);
    tree.node(p).padding = {.top = {0, 5}, .left = {0, 6}};
    tree.node(p).listLayout = ui::ListLayout{};
    NodeId a = box(p, 10, 10);
    NodeId b = box(p, 10, 10);
    layout();
    expectRect(a, {6, 5, 10, 10});
    expectRect(b, {6, 15, 10, 10});
}

TEST_F(UiModifierTest, PaddingMovesText) {
    NodeId label = box(root, 100, 40, Kind::Text);
    tree.node(label).text = "ab";
    tree.node(label).textSize = 10;
    tree.node(label).textAlignX = AlignX::Left;
    tree.node(label).textAlignY = AlignY::Top;
    tree.node(label).padding = {.top = {0, 3}, .left = {0, 4}};
    layout();
    EXPECT_EQ(tree.node(label).textAbs, (Rect{4, 3, 10, 10}));
}

TEST_F(UiModifierTest, StrokeGoesOnBackgroundCommand) {
    NodeId a = box(root, 10, 10);
    tree.node(a).stroke = ui::Stroke{.color = {1, 0, 0}, .thickness = 2, .transparency = 0.25f};
    tree.node(a).cornerRadius = {0, 3};
    layout();
    auto rects = drawn(DrawKind::Rect);
    ASSERT_EQ(rects.size(), 1u);
    EXPECT_FLOAT_EQ(rects[0].strokeWidth, 2);
    EXPECT_EQ(rects[0].strokeRgba, (std::array<float, 4>{1, 0, 0, 0.75f}));
    EXPECT_FLOAT_EQ(rects[0].radius, 3);
}

TEST_F(UiModifierTest, StrokeDrawsEvenWithTransparentBackground) {
    NodeId a = box(root, 10, 10);
    tree.node(a).backgroundTransparency = 1;
    tree.node(a).stroke = ui::Stroke{};
    layout();
    auto rects = drawn(DrawKind::Rect);
    ASSERT_EQ(rects.size(), 1u);
    EXPECT_FLOAT_EQ(rects[0].rgba[3], 0);
    EXPECT_FLOAT_EQ(rects[0].strokeWidth, 1);
    EXPECT_FLOAT_EQ(rects[0].strokeRgba[3], 1);
}

TEST_F(UiModifierTest, InvisibleOrThinStrokeIsDropped) {
    NodeId a = box(root, 10, 10);
    tree.node(a).backgroundTransparency = 1;
    tree.node(a).stroke = ui::Stroke{.thickness = 0};
    layout();
    EXPECT_TRUE(drawn(DrawKind::Rect).empty());
    tree.node(a).stroke = ui::Stroke{.transparency = 1};
    EXPECT_TRUE(drawn(DrawKind::Rect).empty());
    tree.node(a).backgroundTransparency = 0;
    auto rects = drawn(DrawKind::Rect);
    ASSERT_EQ(rects.size(), 1u);
    EXPECT_FLOAT_EQ(rects[0].strokeWidth, 0);
}

TEST_F(UiModifierTest, ClipsDescendantsIntersectsNestedClips) {
    NodeId outer = box(root, 100, 100);
    tree.node(outer).clipsDescendants = true;
    NodeId inner = box(outer, 50, 200);
    tree.node(inner).position = {{0, 60}, {0, 10}};
    tree.node(inner).clipsDescendants = true;
    NodeId leaf = box(inner, 30, 30);
    layout();

    auto rects = drawn(DrawKind::Rect);
    ASSERT_EQ(rects.size(), 3u);
    EXPECT_FALSE(rects[0].clip.has_value());
    EXPECT_EQ(rects[1].clip, (Rect{0, 0, 100, 100}));
    EXPECT_EQ(rects[2].clip, (Rect{60, 10, 40, 90}));
    EXPECT_EQ(rects[2].rect, tree.node(leaf).abs);
}

TEST_F(UiModifierTest, NonClippingAncestorsDoNotClip) {
    NodeId outer = box(root, 100, 100);
    NodeId inner = box(outer, 50, 50);
    box(inner, 200, 200);
    layout();
    for (const ui::DrawCmd& c : resolver::build(tree))
        EXPECT_FALSE(c.clip.has_value());
}

TEST_F(UiModifierTest, FullyClippedDescendantsAreSkipped) {
    NodeId outer = box(root, 100, 100);
    tree.node(outer).clipsDescendants = true;
    NodeId inner = box(outer, 50, 50);
    tree.node(inner).position = {{0, 200}, {0, 0}};
    tree.node(inner).clipsDescendants = true;
    box(inner, 10, 10);
    layout();
    EXPECT_EQ(drawn(DrawKind::Rect).size(), 2u);
}

TEST_F(UiModifierTest, ClipAppliesToTextAndImage) {
    NodeId outer = box(root, 20, 20);
    tree.node(outer).clipsDescendants = true;
    NodeId label = box(outer, 100, 10, Kind::Text);
    tree.node(label).text = "hello";
    NodeId pic = box(outer, 40, 40, Kind::Image);
    tree.node(pic).image = "a.png";
    layout();
    auto texts = drawn(DrawKind::Text);
    auto images = drawn(DrawKind::Image);
    ASSERT_EQ(texts.size(), 1u);
    ASSERT_EQ(images.size(), 1u);
    EXPECT_EQ(texts[0].clip, (Rect{0, 0, 20, 20}));
    EXPECT_EQ(images[0].clip, (Rect{0, 0, 20, 20}));
}

TEST_F(UiModifierTest, HitTestIgnoresClippedArea) {
    NodeId outer = box(root, 100, 100);
    tree.node(outer).clipsDescendants = true;
    NodeId button = box(outer, 50, 50, Kind::Button);
    tree.node(button).position = {{0, 80}, {0, 80}};
    layout();
    EXPECT_EQ(resolver::hitTest(tree, {90, 90}), button);
    EXPECT_TRUE(resolver::hitTest(tree, {110, 110}).isNull());

    tree.node(outer).clipsDescendants = false;
    EXPECT_EQ(resolver::hitTest(tree, {110, 110}), button);
}

TEST_F(UiModifierTest, ClippedButtonLetsLowerButtonReceiveHit) {
    NodeId low = box(root, 200, 200, Kind::Button);
    NodeId outer = box(root, 100, 100);
    tree.node(outer).clipsDescendants = true;
    NodeId high = box(outer, 200, 200, Kind::Button);
    layout();
    EXPECT_EQ(resolver::hitTest(tree, {50, 50}), high);
    EXPECT_EQ(resolver::hitTest(tree, {150, 150}), low);
}

TEST_F(UiModifierTest, ImageNodesDrawImageAfterBackground) {
    NodeId pic = box(root, 40, 30, Kind::Image);
    tree.node(pic).image = "asset/icon.png";
    tree.node(pic).imageColor = {0.5f, 1, 1};
    tree.node(pic).imageTransparency = 0.5f;
    tree.node(pic).cornerRadius = {0.5f, 0};
    layout();
    auto list = resolver::build(tree);
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].kind, DrawKind::Rect);
    EXPECT_EQ(list[1].kind, DrawKind::Image);
    EXPECT_EQ(list[1].image, "asset/icon.png");
    EXPECT_EQ(list[1].rect, (Rect{0, 0, 40, 30}));
    EXPECT_EQ(list[1].rgba, (std::array<float, 4>{0.5f, 1, 1, 0.5f}));
    EXPECT_FLOAT_EQ(list[1].radius, 15);
}

TEST_F(UiModifierTest, EmptyOrTransparentImageIsSkipped) {
    NodeId pic = box(root, 40, 30, Kind::Image);
    layout();
    EXPECT_TRUE(drawn(DrawKind::Image).empty());
    tree.node(pic).image = "a.png";
    tree.node(pic).imageTransparency = 1;
    EXPECT_TRUE(drawn(DrawKind::Image).empty());
    NodeId frame = box(root, 10, 10);
    tree.node(frame).image = "a.png";
    EXPECT_TRUE(drawn(DrawKind::Image).empty());
}

TEST_F(UiModifierTest, ImageButtonIsInteractive) {
    NodeId b = box(root, 10, 10, Kind::ImageButton);
    NodeId l = box(root, 10, 10, Kind::Image);
    EXPECT_TRUE(tree.node(b).interactive);
    EXPECT_FALSE(tree.node(l).interactive);
    layout();
    EXPECT_EQ(resolver::hitTest(tree, {5, 5}), b);
}

TEST(UiWrapText, BreaksAtSpacesGreedily) {
    // 바이트당 5px
    auto lines = resolver::wrapText("aa bb cc dd", 10, 25, fakeMeasure);
    EXPECT_EQ(lines, (std::vector<std::string>{"aa bb", "cc dd"}));
}

TEST(UiWrapText, KeepsNewlinesAndEmptyLines) {
    auto lines = resolver::wrapText("a\n\nb", 10, 100, fakeMeasure);
    EXPECT_EQ(lines, (std::vector<std::string>{"a", "", "b"}));
}

TEST(UiWrapText, LongWordBreaksByCharacter) {
    auto lines = resolver::wrapText("abcdefg hi", 10, 15, fakeMeasure);
    EXPECT_EQ(lines, (std::vector<std::string>{"abc", "def", "g", "hi"}));
}

TEST(UiWrapText, NeverSplitsUtf8Sequence) {
    // "가나다": 글자당 3바이트, 15px. 폭 20이면 한 줄에 한 글자
    auto lines = resolver::wrapText("가나다", 10, 20, fakeMeasure);
    EXPECT_EQ(lines, (std::vector<std::string>{"가", "나", "다"}));
}

TEST(UiWrapText, NarrowerThanOneCharacterStillProgresses) {
    auto lines = resolver::wrapText("abc", 10, 1, fakeMeasure);
    EXPECT_EQ(lines, (std::vector<std::string>{"a", "b", "c"}));
}

TEST(UiWrapText, NonPositiveWidthOnlySplitsNewlines) {
    auto lines = resolver::wrapText("aa bb\ncc", 10, 0, fakeMeasure);
    EXPECT_EQ(lines, (std::vector<std::string>{"aa bb", "cc"}));
    float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_EQ(resolver::wrapText("aa bb", 10, nan, fakeMeasure).size(), 1u);
}

TEST(UiWrapText, LongWordMeasuresLinearly) {
    std::size_t measured = 0;
    ui::TextMeasure counting = [&](std::string_view text, float size) {
        measured += text.size();
        return fakeMeasure(text, size);
    };
    const std::string word(2000, 'a');

    auto lines = resolver::wrapText(word, 10, 15, counting);

    EXPECT_EQ(lines.size(), 667u);
    EXPECT_EQ(lines.back(), "aa");
    EXPECT_LT(measured, word.size() * 10);
}

TEST(UiWrapText, CollapsesRepeatedSpaces) {
    auto lines = resolver::wrapText("  aa   bb ", 10, 100, fakeMeasure);
    EXPECT_EQ(lines, (std::vector<std::string>{"aa bb"}));
}

TEST_F(UiModifierTest, WrappedTextEmitsOneCommandPerAlignedLine) {
    NodeId label = box(root, 30, 100, Kind::Text);
    tree.node(label).text = "aa bb ccc";
    tree.node(label).textSize = 10;
    tree.node(label).textWrapped = true;
    tree.node(label).textAlignX = AlignX::Center;
    tree.node(label).textAlignY = AlignY::Bottom;
    layout();
    auto texts = drawn(DrawKind::Text);
    ASSERT_EQ(texts.size(), 2u);
    EXPECT_EQ(texts[0].text, "aa bb");
    EXPECT_EQ(texts[0].rect, (Rect{2.5f, 80, 25, 10}));
    EXPECT_EQ(texts[1].text, "ccc");
    EXPECT_EQ(texts[1].rect, (Rect{7.5f, 90, 15, 10}));
    EXPECT_EQ(tree.node(label).textAbs, (Rect{2.5f, 80, 25, 20}));
}

TEST_F(UiModifierTest, WrappedTextUsesPaddedWidth) {
    NodeId label = box(root, 40, 100, Kind::Text);
    tree.node(label).text = "aa bb";
    tree.node(label).textSize = 10;
    tree.node(label).textWrapped = true;
    layout();
    EXPECT_EQ(drawn(DrawKind::Text).size(), 1u);
    tree.node(label).padding = {.left = {0, 20}};
    layout();
    EXPECT_EQ(drawn(DrawKind::Text).size(), 2u);
}

TEST_F(UiModifierTest, WrapCacheSkipsMeasureUntilAnInputChanges) {
    int calls = 0;
    ui::TextMeasure counting = [&](std::string_view text, float size) {
        calls++;
        return fakeMeasure(text, size);
    };
    NodeId label = box(root, 30, 100, Kind::Text);
    tree.node(label).text = "aa bb ccc";
    tree.node(label).textSize = 10;
    tree.node(label).textWrapped = true;

    auto relayout = [&](std::uint64_t key, float w = 1000.0f) {
        calls = 0;
        resolver::layout(tree, {w, 1000.0f}, counting, 0.0f, key);
        return calls;
    };

    EXPECT_GT(relayout(1), 0);
    EXPECT_EQ(relayout(1), 0);
    auto texts = drawn(DrawKind::Text);
    ASSERT_EQ(texts.size(), 2u);
    EXPECT_EQ(texts[1].text, "ccc");

    tree.node(label).text = "aa bb ccc d";
    EXPECT_GT(relayout(1), 0);
    EXPECT_EQ(relayout(1), 0);

    tree.node(label).textSize = 5;
    EXPECT_GT(relayout(1), 0);
    EXPECT_EQ(relayout(1), 0);

    tree.node(label).size = {{0, 60}, {0, 100}};
    EXPECT_GT(relayout(1), 0);
    EXPECT_EQ(relayout(1), 0);

    EXPECT_GT(relayout(2), 0);
    EXPECT_EQ(relayout(2), 0);

    tree.node(root).padding = {.left = {0, 1}};
    tree.node(label).size = {{1, 0}, {0, 100}};
    EXPECT_GT(relayout(2, 500.0f), 0);
    EXPECT_EQ(relayout(2, 500.0f), 0);
}

TEST_F(UiModifierTest, WrapCacheIsOffWithoutAKey) {
    int calls = 0;
    ui::TextMeasure counting = [&](std::string_view text, float size) {
        calls++;
        return fakeMeasure(text, size);
    };
    NodeId label = box(root, 30, 100, Kind::Text);
    tree.node(label).text = "aa bb ccc";
    tree.node(label).textSize = 10;
    tree.node(label).textWrapped = true;

    resolver::layout(tree, {1000, 1000}, counting);
    int first = calls;
    resolver::layout(tree, {1000, 1000}, counting);
    EXPECT_EQ(calls, first * 2);

    resolver::layout(tree, {1000, 1000}, counting, 0.0f, 7);
    calls = 0;
    resolver::layout(tree, {1000, 1000}, counting);
    EXPECT_EQ(calls, first);
}

TEST_F(UiModifierTest, WrapCacheDoesNotLeakIntoARecycledSlot) {
    ui::TextMeasure m = fakeMeasure;
    NodeId label = box(root, 30, 100, Kind::Text);
    tree.node(label).text = "aa bb ccc";
    tree.node(label).textSize = 10;
    tree.node(label).textWrapped = true;
    resolver::layout(tree, {1000, 1000}, m, 0.0f, 1);
    tree.destroy(label);

    NodeId again = box(root, 30, 100, Kind::Text);
    ASSERT_EQ(again.index, label.index);
    tree.node(again).text = "zz";
    tree.node(again).textSize = 10;
    tree.node(again).textWrapped = true;
    resolver::layout(tree, {1000, 1000}, m, 0.0f, 1);
    auto texts = drawn(DrawKind::Text);
    ASSERT_EQ(texts.size(), 1u);
    EXPECT_EQ(texts[0].text, "zz");
}

TEST_F(UiModifierTest, UnwrappedTextStaysOneCommand) {
    NodeId label = box(root, 10, 100, Kind::Text);
    tree.node(label).text = "aa bb cc";
    layout();
    auto texts = drawn(DrawKind::Text);
    ASSERT_EQ(texts.size(), 1u);
    EXPECT_EQ(texts[0].text, "aa bb cc");
    EXPECT_TRUE(tree.node(label).textLines.empty());
}
