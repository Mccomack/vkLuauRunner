#include <gtest/gtest.h>
import std;
import ui;
import resolver.ui;

using ui::Kind;
using ui::NodeId;
using ui::Tree;

namespace {
    class UiTreeTest : public ::testing::Test {
       protected:
        Tree tree;
        NodeId root = ui::createNode(tree, Kind::Root);

        NodeId child(NodeId parent, Kind kind = Kind::Frame) {
            NodeId id = ui::createNode(tree, kind);
            tree.setParent(id, parent);
            return id;
        }
    };
}

TEST_F(UiTreeTest, CreateGivesValidDistinctIds) {
    NodeId a = ui::createNode(tree, Kind::Frame);
    NodeId b = ui::createNode(tree, Kind::Button);
    EXPECT_TRUE(tree.valid(a));
    EXPECT_TRUE(tree.valid(b));
    EXPECT_NE(a, b);
    EXPECT_EQ(tree.node(b).kind, Kind::Button);
    EXPECT_TRUE(tree.node(b).interactive);
    EXPECT_FALSE(tree.node(a).interactive);
    EXPECT_EQ(tree.size(), 3u);
}

TEST_F(UiTreeTest, NullIdIsNeverValid) {
    EXPECT_TRUE(NodeId{}.isNull());
    EXPECT_FALSE(tree.valid(NodeId{}));
    EXPECT_THROW(tree.node(NodeId{}), std::invalid_argument);
}

TEST_F(UiTreeTest, SetParentAppendsAndMovingGoesToTheEnd) {
    NodeId other = ui::createNode(tree, Kind::Root);
    NodeId a = child(root);
    NodeId b = child(root);
    NodeId c = child(other);
    tree.setParent(a, other);

    ASSERT_EQ(tree.children(root).size(), 1u);
    EXPECT_EQ(tree.children(root)[0], b);
    ASSERT_EQ(tree.children(other).size(), 2u);
    EXPECT_EQ(tree.children(other)[0], c);
    EXPECT_EQ(tree.children(other)[1], a);
    EXPECT_EQ(tree.parent(a), other);
}

TEST_F(UiTreeTest, SetParentToSameParentKeepsOrder) {
    NodeId a = child(root);
    NodeId b = child(root);
    tree.setParent(a, root);
    ASSERT_EQ(tree.children(root).size(), 2u);
    EXPECT_EQ(tree.children(root)[0], a);
    EXPECT_EQ(tree.children(root)[1], b);
}

TEST_F(UiTreeTest, SetParentNullDetaches) {
    NodeId a = child(root);
    tree.setParent(a, NodeId{});
    EXPECT_TRUE(tree.children(root).empty());
    EXPECT_TRUE(tree.parent(a).isNull());
    EXPECT_TRUE(tree.valid(a));
}

TEST_F(UiTreeTest, CycleIsRejectedAndTreeIsUnchanged) {
    NodeId a = child(root);
    NodeId b = child(a);
    NodeId c = child(b);

    EXPECT_THROW(tree.setParent(a, a), std::invalid_argument);
    EXPECT_THROW(tree.setParent(a, c), std::invalid_argument);
    EXPECT_THROW(tree.setParent(a, b), std::invalid_argument);
    EXPECT_EQ(tree.parent(a), root);
    ASSERT_EQ(tree.children(a).size(), 1u);
    EXPECT_EQ(tree.children(a)[0], b);
}

TEST_F(UiTreeTest, RootCannotHaveAParent) {
    NodeId other = ui::createNode(tree, Kind::Root);
    NodeId frame = child(root);
    EXPECT_THROW(tree.setParent(other, root), std::invalid_argument);
    EXPECT_THROW(tree.setParent(other, frame), std::invalid_argument);
    EXPECT_NO_THROW(tree.setParent(other, NodeId{}));
}

TEST_F(UiTreeTest, DestroyRemovesDescendantsAndDetaches) {
    NodeId keep = child(root);
    NodeId a = child(root);
    NodeId b = child(a);
    NodeId c = child(b, Kind::Text);
    std::size_t before = tree.size();

    tree.destroy(a);

    EXPECT_FALSE(tree.valid(a));
    EXPECT_FALSE(tree.valid(b));
    EXPECT_FALSE(tree.valid(c));
    EXPECT_TRUE(tree.valid(keep));
    ASSERT_EQ(tree.children(root).size(), 1u);
    EXPECT_EQ(tree.children(root)[0], keep);
    EXPECT_EQ(tree.size(), before - 3);
}

