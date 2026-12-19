#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import window;
import luauWindowImpl;
import frameDriver;
import input;
import menu;
import luau;

namespace {
    struct RecordingBackend : menu::Backend {
        std::vector<std::string> calls;
        menu::BackendKind backendKind = menu::BackendKind::Native;
        float inset = 0;

        menu::BackendKind kind() const override { return backendKind; }
        float topInset(SDL_Window*) override { return inset; }

        void setMenu(SDL_Window*, const menu::Menu& m) override {
            calls.push_back(std::format("set:{}", m.items.size()));
        }
        void clearMenu(SDL_Window*) override { calls.push_back("clear"); }
        void updateItem(SDL_Window*, int tag, const menu::Item& item) override {
            calls.push_back(std::format(
                "update:{}:{}:{}:{}",
                tag,
                item.title,
                item.enabled,
                item.checked
            ));
        }
        void windowDestroyed(SDL_Window*) override {
            calls.push_back("destroyed");
        }
    };

    menu::Menu sampleMenu() {
        menu::Item open{.kind = menu::Kind::Item, .id = "open", .title = "Open"};
        menu::Item grid{.kind = menu::Kind::Check, .id = "grid", .title = "Grid"};
        menu::Item file{
            .kind = menu::Kind::Submenu, .title = "File", .children = {open, grid}
        };
        return menu::Menu{{file}};
    }

    class LuauWindowImplTest : public ::testing::Test {
       protected:
        std::unique_ptr<Window> win;
        FrameDriver frames{[] { return true; }};
        input::handler inputs;
        RecordingBackend menus;
        std::unique_ptr<LuauWindowImpl> impl;

        void SetUp() override {
            try {
                win = std::make_unique<Window>(640, 480);
            } catch (const std::exception& e) {
                GTEST_SKIP() << "창을 만들 수 없음: " << e.what();
            }
            impl = std::make_unique<LuauWindowImpl>(*win, frames, inputs, menus);
        }
    };
}

TEST_F(LuauWindowImplTest, ForwardsTitleAndSizeToWindow) {
    impl->setTitle("Hello");
    impl->setSize(500, 400);
    EXPECT_EQ(win->title(), "Hello");
    EXPECT_EQ(win->size(), (std::pair{500, 400}));
    EXPECT_EQ(impl->title(), "Hello");
    EXPECT_EQ(impl->size(), (std::pair{500, 400}));
}

TEST_F(LuauWindowImplTest, ModeMapsBetweenLuauAndWindowEnums) {
    using luau::object::WindowMode;
    impl->setMode(WindowMode::Borderless);
    EXPECT_EQ(win->mode(), Window::Mode::eBorderless);
    EXPECT_EQ(impl->mode(), WindowMode::Borderless);

    impl->setMode(WindowMode::Windowed);
    EXPECT_EQ(win->mode(), Window::Mode::eWindowed);
    EXPECT_EQ(impl->mode(), WindowMode::Windowed);
}

TEST_F(LuauWindowImplTest, VisibleAndResizableForwarded) {
    impl->setVisible(false);
    EXPECT_FALSE(win->visible());
    impl->setVisible(true);
    EXPECT_TRUE(impl->visible());

    impl->setResizable(false);
    EXPECT_FALSE(win->resizable());
}

TEST_F(LuauWindowImplTest, PixelSizeComesFromSdlNotCachedFlag) {
    win->setPixelSize(1, 1);
    EXPECT_EQ(impl->pixelSize(), win->queryPixelSize());
}

TEST_F(LuauWindowImplTest, FpsComesFromFrameDriver) {
    EXPECT_EQ(impl->fps(), 0);
    frames.setFps(58);
    EXPECT_EQ(impl->fps(), 58);
}

TEST_F(LuauWindowImplTest, FpsLimitForwardedToFrameDriver) {
    impl->setFpsLimit(144);
    EXPECT_EQ(frames.getFpsLimit(), 144);
    EXPECT_EQ(impl->fpsLimit(), 144);

    impl->setFpsLimit(0);
    EXPECT_EQ(impl->fpsLimit(), 0);

    impl->setFpsLimit(-1);
    EXPECT_EQ(impl->fpsLimit(), -1);
}

