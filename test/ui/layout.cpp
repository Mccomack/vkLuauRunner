#include <gtest/gtest.h>
import std;
import ui;
import resolver.ui;

using ui::AlignX;
using ui::AlignY;
using ui::Kind;
using ui::NodeId;
using ui::Rect;
using ui::Tree;
using ui::UDim2;

namespace {
    // 글자당 size * 0.5 폭, 높이 size
    ui::Vec2 fakeMeasure(std::string_view text, float size) {
        return {static_cast<float>(text.size()) * size * 0.5f, size};
    }

    class UiLayoutTest : public ::testing::Test {
       protected:
        Tree tree;
        NodeId root = ui::createNode(tree, Kind::Root);

        NodeId child(NodeId parent, UDim2 position, UDim2 size,
                     Kind kind = Kind::Frame) {
            NodeId id = ui::createNode(tree, kind);
            tree.node(id).position = position;
            tree.node(id).size = size;
            tree.setParent(id, parent);
            return id;
        }

        void expectRect(NodeId id, Rect expected) {
            const Rect& r = tree.node(id).abs;
            EXPECT_FLOAT_EQ(r.x, expected.x);
            EXPECT_FLOAT_EQ(r.y, expected.y);
            EXPECT_FLOAT_EQ(r.w, expected.w);
            EXPECT_FLOAT_EQ(r.h, expected.h);
        }
    };
}

TEST_F(UiLayoutTest, ScalePlusOffset) {
    NodeId a = child(root, {{0.25f, 10.0f}, {0.5f, -20.0f}},
                     {{0.5f, 4.0f}, {0.1f, 6.0f}});
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(a, {210.0f, 280.0f, 404.0f, 66.0f});
}

TEST_F(UiLayoutTest, AnchorPointShiftsBySelfSize) {
    NodeId a = child(root, {{0.5f, 0.0f}, {0.5f, 0.0f}},
                     {{0.0f, 240.0f}, {0.0f, 120.0f}});
    tree.node(a).anchorPoint = {0.5f, 0.5f};
    NodeId b = child(root, {{1.0f, 0.0f}, {1.0f, 0.0f}},
                     {{0.0f, 100.0f}, {0.0f, 50.0f}});
    tree.node(b).anchorPoint = {1.0f, 1.0f};
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(a, {280.0f, 240.0f, 240.0f, 120.0f});
    expectRect(b, {700.0f, 550.0f, 100.0f, 50.0f});
}

TEST_F(UiLayoutTest, ThreeLevelsNest) {
    NodeId a = child(root, {{0.0f, 100.0f}, {0.0f, 50.0f}},
                     {{0.5f, 0.0f}, {0.5f, 0.0f}});
    NodeId b = child(a, {{0.5f, 0.0f}, {0.0f, 10.0f}},
                     {{0.5f, 0.0f}, {1.0f, -20.0f}});
    NodeId c = child(b, {{1.0f, -10.0f}, {0.5f, 0.0f}},
                     {{0.0f, 10.0f}, {0.0f, 10.0f}});
    tree.node(c).anchorPoint = {0.0f, 0.5f};
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(a, {100.0f, 50.0f, 400.0f, 300.0f});
    expectRect(b, {300.0f, 60.0f, 200.0f, 280.0f});
    expectRect(c, {490.0f, 195.0f, 10.0f, 10.0f});
}

TEST_F(UiLayoutTest, ZeroSizeParentLeavesOnlyOffsets) {
    NodeId zero = child(root, {{0.0f, 30.0f}, {0.0f, 40.0f}},
                        {{0.0f, 0.0f}, {0.0f, 0.0f}});
    NodeId inner = child(zero, {{0.5f, 5.0f}, {1.0f, -5.0f}},
                         {{1.0f, 8.0f}, {0.5f, 2.0f}});
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(zero, {30.0f, 40.0f, 0.0f, 0.0f});
    expectRect(inner, {35.0f, 35.0f, 8.0f, 2.0f});
}

TEST_F(UiLayoutTest, NegativeOffsetsGoOutsideParent) {
    NodeId a = child(root, {{0.0f, -15.0f}, {0.0f, -25.0f}},
                     {{1.0f, -100.0f}, {0.0f, 50.0f}});
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(a, {-15.0f, -25.0f, 700.0f, 50.0f});
}

TEST_F(UiLayoutTest, RelayoutFollowsViewport) {
    NodeId a = child(root, {{0.5f, 0.0f}, {0.5f, 0.0f}},
                     {{0.5f, 0.0f}, {0.5f, 0.0f}});
    tree.node(a).anchorPoint = {0.5f, 0.5f};
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(a, {200.0f, 150.0f, 400.0f, 300.0f});
    resolver::layout(tree, {1000.0f, 200.0f}, fakeMeasure);
    expectRect(root, {0.0f, 0.0f, 1000.0f, 200.0f});
    expectRect(a, {250.0f, 50.0f, 500.0f, 100.0f});
}