TEST_F(UiTreeTest, DestroyedIdThrowsEverywhereExceptValid) {
    NodeId a = child(root);
    tree.destroy(a);
    EXPECT_FALSE(tree.valid(a));
    EXPECT_THROW(tree.node(a), std::invalid_argument);
    EXPECT_THROW(tree.children(a), std::invalid_argument);
    EXPECT_THROW(tree.destroy(a), std::invalid_argument);
    EXPECT_THROW(tree.setParent(a, root), std::invalid_argument);
    NodeId b = ui::createNode(tree, Kind::Frame);
    EXPECT_THROW(tree.setParent(b, a), std::invalid_argument);
}

TEST_F(UiTreeTest, ReusedSlotDoesNotRespondToOldHandle) {
    NodeId a = child(root);
    tree.node(a).zIndex = 7;
    tree.destroy(a);
    NodeId fresh = ui::createNode(tree, Kind::Frame);

    EXPECT_EQ(fresh.index, a.index);
    EXPECT_NE(fresh.generation, a.generation);
    EXPECT_FALSE(tree.valid(a));
    EXPECT_TRUE(tree.valid(fresh));
    EXPECT_EQ(tree.node(fresh).zIndex, 1);
    EXPECT_TRUE(tree.parent(fresh).isNull());
    EXPECT_THROW(tree.node(a), std::invalid_argument);
}

TEST_F(UiTreeTest, DestroyRootRemovesItFromRoots) {
    NodeId other = ui::createNode(tree, Kind::Root);
    NodeId a = child(root);
    tree.destroy(root);
    EXPECT_FALSE(tree.valid(a));
    ASSERT_EQ(tree.roots().size(), 1u);
    EXPECT_EQ(tree.roots()[0], other);
}

TEST_F(UiTreeTest, DeepChainDoesNotOverflowTheStack) {
    constexpr int kDepth = 5000;
    NodeId cur = root;
    std::vector<NodeId> chain;
    for (int i = 0; i < kDepth; ++i) {
        cur = child(cur);
        tree.node(cur).size = {{1.0f, -1.0f}, {1.0f, -1.0f}};
        tree.node(cur).position = {{0.0f, 1.0f}, {0.0f, 0.0f}};
        chain.push_back(cur);
    }
    resolver::layout(tree, {10000.0f, 10000.0f}, {});
    EXPECT_FLOAT_EQ(tree.node(cur).abs.x, static_cast<float>(kDepth));
    EXPECT_FLOAT_EQ(tree.node(cur).abs.w, 10000.0f - kDepth);
    EXPECT_EQ(resolver::build(tree).size(), static_cast<std::size_t>(kDepth));
    EXPECT_EQ(resolver::hitTest(tree, {9999.0f, 1.0f}), NodeId{});

    tree.node(cur).interactive = true;
    EXPECT_EQ(resolver::hitTest(tree, {9999.0f, 1.0f}), cur);
    EXPECT_THROW(tree.setParent(chain.front(), cur), std::invalid_argument);

    tree.destroy(chain.front());
    EXPECT_FALSE(tree.valid(cur));
    EXPECT_EQ(tree.size(), 1u);
}

TEST_F(UiTreeTest, WideTreeOfTenThousandNodes) {
    constexpr int kWidth = 10000;
    for (int i = 0; i < kWidth; ++i) {
        NodeId id = child(root);
        tree.node(id).zIndex = kWidth - i;
        tree.node(id).size = {{0.0f, 1.0f}, {0.0f, 1.0f}};
        tree.node(id).position = {{0.0f, static_cast<float>(i)}, {0.0f, 0.0f}};
    }
    resolver::layout(tree, {20000.0f, 10.0f}, {});
    ui::DrawList list = resolver::build(tree);
    ASSERT_EQ(list.size(), static_cast<std::size_t>(kWidth));
    EXPECT_FLOAT_EQ(list.front().rect.x, static_cast<float>(kWidth - 1));
    EXPECT_FLOAT_EQ(list.back().rect.x, 0.0f);

    tree.destroy(root);
    EXPECT_EQ(tree.size(), 0u);
}