TEST_F(LuauWindowImplTest, SetMenuReachesBackendAndClearOnlyWhenSet) {
    impl->clearMenu();
    EXPECT_TRUE(menus.calls.empty());

    impl->setMenu(sampleMenu());
    impl->clearMenu();
    EXPECT_EQ(menus.calls, (std::vector<std::string>{"set:1", "clear"}));
}

TEST_F(LuauWindowImplTest, UpdateMenuItemValidatesAndForwardsTag) {
    EXPECT_THROW(impl->updateMenuItem("open", {}, true, {}), std::invalid_argument);

    impl->setMenu(sampleMenu());
    menus.calls.clear();

    impl->updateMenuItem("open", "Open...", false, std::nullopt);
    impl->updateMenuItem("grid", std::nullopt, std::nullopt, true);
    EXPECT_EQ(
        menus.calls,
        (std::vector<std::string>{"update:1:Open...:false:false", "update:2:Grid:true:true"})
    );

    EXPECT_THROW(impl->updateMenuItem("nope", {}, true, {}), std::invalid_argument);
    EXPECT_THROW(impl->updateMenuItem("open", {}, {}, true), std::invalid_argument);
    EXPECT_THROW(impl->updateMenuItem("open", "", {}, {}), std::invalid_argument);
}

TEST_F(LuauWindowImplTest, ClickTogglesCheckItemsOnly) {
    EXPECT_FALSE(impl->onMenuClick(1).has_value());

    impl->setMenu(sampleMenu());
    menus.calls.clear();

    auto open = impl->onMenuClick(1);
    ASSERT_TRUE(open);
    EXPECT_EQ(open->id, "open");
    EXPECT_FALSE(open->checked);
    EXPECT_TRUE(menus.calls.empty());

    auto on = impl->onMenuClick(2);
    ASSERT_TRUE(on);
    EXPECT_EQ(on->id, "grid");
    EXPECT_TRUE(on->checked);

    auto off = impl->onMenuClick(2);
    ASSERT_TRUE(off);
    EXPECT_FALSE(off->checked);
    EXPECT_EQ(menus.calls.size(), 2u);

    EXPECT_FALSE(impl->onMenuClick(99).has_value());
    EXPECT_FALSE(impl->onMenuClick(0).has_value());
}

TEST_F(LuauWindowImplTest, DetachNotifiesBackendAndForgetsMenu) {
    impl->setMenu(sampleMenu());
    menus.calls.clear();

    impl->detach();
    EXPECT_EQ(menus.calls, (std::vector<std::string>{"destroyed"}));
    EXPECT_FALSE(impl->onMenuClick(1).has_value());
    EXPECT_THROW(impl->setMenu(sampleMenu()), std::runtime_error);
}

TEST_F(LuauWindowImplTest, MenuBarKindMapsFromTheBackend) {
    using luau::object::MenuBarKind;
    menus.backendKind = menu::BackendKind::Native;
    EXPECT_EQ(impl->menuBarKind(), MenuBarKind::Native);
    menus.backendKind = menu::BackendKind::Virtual;
    EXPECT_EQ(impl->menuBarKind(), MenuBarKind::Virtual);
    menus.backendKind = menu::BackendKind::None;
    EXPECT_EQ(impl->menuBarKind(), MenuBarKind::None);
}

TEST_F(LuauWindowImplTest, MenuBarHeightIsTheBackendsInset) {
    EXPECT_EQ(impl->menuBarHeight(), 0.0f);
    menus.inset = 26;
    EXPECT_EQ(impl->menuBarHeight(), 26.0f);
}

TEST_F(LuauWindowImplTest, ClosedOnlyAfterDetach) {
    EXPECT_FALSE(impl->closed());
    impl->detach();
    EXPECT_TRUE(impl->closed());
    EXPECT_THROW(impl->title(), std::runtime_error);
    EXPECT_FALSE(impl->menuItem("any"));
}

TEST_F(LuauWindowImplTest, VSyncIsKeptByTheFrameDriverEvenAfterDetach) {
    EXPECT_TRUE(impl->vsync());
    impl->setVSync(false);
    EXPECT_FALSE(frames.getVSync());

    impl->detach();
    EXPECT_FALSE(impl->vsync());
    impl->setVSync(true);
    EXPECT_TRUE(impl->vsync());
}

