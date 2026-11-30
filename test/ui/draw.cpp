#include <gtest/gtest.h>
import std;
import ui;

using ui::DrawKind;
using ui::Kind;
using ui::NodeId;
using ui::Tree;

namespace {
    ui::Vec2 fakeMeasure(std::string_view text, float size) {
        return {static_cast<float>(text.size()) * size * 0.5f, size};
    }

    class UiDrawTest : public ::testing::Test {
       protected:
        Tree tree;
        NodeId root = tree.create(Kind::Root);

        // x offset을 표식으로 써서 DrawCmd가 어느 노드인지 구분
        NodeId child(NodeId parent, float mark, Kind kind = Kind::Frame) {
            NodeId id = tree.create(kind);
            tree.node(id).position = {{0.0f, mark}, {0.0f, 0.0f}};
            tree.node(id).size = {{0.0f, 10.0f}, {0.0f, 10.0f}};
            tree.setParent(id, parent);
            return id;
        }

        std::vector<float> rectMarks() {
            tree.layout({1000.0f, 1000.0f}, fakeMeasure);
            std::vector<float> marks;
            for (const ui::DrawCmd& cmd : tree.build())
                if (cmd.kind == DrawKind::Rect)
                    marks.push_back(cmd.rect.x);
            return marks;
        }
    };
}

TEST_F(UiDrawTest, RootDrawsNothing) {
    tree.layout({100.0f, 100.0f}, fakeMeasure);
    EXPECT_TRUE(tree.build().empty());
}

TEST_F(UiDrawTest, ParentBeforeChildrenDepthFirst) {
    NodeId a = child(root, 1.0f);
    child(a, 1.0f);
    child(root, 100.0f);
    EXPECT_EQ(rectMarks(), (std::vector<float>{1.0f, 2.0f, 100.0f}));
}

TEST_F(UiDrawTest, SiblingsSortByZIndexAscending) {
    NodeId a = child(root, 1.0f);
    NodeId b = child(root, 2.0f);
    NodeId c = child(root, 3.0f);
    tree.node(a).zIndex = 5;
    tree.node(b).zIndex = -1;
    tree.node(c).zIndex = 2;
    EXPECT_EQ(rectMarks(), (std::vector<float>{2.0f, 3.0f, 1.0f}));
}

TEST_F(UiDrawTest, EqualZIndexKeepsInsertionOrder) {
    NodeId a = child(root, 1.0f);
    child(root, 2.0f);
    child(root, 3.0f);
    EXPECT_EQ(rectMarks(), (std::vector<float>{1.0f, 2.0f, 3.0f}));
    tree.setParent(a, NodeId{});
    tree.setParent(a, root);
    EXPECT_EQ(rectMarks(), (std::vector<float>{2.0f, 3.0f, 1.0f}));
}

TEST_F(UiDrawTest, ZIndexOnlyOrdersAmongSiblings) {
    NodeId low = child(root, 1.0f);
    NodeId high = child(root, 100.0f);
    NodeId lowChild = child(low, 1.0f);
    tree.node(lowChild).zIndex = 1000;
    tree.node(high).zIndex = 2;
    EXPECT_EQ(rectMarks(), (std::vector<float>{1.0f, 2.0f, 100.0f}));
}

TEST_F(UiDrawTest, InvisibleHidesSubtree) {
    NodeId a = child(root, 1.0f);
    child(a, 1.0f);
    child(root, 100.0f);
    tree.node(a).visible = false;
    EXPECT_EQ(rectMarks(), (std::vector<float>{100.0f}));
}

TEST_F(UiDrawTest, InvisibleRootHidesEverything) {
    child(root, 1.0f);
    tree.node(root).visible = false;
    EXPECT_TRUE(rectMarks().empty());
}

TEST_F(UiDrawTest, DetachedNodesAreNotDrawn) {
    NodeId a = child(root, 1.0f);
    child(a, 1.0f);
    tree.setParent(a, NodeId{});
    EXPECT_TRUE(rectMarks().empty());
}

TEST_F(UiDrawTest, RootsDrawInCreationOrder) {
    NodeId second = tree.create(Kind::Root);
    child(second, 50.0f);
    child(root, 5.0f);
    EXPECT_EQ(rectMarks(), (std::vector<float>{5.0f, 50.0f}));
}