TEST_F(UiLayoutTest, PropertyChangeAppliesOnNextLayout) {
    NodeId a = child(root, {{0.0f, 0.0f}, {0.0f, 0.0f}},
                     {{0.0f, 10.0f}, {0.0f, 10.0f}});
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    tree.node(a).position = {{0.0f, 5.0f}, {0.0f, 6.0f}};
    expectRect(a, {0.0f, 0.0f, 10.0f, 10.0f});
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(a, {5.0f, 6.0f, 10.0f, 10.0f});
}

TEST_F(UiLayoutTest, InvisibleNodesAreStillLaidOut) {
    NodeId a = child(root, {{0.0f, 10.0f}, {0.0f, 10.0f}},
                     {{0.0f, 50.0f}, {0.0f, 50.0f}});
    NodeId b = child(a, {{0.0f, 1.0f}, {0.0f, 2.0f}},
                     {{0.5f, 0.0f}, {0.5f, 0.0f}});
    tree.node(a).visible = false;
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(b, {11.0f, 12.0f, 25.0f, 25.0f});
}

TEST_F(UiLayoutTest, DetachedNodesAreNotLaidOut) {
    NodeId a = ui::createNode(tree, Kind::Frame);
    tree.node(a).size = {{1.0f, 0.0f}, {1.0f, 0.0f}};
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    expectRect(a, {0.0f, 0.0f, 0.0f, 0.0f});
}

namespace {
    struct AlignCase {
        AlignX x;
        AlignY y;
        float tx;
        float ty;
    };

    class UiTextAlignTest : public UiLayoutTest,
                            public ::testing::WithParamInterface<AlignCase> {};
}

// 노드 (100, 50, 200, 40), 글자 "abcd" 크기 10 -> 20 x 10
TEST_P(UiTextAlignTest, PlacesMeasuredTextInsideNode) {
    const AlignCase& c = GetParam();
    NodeId label = child(root, {{0.0f, 100.0f}, {0.0f, 50.0f}},
                         {{0.0f, 200.0f}, {0.0f, 40.0f}}, Kind::Text);
    ui::Node& n = tree.node(label);
    n.text = "abcd";
    n.textSize = 10.0f;
    n.textAlignX = c.x;
    n.textAlignY = c.y;
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);

    const Rect& t = tree.node(label).textAbs;
    EXPECT_FLOAT_EQ(t.x, c.tx);
    EXPECT_FLOAT_EQ(t.y, c.ty);
    EXPECT_FLOAT_EQ(t.w, 20.0f);
    EXPECT_FLOAT_EQ(t.h, 10.0f);
}

INSTANTIATE_TEST_SUITE_P(
    NineWays, UiTextAlignTest,
    ::testing::Values(AlignCase{AlignX::Left, AlignY::Top, 100.0f, 50.0f},
                      AlignCase{AlignX::Center, AlignY::Top, 190.0f, 50.0f},
                      AlignCase{AlignX::Right, AlignY::Top, 280.0f, 50.0f},
                      AlignCase{AlignX::Left, AlignY::Center, 100.0f, 65.0f},
                      AlignCase{AlignX::Center, AlignY::Center, 190.0f, 65.0f},
                      AlignCase{AlignX::Right, AlignY::Center, 280.0f, 65.0f},
                      AlignCase{AlignX::Left, AlignY::Bottom, 100.0f, 80.0f},
                      AlignCase{AlignX::Center, AlignY::Bottom, 190.0f, 80.0f},
                      AlignCase{AlignX::Right, AlignY::Bottom, 280.0f, 80.0f}));

TEST_F(UiLayoutTest, OverflowingTextIsNotClipped) {
    NodeId label = child(root, {{0.0f, 100.0f}, {0.0f, 0.0f}},
                         {{0.0f, 10.0f}, {0.0f, 10.0f}}, Kind::Text);
    tree.node(label).text = "abcdefgh";
    tree.node(label).textSize = 10.0f;
    resolver::layout(tree, {800.0f, 600.0f}, fakeMeasure);
    const Rect& t = tree.node(label).textAbs;
    EXPECT_FLOAT_EQ(t.x, 85.0f);
    EXPECT_FLOAT_EQ(t.w, 40.0f);
}

TEST_F(UiLayoutTest, MeasureReceivesTextAndSize) {
    NodeId button = child(root, {}, {{0.0f, 100.0f}, {0.0f, 30.0f}},
                          Kind::Button);
    tree.node(button).text = "Click";
    tree.node(button).textSize = 18.0f;
    std::vector<std::pair<std::string, float>> calls;
    resolver::layout(tree, {800.0f, 600.0f}, [&](std::string_view text, float size) {
        calls.emplace_back(std::string(text), size);
        return ui::Vec2{50.0f, 20.0f};
    });
    ASSERT_EQ(calls.size(), 1u);
    EXPECT_EQ(calls[0].first, "Click");
    EXPECT_FLOAT_EQ(calls[0].second, 18.0f);
    EXPECT_FLOAT_EQ(tree.node(button).textAbs.x, 25.0f);
    EXPECT_FLOAT_EQ(tree.node(button).textAbs.y, 5.0f);
}