TEST_F(LuauWindowImplTest, OpacityMinSizeAndDensityForwarded) {
    impl->setMinSize(320, 200);
    EXPECT_EQ(impl->minSize(), (std::pair{320, 200}));

    EXPECT_GT(impl->pixelDensity(), 0.0f);
    EXPECT_FALSE(impl->maximized());

    float before = impl->opacity();
    EXPECT_GE(before, 0.0f);
    EXPECT_LE(before, 1.0f);
}

TEST_F(LuauWindowImplTest, MenuItemReturnsCurrentStateWithoutChildren) {
    EXPECT_FALSE(impl->menuItem("open"));

    impl->setMenu(sampleMenu());
    auto open = impl->menuItem("open");
    ASSERT_TRUE(open);
    EXPECT_EQ(open->title, "Open");
    EXPECT_TRUE(open->enabled);

    impl->updateMenuItem("grid", "Grid!", false, true);
    auto grid = impl->menuItem("grid");
    ASSERT_TRUE(grid);
    EXPECT_EQ(grid->title, "Grid!");
    EXPECT_FALSE(grid->enabled);
    EXPECT_TRUE(grid->checked);

    EXPECT_FALSE(impl->menuItem("missing"));

    impl->clearMenu();
    EXPECT_FALSE(impl->menuItem("open"));
}

TEST_F(LuauWindowImplTest, EveryWindowAccessThrowsAfterDetach) {
    impl->setMenu(sampleMenu());
    impl->detach();

    EXPECT_THROW(impl->title(), std::runtime_error);
    EXPECT_THROW(impl->setTitle("x"), std::runtime_error);
    EXPECT_THROW(impl->setSize(10, 10), std::runtime_error);
    EXPECT_THROW(impl->focus(), std::runtime_error);
    EXPECT_THROW(impl->menuBarHeight(), std::runtime_error);
    EXPECT_THROW(impl->size(), std::runtime_error);
    EXPECT_THROW(impl->pixelSize(), std::runtime_error);
    EXPECT_THROW(impl->position(), std::runtime_error);
    EXPECT_THROW(impl->setPosition(1, 1), std::runtime_error);
    EXPECT_THROW(impl->resizable(), std::runtime_error);
    EXPECT_THROW(impl->setResizable(true), std::runtime_error);
    EXPECT_THROW(impl->mode(), std::runtime_error);
    EXPECT_THROW(impl->setMode(luau::object::WindowMode::Windowed), std::runtime_error);
    EXPECT_THROW(impl->visible(), std::runtime_error);
    EXPECT_THROW(impl->setVisible(true), std::runtime_error);
    EXPECT_THROW(impl->minimized(), std::runtime_error);
    EXPECT_THROW(impl->focused(), std::runtime_error);
    EXPECT_THROW(impl->maximize(), std::runtime_error);
    EXPECT_THROW(impl->restore(), std::runtime_error);
    EXPECT_THROW(impl->minimize(), std::runtime_error);
    EXPECT_THROW(impl->keyDown(input::keyboard::A), std::runtime_error);
    EXPECT_THROW(impl->mouseButtonDown(input::mouseButton::Left), std::runtime_error);
    EXPECT_THROW(impl->mousePosition(), std::runtime_error);
    EXPECT_THROW(impl->mouseInside(), std::runtime_error);
    EXPECT_THROW(impl->textInput(), std::runtime_error);
    EXPECT_THROW(impl->setTextInput(false), std::runtime_error);
    EXPECT_THROW(impl->relativeMouse(), std::runtime_error);
    EXPECT_THROW(impl->setRelativeMouse(false), std::runtime_error);
    EXPECT_THROW(impl->maximized(), std::runtime_error);
    EXPECT_THROW(impl->pixelDensity(), std::runtime_error);
    EXPECT_THROW(impl->displayId(), std::runtime_error);
    EXPECT_THROW(impl->alwaysOnTop(), std::runtime_error);
    EXPECT_THROW(impl->setAlwaysOnTop(false), std::runtime_error);
    EXPECT_THROW(impl->opacity(), std::runtime_error);
    EXPECT_THROW(impl->setOpacity(1.0f), std::runtime_error);
    EXPECT_THROW(impl->minSize(), std::runtime_error);
    EXPECT_THROW(impl->setMinSize(1, 1), std::runtime_error);
}

