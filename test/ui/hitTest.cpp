#include <gtest/gtest.h>
import std;
import ui;

using ui::Kind;
using ui::NodeId;
using ui::Tree;

namespace {
    class UiHitTest : public ::testing::Test {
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

        NodeId hit(float x, float y) {
            tree.layout({500.0f, 500.0f}, {});
            return tree.hitTest({x, y});
        }
    };
}

TEST_F(UiHitTest, EmptySpaceHitsNothing) {
    box(root, 10.0f, 10.0f, 20.0f, 20.0f);
    EXPECT_TRUE(hit(100.0f, 100.0f).isNull());
}

TEST_F(UiHitTest, LaterSiblingWinsOverlap) {
    NodeId a = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId b = box(root, 25.0f, 25.0f, 50.0f, 50.0f);
    EXPECT_EQ(hit(30.0f, 30.0f), b);
    EXPECT_EQ(hit(10.0f, 10.0f), a);
}

TEST_F(UiHitTest, HigherZIndexWinsOverlap) {
    NodeId a = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    box(root, 25.0f, 25.0f, 50.0f, 50.0f);
    tree.node(a).zIndex = 3;
    EXPECT_EQ(hit(30.0f, 30.0f), a);
}

TEST_F(UiHitTest, ChildWinsOverParent) {
    NodeId parent = box(root, 0.0f, 0.0f, 100.0f, 100.0f);
    NodeId inner = box(parent, 10.0f, 10.0f, 20.0f, 20.0f);
    EXPECT_EQ(hit(15.0f, 15.0f), inner);
    EXPECT_EQ(hit(50.0f, 50.0f), parent);
}

TEST_F(UiHitTest, NonInteractivePassesThrough) {
    NodeId below = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    box(root, 0.0f, 0.0f, 50.0f, 50.0f, Kind::Frame);
    box(root, 0.0f, 0.0f, 50.0f, 50.0f, Kind::Text);
    EXPECT_EQ(hit(10.0f, 10.0f), below);
}

TEST_F(UiHitTest, InteractiveFlagIsRespectedOnAnyKind) {
    NodeId frame = box(root, 0.0f, 0.0f, 50.0f, 50.0f, Kind::Frame);
    NodeId button = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    tree.node(frame).interactive = true;
    tree.node(button).interactive = false;
    EXPECT_EQ(hit(10.0f, 10.0f), frame);
}

TEST_F(UiHitTest, HiddenNodeAndItsSubtreePassThrough) {
    NodeId below = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId hidden = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    box(hidden, 0.0f, 0.0f, 50.0f, 50.0f);
    tree.node(hidden).visible = false;
    EXPECT_EQ(hit(10.0f, 10.0f), below);
}

TEST_F(UiHitTest, TransparentButtonStillHits) {
    NodeId b = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    tree.node(b).backgroundTransparency = 1.0f;
    EXPECT_EQ(hit(10.0f, 10.0f), b);
}

TEST_F(UiHitTest, EdgesAreHalfOpen) {
    NodeId b = box(root, 10.0f, 20.0f, 30.0f, 40.0f);
    EXPECT_EQ(hit(10.0f, 20.0f), b);
    EXPECT_EQ(hit(39.99f, 59.99f), b);
    EXPECT_TRUE(hit(40.0f, 30.0f).isNull());
    EXPECT_TRUE(hit(20.0f, 60.0f).isNull());
    EXPECT_TRUE(hit(9.99f, 30.0f).isNull());
}

TEST_F(UiHitTest, AdjacentBoxesShareNoPoint) {
    NodeId left = box(root, 0.0f, 0.0f, 10.0f, 10.0f);
    NodeId right = box(root, 10.0f, 0.0f, 10.0f, 10.0f);
    tree.node(right).zIndex = 0;
    EXPECT_EQ(hit(10.0f, 5.0f), right);
    EXPECT_EQ(hit(9.5f, 5.0f), left);
}

TEST_F(UiHitTest, ZeroSizeNeverHits) {
    box(root, 10.0f, 10.0f, 0.0f, 0.0f);
    EXPECT_TRUE(hit(10.0f, 10.0f).isNull());
}

TEST_F(UiHitTest, UsesLastLayoutResult) {
    NodeId b = box(root, 0.0f, 0.0f, 10.0f, 10.0f);
    tree.layout({500.0f, 500.0f}, {});
    tree.node(b).position = {{0.0f, 100.0f}, {0.0f, 100.0f}};
    EXPECT_EQ(tree.hitTest({5.0f, 5.0f}), b);
    EXPECT_EQ(hit(105.0f, 105.0f), b);
    EXPECT_TRUE(tree.hitTest({5.0f, 5.0f}).isNull());
}

TEST_F(UiHitTest, DestroyedNodeIsNotHit) {
    NodeId below = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId top = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    tree.destroy(top);
    EXPECT_EQ(hit(10.0f, 10.0f), below);
}

TEST_F(UiHitTest, NonInteractableButtonPassesThrough) {
    NodeId below = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId top = box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    box(top, 0.0f, 0.0f, 10.0f, 10.0f, Kind::Frame);
    NodeId inner = box(top, 20.0f, 20.0f, 10.0f, 10.0f);
    tree.node(top).interactable = false;
    EXPECT_EQ(hit(5.0f, 5.0f), below);
    EXPECT_EQ(hit(40.0f, 40.0f), below);
    EXPECT_EQ(hit(25.0f, 25.0f), inner);
}

TEST_F(UiHitTest, ActiveStillBlocksWhenNotInteractable) {
    box(root, 0.0f, 0.0f, 50.0f, 50.0f);
    NodeId cover = box(root, 0.0f, 0.0f, 50.0f, 50.0f, Kind::Frame);
    NodeId top = box(root, 0.0f, 0.0f, 20.0f, 20.0f);
    tree.node(cover).active = true;
    tree.node(cover).interactable = false;
    tree.node(top).active = true;
    tree.node(top).interactable = false;
    EXPECT_EQ(hit(30.0f, 30.0f), cover);
    EXPECT_EQ(hit(5.0f, 5.0f), top);
}
