#include <gtest/gtest.h>
import std;
import ui;
import resolver.ui;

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
        ui::Pointer pointer;
        NodeId root = ui::createNode(tree, Kind::Root);

        // x offset을 표식으로 써서 DrawCmd가 어느 노드인지 구분
        NodeId child(NodeId parent, float mark, Kind kind = Kind::Frame) {
            NodeId id = ui::createNode(tree, kind);
            tree.node(id).position = {{0.0f, mark}, {0.0f, 0.0f}};
            tree.node(id).size = {{0.0f, 10.0f}, {0.0f, 10.0f}};
            tree.setParent(id, parent);
            return id;
        }

        std::vector<float> rectMarks() {
            resolver::layout(tree, {1000.0f, 1000.0f}, fakeMeasure);
            std::vector<float> marks;
            for (const ui::DrawCmd& cmd : resolver::build(tree, pointer))
                if (cmd.kind == DrawKind::Rect)
                    marks.push_back(cmd.rect.x);
            return marks;
        }
    };
}

TEST_F(UiDrawTest, RootDrawsNothing) {
    resolver::layout(tree, {100.0f, 100.0f}, fakeMeasure);
    EXPECT_TRUE(resolver::build(tree, pointer).empty());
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
    NodeId second = ui::createNode(tree, Kind::Root);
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
    resolver::layout(tree, {100.0f, 100.0f}, fakeMeasure);
    ui::DrawList list = resolver::build(tree, pointer);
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
    resolver::layout(tree, {100.0f, 100.0f}, fakeMeasure);
    ui::DrawList list = resolver::build(tree, pointer);
    ASSERT_EQ(list.size(), 1u);
    EXPECT_FLOAT_EQ(list[0].radius, 0.0f);
}

TEST_F(UiDrawTest, EmptyAreaRectIsSkipped) {
    NodeId a = child(root, 0.0f);
    tree.node(a).size = {{0.0f, 0.0f}, {0.0f, 10.0f}};
    NodeId b = child(root, 0.0f);
    tree.node(b).size = {{0.0f, 10.0f}, {0.0f, -3.0f}};
    resolver::layout(tree, {100.0f, 100.0f}, fakeMeasure);
    EXPECT_TRUE(resolver::build(tree, pointer).empty());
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
    resolver::layout(tree, {200.0f, 200.0f}, fakeMeasure);
    ui::DrawList list = resolver::build(tree, pointer);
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
    resolver::layout(tree, {200.0f, 200.0f}, fakeMeasure);
    ui::DrawList list = resolver::build(tree, pointer);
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
    resolver::layout(tree, {200.0f, 200.0f}, fakeMeasure);
    for (const ui::DrawCmd& cmd : resolver::build(tree, pointer))
        EXPECT_EQ(cmd.kind, DrawKind::Rect);
    EXPECT_EQ(resolver::build(tree, pointer).size(), 3u);
}

namespace {
    class UiButtonEffectTest : public UiDrawTest {
       protected:
        NodeId button(Kind kind = Kind::Button) {
            NodeId b = child(root, 0.0f, kind);
            ui::Node& n = tree.node(b);
            n.size = {{0.0f, 40.0f}, {0.0f, 20.0f}};
            n.text = kind == Kind::Button ? "ok" : "";
            n.image = kind == Kind::ImageButton ? "a.png" : "";
            return b;
        }

        const ui::DrawCmd& first(const ui::DrawList& list, DrawKind kind) {
            auto it = std::ranges::find(list, kind, &ui::DrawCmd::kind);
            if (it == list.end()) {
                ADD_FAILURE() << "no command of the requested kind";
                static const ui::DrawCmd none{};
                return none;
            }
            return *it;
        }

        ui::DrawList draw() {
            resolver::layout(tree, {200.0f, 200.0f}, fakeMeasure);
            return resolver::build(tree, pointer);
        }
    };

    void expectRgb(const ui::DrawCmd& cmd, ui::Color c) {
        EXPECT_NEAR(cmd.rgba[0], c.r, 1e-5f);
        EXPECT_NEAR(cmd.rgba[1], c.g, 1e-5f);
        EXPECT_NEAR(cmd.rgba[2], c.b, 1e-5f);
    }
}

TEST_F(UiButtonEffectTest, LightBackgroundDarkensOnHoverMoreOnPress) {
    NodeId b = button();
    tree.node(b).backgroundColor = {1.0f, 0.8f, 0.6f};
    tree.node(b).textColor = {0.2f, 0.2f, 0.2f};

    pointer = {b, NodeId{}};
    ui::DrawList hover = draw();
    expectRgb(first(hover, DrawKind::Rect), {0.85f, 0.68f, 0.51f});
    expectRgb(first(hover, DrawKind::Text), {0.2f, 0.2f, 0.2f});
    EXPECT_FLOAT_EQ(first(hover, DrawKind::Rect).rgba[3], 1.0f);

    pointer = {b, b};
    expectRgb(first(draw(), DrawKind::Rect), {0.7f, 0.56f, 0.42f});
}