TEST_F(LuauWindowImplTest, MenuCallsAfterDetachSeeNoMenu) {
    impl->setMenu(sampleMenu());
    impl->detach();
    menus.calls.clear();

    EXPECT_NO_THROW(impl->clearMenu());
    EXPECT_THROW(impl->updateMenuItem("open", {}, true, {}), std::invalid_argument);
    EXPECT_FALSE(impl->menuItem("open"));
    EXPECT_TRUE(menus.calls.empty());
}

TEST_F(LuauWindowImplTest, DetachTwiceNotifiesTheBackendOnce) {
    impl->detach();
    impl->detach();
    EXPECT_EQ(menus.calls, (std::vector<std::string>{"destroyed"}));
}

TEST_F(LuauWindowImplTest, MouseStateIsReadForThisWindowOnly) {
    SDL_WindowID mine = SDL_GetWindowID(*win);
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = mine + 1000;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = true;
    e.button.x = 9;
    e.button.y = 9;
    inputs.process(e);
    EXPECT_FALSE(impl->mouseButtonDown(input::mouseButton::Left));
    EXPECT_FALSE(impl->mouseInside());

    e.button.windowID = mine;
    inputs.process(e);
    EXPECT_TRUE(impl->mouseButtonDown(input::mouseButton::Left));
    EXPECT_EQ(impl->mousePosition(), (std::pair{9.f, 9.f}));
}

TEST_F(LuauWindowImplTest, DetachForgetsTheWindowsInputState) {
    SDL_WindowID mine = SDL_GetWindowID(*win);
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = mine;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = true;
    e.button.x = 3;
    e.button.y = 4;
    inputs.process(e);
    ASSERT_TRUE(inputs.isMouseDown(mine, input::mouseButton::Left));

    impl->detach();
    EXPECT_FALSE(inputs.isMouseDown(mine, input::mouseButton::Left));
    EXPECT_EQ(inputs.mousePosition(mine), (std::pair{0.f, 0.f}));
}

TEST_F(LuauWindowImplTest, OpacityRoundTripsWithinRange) {
    impl->setOpacity(0.25f);
    EXPECT_NEAR(impl->opacity(), 0.25f, 0.01f);

    impl->setOpacity(1.0f);
    EXPECT_NEAR(impl->opacity(), 1.0f, 0.01f);
}

TEST_F(LuauWindowImplTest, NegativeMinSizeIsRejectedBySdl) {
    EXPECT_THROW(impl->setMinSize(-1, 10), std::runtime_error);
}

TEST_F(LuauWindowImplTest, MenuItemCopyOfASubmenuHasNoChildren) {
    menu::Menu m = sampleMenu();
    m.items[0].id = "file";
    impl->setMenu(m);

    auto file = impl->menuItem("file");
    ASSERT_TRUE(file);
    EXPECT_EQ(file->kind, menu::Kind::Submenu);
    EXPECT_TRUE(file->children.empty());
    EXPECT_TRUE(impl->menuItem("open"));
}

TEST_F(LuauWindowImplTest, ClickOnDisabledItemIsIgnored) {
    impl->setMenu(sampleMenu());
    impl->updateMenuItem("open", std::nullopt, false, std::nullopt);
    impl->updateMenuItem("grid", std::nullopt, false, std::nullopt);
    menus.calls.clear();

    EXPECT_FALSE(impl->onMenuClick(1).has_value());
    EXPECT_FALSE(impl->onMenuClick(2).has_value());
    EXPECT_TRUE(menus.calls.empty());
    EXPECT_FALSE(impl->menuItem("grid")->checked);

    impl->updateMenuItem("grid", std::nullopt, true, std::nullopt);
    menus.calls.clear();
    auto on = impl->onMenuClick(2);
    ASSERT_TRUE(on);
    EXPECT_TRUE(on->checked);
}
