#include <gtest/gtest.h>
import std;
import ui;

using ui::DrawKind;
using ui::Kind;
using ui::NodeId;
using ui::Rect;
using ui::Tree;

namespace {
    class UiModalTest : public ::testing::Test {
       protected:
        Tree tree;
        NodeId root = tree.create(Kind::Root);

        NodeId box(NodeId parent, float x, float y, float w, float h,
                   Kind kind = Kind::Button) {
            NodeId id = tree.create(kind);
            tree.node(id).position = {{0.0f, x}, {0.0f, y}};
            tree.node(id).size = {{0.0f, w}, {0.0f, h}};
            tree.setParent(id, parent);
            return id;
        }

        NodeId hit(float x, float y, float inset = 0.0f) {
            tree.layout({500.0f, 500.0f}, {}, inset);
            return tree.hitTest({x, y});
        }

        std::vector<float> rectMarks() {
            tree.layout({1000.0f, 1000.0f}, {});
            std::vector<float> marks;
            for (const ui::DrawCmd& cmd : tree.build())
                if (cmd.kind == DrawKind::Rect)
                    marks.push_back(cmd.rect.x);
            return marks;
        }
    };
}

TEST_F(UiModalTest, ActiveIsOffByDefault) {
    EXPECT_FALSE(tree.node(box(root, 0, 0, 1, 1, Kind::Frame)).active);
    EXPECT_EQ(tree.node(root).displayOrder, 0);
    EXPECT_TRUE(tree.node(root).ignoreGuiInset);
}

TEST_F(UiModalTest, ActiveFrameSwallowsButtonBehind) {
    box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId cover = box(root, 0.0f, 0.0f, 500.0f, 500.0f, Kind::Frame);
    tree.node(cover).backgroundTransparency = 1.0f;
    tree.node(cover).active = true;
    EXPECT_EQ(hit(10.0f, 10.0f), cover);
    EXPECT_EQ(hit(400.0f, 400.0f), cover);
}

TEST_F(UiModalTest, ButtonInsideActiveFrameStillHits) {
    NodeId cover = box(root, 0.0f, 0.0f, 500.0f, 500.0f, Kind::Frame);
    tree.node(cover).active = true;
    NodeId ok = box(cover, 100.0f, 100.0f, 50.0f, 20.0f);
    EXPECT_EQ(hit(110.0f, 110.0f), ok);
    EXPECT_EQ(hit(10.0f, 10.0f), cover);
}

TEST_F(UiModalTest, HiddenActiveFramePassesThrough) {
    NodeId below = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId cover = box(root, 0.0f, 0.0f, 500.0f, 500.0f, Kind::Frame);
    tree.node(cover).active = true;
    tree.node(cover).visible = false;
    EXPECT_EQ(hit(10.0f, 10.0f), below);
}

TEST_F(UiModalTest, ActiveFrameOnlyCoversItsRect) {
    NodeId below = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId cover = box(root, 20.0f, 20.0f, 100.0f, 100.0f, Kind::Frame);
    tree.node(cover).active = true;
    EXPECT_EQ(hit(10.0f, 10.0f), below);
    EXPECT_EQ(hit(30.0f, 30.0f), cover);
}

TEST_F(UiModalTest, HigherDisplayOrderDrawsAndHitsOnTop) {
    NodeId second = tree.create(Kind::Root);
    NodeId front = box(root, 1.0f, 0.0f, 50.0f, 50.0f);
    box(second, 2.0f, 0.0f, 50.0f, 50.0f);
    tree.node(root).displayOrder = 5;
    EXPECT_EQ(rectMarks(), (std::vector<float>{2.0f, 1.0f}));
    EXPECT_EQ(hit(10.0f, 10.0f), front);
}

TEST_F(UiModalTest, EqualDisplayOrderKeepsRootOrder) {
    NodeId second = tree.create(Kind::Root);
    box(root, 1.0f, 0.0f, 50.0f, 50.0f);
    NodeId later = box(second, 2.0f, 0.0f, 50.0f, 50.0f);
    tree.node(root).displayOrder = 3;
    tree.node(second).displayOrder = 3;
    EXPECT_EQ(rectMarks(), (std::vector<float>{1.0f, 2.0f}));
    EXPECT_EQ(hit(10.0f, 10.0f), later);
}

TEST_F(UiModalTest, NegativeDisplayOrderGoesBelow) {
    NodeId second = tree.create(Kind::Root);
    box(root, 1.0f, 0.0f, 50.0f, 50.0f);
    box(second, 2.0f, 0.0f, 50.0f, 50.0f);
    tree.node(second).displayOrder = -1;
    EXPECT_EQ(rectMarks(), (std::vector<float>{2.0f, 1.0f}));
}

TEST_F(UiModalTest, RootIgnoresInsetByDefault) {
    tree.layout({800.0f, 600.0f}, {}, 26.0f);
    EXPECT_EQ(tree.node(root).abs, (Rect{0.0f, 0.0f, 800.0f, 600.0f}));
}

TEST_F(UiModalTest, InsetMovesRootAndChildrenDown) {
    tree.node(root).ignoreGuiInset = false;
    NodeId a = box(root, 0.0f, 0.0f, 0.0f, 0.0f, Kind::Frame);
    tree.node(a).size = {{1.0f, 0.0f}, {1.0f, 0.0f}};
    tree.layout({800.0f, 600.0f}, {}, 26.0f);
    EXPECT_EQ(tree.node(root).abs, (Rect{0.0f, 26.0f, 800.0f, 574.0f}));
    EXPECT_EQ(tree.node(a).abs, (Rect{0.0f, 26.0f, 800.0f, 574.0f}));
}

TEST_F(UiModalTest, InsetAppliesPerRoot) {
    NodeId second = tree.create(Kind::Root);
    tree.node(second).ignoreGuiInset = false;
    NodeId a = box(root, 0.0f, 0.0f, 10.0f, 10.0f);
    NodeId b = box(second, 100.0f, 0.0f, 10.0f, 10.0f);
    EXPECT_EQ(hit(5.0f, 5.0f, 20.0f), a);
    EXPECT_TRUE(hit(105.0f, 5.0f, 20.0f).isNull());
    EXPECT_EQ(hit(105.0f, 25.0f, 20.0f), b);
}

TEST_F(UiModalTest, InsetLargerThanViewportClampsHeight) {
    tree.node(root).ignoreGuiInset = false;
    tree.layout({100.0f, 10.0f}, {}, 26.0f);
    EXPECT_EQ(tree.node(root).abs, (Rect{0.0f, 26.0f, 100.0f, 0.0f}));
}