TEST_F(UiButtonEffectTest, DarkBackgroundLightensOnHoverAndPress) {
    NodeId b = button();
    tree.node(b).backgroundColor = {0.0f, 0.2f, 0.4f};

    pointer = {b, NodeId{}};
    expectRgb(first(draw(), DrawKind::Rect), {0.15f, 0.32f, 0.49f});
    pointer = {b, b};
    expectRgb(first(draw(), DrawKind::Rect), {0.3f, 0.44f, 0.58f});
}

TEST_F(UiButtonEffectTest, PressedElsewhereOrNotHoveredShowsNoPress) {
    NodeId a = button();
    NodeId b = button();
    tree.node(a).backgroundColor = {1.0f, 1.0f, 1.0f};
    tree.node(b).backgroundColor = {1.0f, 1.0f, 1.0f};

    pointer = {NodeId{}, a};
    for (const ui::DrawCmd& cmd : draw())
        if (cmd.kind == DrawKind::Rect)
            expectRgb(cmd, {1.0f, 1.0f, 1.0f});

    pointer = {b, a};
    ui::DrawList list = draw();
    expectRgb(list[0], {1.0f, 1.0f, 1.0f});
    expectRgb(list[2], {0.85f, 0.85f, 0.85f});
}

TEST_F(UiButtonEffectTest, TransparentTextButtonShadesText) {
    NodeId b = button();
    tree.node(b).backgroundTransparency = 1.0f;
    tree.node(b).textColor = {0.0f, 0.0f, 0.0f};

    pointer = {b, b};
    ui::DrawList list = draw();
    ASSERT_EQ(list.size(), 1u);
    expectRgb(list[0], {0.3f, 0.3f, 0.3f});
}

TEST_F(UiButtonEffectTest, ImageButtonShadesImageAndVisibleBackground) {
    NodeId b = button(Kind::ImageButton);
    tree.node(b).backgroundColor = {0.0f, 0.0f, 0.0f};

    pointer = {b, NodeId{}};
    ui::DrawList list = draw();
    expectRgb(first(list, DrawKind::Rect), {0.15f, 0.15f, 0.15f});
    expectRgb(first(list, DrawKind::Image), {0.85f, 0.85f, 0.85f});

    tree.node(b).backgroundTransparency = 1.0f;
    list = draw();
    ASSERT_EQ(list.size(), 1u);
    expectRgb(list[0], {0.85f, 0.85f, 0.85f});
}

TEST_F(UiButtonEffectTest, AutoButtonColorOffKeepsColors) {
    NodeId b = button(Kind::ImageButton);
    NodeId t = button();
    tree.node(b).autoButtonColor = false;
    tree.node(t).autoButtonColor = false;
    tree.node(t).backgroundTransparency = 1.0f;
    tree.node(t).textColor = {0.5f, 0.5f, 0.5f};

    pointer = {b, b};
    for (const ui::DrawCmd& cmd : draw())
        if (cmd.kind != DrawKind::Text)
            expectRgb(cmd, {1.0f, 1.0f, 1.0f});
    pointer = {t, t};
    expectRgb(first(draw(), DrawKind::Text), {0.5f, 0.5f, 0.5f});
}

TEST_F(UiButtonEffectTest, NonButtonsIgnorePointer) {
    NodeId frame = child(root, 0.0f);
    NodeId label = child(root, 0.0f, Kind::Text);
    tree.node(label).text = "x";
    tree.node(label).backgroundTransparency = 1.0f;
    pointer = {frame, frame};
    expectRgb(first(draw(), DrawKind::Rect), {1.0f, 1.0f, 1.0f});
    pointer = {label, label};
    expectRgb(first(draw(), DrawKind::Text), {0.0f, 0.0f, 0.0f});
}

TEST_F(UiButtonEffectTest, DisabledButtonsDimAndSkipEffects) {
    NodeId t = button();
    NodeId i = button(Kind::ImageButton);
    for (NodeId id : {t, i}) {
        ui::Node& n = tree.node(id);
        n.interactable = false;
        n.backgroundTransparency = 0.2f;
        n.stroke = ui::Stroke{};
    }
    tree.node(t).textTransparency = 0.5f;

    pointer = {t, t};
    ui::DrawList list = draw();
    ASSERT_EQ(list.size(), 4u);
    expectRgb(list[0], {1.0f, 1.0f, 1.0f});
    EXPECT_FLOAT_EQ(list[0].rgba[3], 0.4f);
    EXPECT_FLOAT_EQ(list[0].strokeRgba[3], 0.5f);
    EXPECT_EQ(list[1].kind, DrawKind::Text);
    EXPECT_FLOAT_EQ(list[1].rgba[3], 0.25f);
    EXPECT_EQ(list[3].kind, DrawKind::Image);
    EXPECT_FLOAT_EQ(list[3].rgba[3], 0.5f);
}

TEST_F(UiButtonEffectTest, DisabledFrameAndLabelLookTheSame) {
    NodeId frame = child(root, 0.0f);
    NodeId label = child(root, 0.0f, Kind::Text);
    tree.node(label).text = "x";
    tree.node(frame).interactable = false;
    tree.node(label).interactable = false;
    ui::DrawList list = draw();
    ASSERT_EQ(list.size(), 3u);
    for (const ui::DrawCmd& cmd : list)
        EXPECT_FLOAT_EQ(cmd.rgba[3], 1.0f);
}