TEST_F(UiDrawTest, RectCommandCarriesColorAlphaAndRadius) {
    NodeId a = child(root, 0.0f);
    ui::Node& n = tree.node(a);
    n.size = {{0.0f, 40.0f}, {0.0f, 20.0f}};
    n.backgroundColor = {0.1f, 0.2f, 0.3f};
    n.backgroundTransparency = 0.25f;
    n.cornerRadius = {0.5f, 2.0f};
    tree.layout({100.0f, 100.0f}, fakeMeasure);
    ui::DrawList list = tree.build();
    ASSERT_EQ(list.size(), 1u);
    const ui::DrawCmd& cmd = list[0];
    EXPECT_EQ(cmd.kind, DrawKind::Rect);
    EXPECT_FLOAT_EQ(cmd.rect.w, 40.0f);
    EXPECT_FLOAT_EQ(cmd.rect.h, 20.0f);
    EXPECT_FLOAT_EQ(cmd.rgba[0], 0.1f);
    EXPECT_FLOAT_EQ(cmd.rgba[1], 0.2f);
    EXPECT_FLOAT_EQ(cmd.rgba[2], 0.3f);
    EXPECT_FLOAT_EQ(cmd.rgba[3], 0.75f);
    EXPECT_FLOAT_EQ(cmd.radius, 12.0f);
}

TEST_F(UiDrawTest, NegativeRadiusBecomesZero) {
    NodeId a = child(root, 0.0f);
    tree.node(a).cornerRadius = {0.0f, -4.0f};
    tree.layout({100.0f, 100.0f}, fakeMeasure);
    ui::DrawList list = tree.build();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_FLOAT_EQ(list[0].radius, 0.0f);
}

TEST_F(UiDrawTest, EmptyAreaRectIsSkipped) {
    NodeId a = child(root, 0.0f);
    tree.node(a).size = {{0.0f, 0.0f}, {0.0f, 10.0f}};
    NodeId b = child(root, 0.0f);
    tree.node(b).size = {{0.0f, 10.0f}, {0.0f, -3.0f}};
    tree.layout({100.0f, 100.0f}, fakeMeasure);
    EXPECT_TRUE(tree.build().empty());
}

TEST_F(UiDrawTest, TransparentBackgroundSkipsRectButKeepsText) {
    NodeId label = child(root, 0.0f, Kind::Text);
    ui::Node& n = tree.node(label);
    n.size = {{0.0f, 100.0f}, {0.0f, 20.0f}};
    n.backgroundTransparency = 1.0f;
    n.text = "hi";
    n.textSize = 10.0f;
    n.textColor = {1.0f, 0.5f, 0.0f};
    n.textTransparency = 0.5f;
    tree.layout({200.0f, 200.0f}, fakeMeasure);
    ui::DrawList list = tree.build();
    ASSERT_EQ(list.size(), 1u);
    const ui::DrawCmd& cmd = list[0];
    EXPECT_EQ(cmd.kind, DrawKind::Text);
    EXPECT_EQ(cmd.text, "hi");
    EXPECT_FLOAT_EQ(cmd.textSize, 10.0f);
    EXPECT_FLOAT_EQ(cmd.rect.x, 45.0f);
    EXPECT_FLOAT_EQ(cmd.rect.y, 5.0f);
    EXPECT_FLOAT_EQ(cmd.rect.w, 10.0f);
    EXPECT_FLOAT_EQ(cmd.rect.h, 10.0f);
    EXPECT_FLOAT_EQ(cmd.rgba[0], 1.0f);
    EXPECT_FLOAT_EQ(cmd.rgba[1], 0.5f);
    EXPECT_FLOAT_EQ(cmd.rgba[3], 0.5f);
}

TEST_F(UiDrawTest, TextComesAfterItsOwnBackgroundAndBeforeChildren) {
    NodeId button = child(root, 0.0f, Kind::Button);
    tree.node(button).text = "ok";
    child(button, 3.0f);
    tree.layout({200.0f, 200.0f}, fakeMeasure);
    ui::DrawList list = tree.build();
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list[0].kind, DrawKind::Rect);
    EXPECT_EQ(list[1].kind, DrawKind::Text);
    EXPECT_EQ(list[2].kind, DrawKind::Rect);
    EXPECT_FLOAT_EQ(list[2].rect.x, 3.0f);
}

TEST_F(UiDrawTest, FrameNeverDrawsTextAndEmptyTextIsSkipped) {
    NodeId frame = child(root, 0.0f);
    tree.node(frame).text = "ignored";
    NodeId label = child(root, 20.0f, Kind::Text);
    tree.node(label).text = "";
    NodeId hidden = child(root, 40.0f, Kind::Text);
    tree.node(hidden).text = "x";
    tree.node(hidden).textTransparency = 1.0f;
    tree.layout({200.0f, 200.0f}, fakeMeasure);
    for (const ui::DrawCmd& cmd : tree.build())
        EXPECT_EQ(cmd.kind, DrawKind::Rect);
    EXPECT_EQ(tree.build().size(), 3u);
}
