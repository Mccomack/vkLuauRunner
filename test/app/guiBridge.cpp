#include <SDL3/SDL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import ui;
import menubar;
import luau;
import guiBridge;
import stubWindow;

using testing::HasSubstr;

namespace {
    ui::Vec2 fakeMeasure(std::string_view text, float size) {
        return {static_cast<float>(text.size()) * size * 0.5f, size};
    }

    struct ButtonTree {
        ui::Tree tree;
        ui::NodeId root = tree.create(ui::Kind::Root);
        ui::NodeId frame = tree.create(ui::Kind::Frame);
        ui::NodeId button = tree.create(ui::Kind::Button);

        ButtonTree() {
            tree.setParent(frame, root);
            tree.setParent(button, frame);
            ui::Node& f = tree.node(frame);
            f.size = {{0, 200}, {0, 100}};
            f.cornerRadius = {0, 8};
            f.backgroundColor = {0.5f, 0.5f, 0.5f};
            ui::Node& b = tree.node(button);
            b.position = {{0, 10}, {0, 10}};
            b.size = {{0, 80}, {0, 20}};
            b.text = "Go";
        }
    };

    struct LuaWindow {
        testing_support::StubWindow stub;
        luau::object::WindowObject window{stub};
        luau::State main{luau::SecurityType::eDefault};
        std::optional<luau::Environment> env;

        LuaWindow() {
            luau::global::registerDefaultFunctions(*main);
            luau::object::registerInstanceLibrary(*main);
            luau::object::pushWindowInstance(*main, window);
            lua_setglobal(*main, "Window");
            luau::sandbox(main);
            env.emplace(main);
            luau::sandbox(*env);
        }

        ~LuaWindow() {
            env.reset();
            luau::TaskScheduler::getInstance().drain();
        }

        void run(const std::string& src) { luau::run::runLuau(**env, src); }

        static std::string pump() {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            while (s.hasPending())
                s.drain();
            return testing::internal::GetCapturedStdout();
        }

        void layout() {
            std::scoped_lock lock(window.gui().mutex);
            window.gui().tree.layout({800, 600}, nullptr);
        }
    };

    SDL_Event motion(float x, float y) {
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.x = x;
        e.motion.y = y;
        return e;
    }

    SDL_Event button(Uint8 which, bool down, float x, float y) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.button = which;
        e.button.down = down;
        e.button.x = x;
        e.button.y = y;
        return e;
    }

    constexpr const char* kButtonScript = R"(
        local gui = Instance.new("ScreenGui")
        gui.Parent = Window
        local b = Instance.new("TextButton", { Parent = gui })
        b.Position = UDim2.fromOffset(100, 100)
        b.Size = UDim2.fromOffset(100, 50)
        for _, name in {"MouseEnter", "MouseLeave", "MouseButton1Down", "MouseButton1Up", "MouseButton1Click"} do
            b[name]:Connect(function() print(name) end)
        end
    )";
}

TEST(GuiBridge, ComposePutsUiUnderFpsAndMenu) {
    ButtonTree t;
    std::vector<menu::DrawCommand> menu{
        {.kind = menu::DrawCommand::Kind::Rect,
         .rect = {0, 0, 800, 26},
         .color = {0.1f, 0.2f, 0.3f, 0.9f},
         .radius = 4},
        {.kind = menu::DrawCommand::Kind::Text,
         .rect = {12, 5, 0, 0},
         .textSize = 14,
         .color = {1, 1, 1, 1},
         .text = "File"},
    };

    ui::DrawList list =
        guiBridge::compose(t.tree, {800, 600}, fakeMeasure, "FPS: 60", 26, menu);

    ASSERT_EQ(list.size(), 6u);
    EXPECT_EQ(list[0].kind, ui::DrawKind::Rect);
    EXPECT_EQ(list[0].rect, (ui::Rect{0, 0, 200, 100}));
    EXPECT_FLOAT_EQ(list[0].radius, 8);
    EXPECT_EQ(list[1].rect, (ui::Rect{10, 10, 80, 20}));
    EXPECT_EQ(list[2].kind, ui::DrawKind::Text);
    EXPECT_EQ(list[2].text, "Go");
    EXPECT_EQ(list[2].rect, (ui::Rect{43, 13, 14, 14}));

    EXPECT_EQ(list[3].text, "FPS: 60");
    EXPECT_EQ(list[3].rect.x, guiBridge::kFpsMargin);
    EXPECT_EQ(list[3].rect.y, guiBridge::kFpsMargin + 26);
    EXPECT_EQ(list[3].textSize, guiBridge::kFpsSize);

    EXPECT_EQ(list[4].kind, ui::DrawKind::Rect);
    EXPECT_FLOAT_EQ(list[4].radius, 4);
    EXPECT_FLOAT_EQ(list[4].rgba[3], 0.9f);
    EXPECT_EQ(list[5].text, "File");
    EXPECT_FLOAT_EQ(list[5].textSize, 14);

    EXPECT_EQ(t.tree.hitTest({20, 20}), t.button);
}

TEST(GuiBridge, ComposeWithEmptyTreeHasOnlyOverlays) {
    ui::Tree tree;
    ui::DrawList list = guiBridge::compose(tree, {100, 100}, nullptr, "x", 0, {});
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].text, "x");
}

TEST(GuiBridge, ToPixelsScalesAndLinearizes) {
    ui::DrawList list{
        {.kind = ui::DrawKind::Rect,
         .rect = {1, 2, 3, 4},
         .rgba = {0.5f, 0.0f, 1.0f, 0.25f},
         .radius = 5},
        {.kind = ui::DrawKind::Text, .rect = {10, 20, 0, 0}, .rgba = {1, 1, 1, 1}, .text = "a", .textSize = 12},
    };

    ui::DrawList px = guiBridge::toPixels(list, 2.0f);

    EXPECT_EQ(px[0].rect, (ui::Rect{2, 4, 6, 8}));
    EXPECT_FLOAT_EQ(px[0].radius, 10);
    EXPECT_NEAR(px[0].rgba[0], 0.2140f, 1e-3);
    EXPECT_FLOAT_EQ(px[0].rgba[1], 0.0f);
    EXPECT_FLOAT_EQ(px[0].rgba[2], 1.0f);
    EXPECT_FLOAT_EQ(px[0].rgba[3], 0.25f);
    EXPECT_EQ(px[1].rect, (ui::Rect{20, 40, 0, 0}));
    EXPECT_FLOAT_EQ(px[1].textSize, 24);
}

TEST(GuiBridge, ToPixelsScalesClipAndStroke) {
    ui::DrawList list{
        {.kind = ui::DrawKind::Rect,
         .rect = {1, 2, 3, 4},
         .strokeWidth = 1.5f,
         .strokeRgba = {0.5f, 1.0f, 0.0f, 0.5f},
         .clip = ui::Rect{5, 6, 7, 8}},
        {.kind = ui::DrawKind::Image, .rect = {1, 1, 2, 2}, .image = "a.png"},
    };

    ui::DrawList px = guiBridge::toPixels(list, 2.0f);

    EXPECT_FLOAT_EQ(px[0].strokeWidth, 3);
    EXPECT_NEAR(px[0].strokeRgba[0], 0.2140f, 1e-3);
    EXPECT_FLOAT_EQ(px[0].strokeRgba[1], 1.0f);
    EXPECT_FLOAT_EQ(px[0].strokeRgba[3], 0.5f);
    EXPECT_EQ(px[0].clip, (ui::Rect{10, 12, 14, 16}));
    EXPECT_FALSE(px[1].clip.has_value());
    EXPECT_EQ(px[1].image, "a.png");
}

TEST(GuiBridge, RoutesLeftButtonAndHover) {
    LuaWindow w;
    w.run(kButtonScript);
    w.layout();

    guiBridge::routePointer(motion(150, 120), w.window);
    guiBridge::routePointer(button(SDL_BUTTON_LEFT, true, 150, 120), w.window);
    guiBridge::routePointer(button(SDL_BUTTON_LEFT, false, 150, 120), w.window);
    guiBridge::routePointer(motion(10, 10), w.window);
    std::string out = LuaWindow::pump();

    for (const char* name :
         {"MouseEnter", "MouseButton1Down", "MouseButton1Up", "MouseButton1Click", "MouseLeave"})
        EXPECT_THAT(out, HasSubstr(name));
}

TEST(GuiBridge, IgnoresOtherButtonsAndEvents) {
    LuaWindow w;
    w.run(kButtonScript);
    w.layout();

    guiBridge::routePointer(button(SDL_BUTTON_RIGHT, true, 150, 120), w.window);
    guiBridge::routePointer(button(SDL_BUTTON_RIGHT, false, 150, 120), w.window);
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    guiBridge::routePointer(key, w.window);
    std::string out = LuaWindow::pump();

    EXPECT_THAT(out, testing::Not(HasSubstr("MouseButton1")));
}

TEST(GuiBridge, WindowLeaveEndsHover) {
    LuaWindow w;
    w.run(kButtonScript);
    w.layout();

    guiBridge::routePointer(motion(150, 120), w.window);
    SDL_Event leave{};
    leave.type = SDL_EVENT_WINDOW_MOUSE_LEAVE;
    guiBridge::routePointer(leave, w.window);
    std::string out = LuaWindow::pump();

    EXPECT_THAT(out, HasSubstr("MouseLeave"));
    EXPECT_TRUE(w.window.guiPointer().hovered.isNull());
}

TEST(GuiBridge, ClosedWindowDrawsNoUi) {
    LuaWindow w;
    w.run(kButtonScript);
    w.window.requestClose(true);
    LuaWindow::pump();

    std::scoped_lock lock(w.window.gui().mutex);
    ui::DrawList list =
        guiBridge::compose(w.window.gui().tree, {800, 600}, nullptr, "f", 0, {});
    EXPECT_EQ(list.size(), 1u);
}

TEST(GuiBridge, ComposePassesInsetToGuiThatDoesNotIgnoreIt) {
    ButtonTree t;
    t.tree.node(t.root).ignoreGuiInset = false;

    ui::DrawList list = guiBridge::compose(t.tree, {800, 600}, fakeMeasure, "f", 26, {});

    EXPECT_EQ(list[0].rect, (ui::Rect{0, 26, 200, 100}));
    EXPECT_EQ(list[1].rect, (ui::Rect{10, 36, 80, 20}));
    EXPECT_TRUE(t.tree.hitTest({20, 20}).isNull());
    EXPECT_EQ(t.tree.hitTest({20, 46}), t.button);
}

TEST(GuiBridge, ComposeKeepsDefaultGuiUnderMenuBar) {
    ButtonTree t;
    ui::DrawList list = guiBridge::compose(t.tree, {800, 600}, fakeMeasure, "f", 26, {});
    EXPECT_EQ(list[0].rect, (ui::Rect{0, 0, 200, 100}));
}

TEST(GuiBridge, ActiveFrameBlocksPointerToButtonBehind) {
    LuaWindow w;
    w.run(kButtonScript);
    w.run(R"(
        local modal = Instance.new("ScreenGui")
        modal.DisplayOrder = 1
        local cover = Instance.new("Frame", { Parent = modal })
        cover.Size = UDim2.fromScale(1, 1)
        cover.BackgroundTransparency = 0.5
        cover.Active = true
        modal.Parent = Window
    )");
    w.layout();

    guiBridge::routePointer(motion(150, 120), w.window);
    guiBridge::routePointer(button(SDL_BUTTON_LEFT, true, 150, 120), w.window);
    guiBridge::routePointer(button(SDL_BUTTON_LEFT, false, 150, 120), w.window);
    std::string out = LuaWindow::pump();

    EXPECT_THAT(out, testing::Not(HasSubstr("Mouse")));
}

TEST(GuiBridge, HoverShadesButtonInComposedList) {
    LuaWindow w;
    w.run(kButtonScript);
    w.layout();

    guiBridge::routePointer(motion(150, 120), w.window);
    std::scoped_lock lock(w.window.gui().mutex);
    ui::DrawList list =
        guiBridge::compose(w.window.gui().tree, {800, 600}, nullptr, "f", 0, {});
    ASSERT_EQ(list[0].kind, ui::DrawKind::Rect);
    EXPECT_NEAR(list[0].rgba[0], 0.85f, 1e-5f);
}

TEST(GuiBridge, NonInteractableButtonIgnoresPointer) {
    LuaWindow w;
    w.run(R"(
        local gui = Instance.new("ScreenGui")
        gui.Parent = Window
        local b = Instance.new("TextButton", { Parent = gui })
        b.Position = UDim2.fromOffset(100, 100)
        b.Size = UDim2.fromOffset(100, 50)
        b.Interactable = false
        for _, name in {"MouseEnter", "MouseButton1Down", "MouseButton1Up", "MouseButton1Click"} do
            b[name]:Connect(function() print(name) end)
        end
    )");
    w.layout();
    LuaWindow::pump();

    guiBridge::routePointer(motion(150, 120), w.window);
    guiBridge::routePointer(button(SDL_BUTTON_LEFT, true, 150, 120), w.window);
    guiBridge::routePointer(button(SDL_BUTTON_LEFT, false, 150, 120), w.window);
    std::string out = LuaWindow::pump();

    EXPECT_THAT(out, testing::Not(HasSubstr("Mouse")));
    EXPECT_TRUE(w.window.guiPointer().hovered.isNull());
    std::scoped_lock lock(w.window.gui().mutex);
    ui::DrawList list =
        guiBridge::compose(w.window.gui().tree, {800, 600}, nullptr, "f", 0, {});
    EXPECT_FLOAT_EQ(list[0].rgba[0], 1.0f);
    EXPECT_FLOAT_EQ(list[0].rgba[3], 0.5f);
}
