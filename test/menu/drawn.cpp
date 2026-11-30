#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import window;
import menu;

namespace {
    using menu::Item;
    using menu::Kind;

    Item leaf(std::string id, std::string title) {
        Item i;
        i.id = std::move(id);
        i.title = std::move(title);
        return i;
    }

    // 태그: open=1 save=2
    menu::Menu sample() {
        Item open = leaf("open", "Open");
        open.shortcut = "Ctrl+O";
        Item file;
        file.kind = Kind::Submenu;
        file.title = "File";
        file.children = {open, leaf("save", "Save")};
        return menu::Menu{{file}};
    }

    class DrawnBackendTest : public ::testing::Test {
       protected:
        std::unique_ptr<Window> win;
        menu::DrawnBackend backend;

        void SetUp() override {
            try {
                win = std::make_unique<Window>(640, 480);
            } catch (const std::exception& e) {
                GTEST_SKIP() << "창을 만들 수 없음: " << e.what();
            }
            backend.setTextMeasure([](std::string_view t, float) {
                return static_cast<float>(t.size()) * 7.0f;
            });
            backend.setMenu(*win, sample());
            // 이전 시험이 남긴 사용자 이벤트 비우기
            SDL_FlushEvents(menu::eventType(), menu::eventType());
        }

        SDL_WindowID id() const { return SDL_GetWindowID(*win); }

        bool motion(float x, float y) {
            SDL_Event e{};
            e.type = SDL_EVENT_MOUSE_MOTION;
            e.motion.windowID = id();
            e.motion.x = x;
            e.motion.y = y;
            return backend.handleEvent(e);
        }

        bool button(bool down, float x, float y, Uint8 b = SDL_BUTTON_LEFT) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.windowID = id();
            e.button.button = b;
            e.button.down = down;
            e.button.x = x;
            e.button.y = y;
            return backend.handleEvent(e);
        }

        bool key(SDL_Keycode k, SDL_Scancode sc, bool down, SDL_Keymod mod = 0) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.windowID = id();
            e.key.key = k;
            e.key.scancode = sc;
            e.key.down = down;
            e.key.mod = mod;
            return backend.handleEvent(e);
        }

        // 보낸 클릭이 SDL 이벤트 큐에 들어왔다면 그 태그, 없으면 0
        int takeClick() {
            SDL_PumpEvents();
            SDL_Event e;
            if (SDL_PeepEvents(
                    &e, 1, SDL_GETEVENT, menu::eventType(), menu::eventType()
                ) != 1)
                return 0;
            EXPECT_EQ(e.user.windowID, id());
            return e.user.code;
        }
    };
}

TEST_F(DrawnBackendTest, BarAreaIsConsumedAndContentBelowIsNot) {
    EXPECT_TRUE(motion(300, 10));
    EXPECT_FALSE(motion(300, 200));
    EXPECT_FALSE(button(true, 300, 200));
    EXPECT_FALSE(button(false, 300, 200));
}

TEST_F(DrawnBackendTest, ClickingAnItemPostsAnSdlEvent) {
    EXPECT_TRUE(button(true, 20, 10));   // File 제목
    EXPECT_TRUE(button(false, 20, 10));
    EXPECT_EQ(takeClick(), 0);

    EXPECT_TRUE(button(true, 30, 26 + 36));  // Save
    EXPECT_TRUE(button(false, 30, 26 + 36));
    EXPECT_EQ(takeClick(), 2);
}

TEST_F(DrawnBackendTest, ShortcutPostsAndSwallowsTheKeyUp) {
    EXPECT_TRUE(key(SDLK_O, SDL_SCANCODE_O, true, SDL_KMOD_LCTRL));
    EXPECT_EQ(takeClick(), 1);

    EXPECT_TRUE(key(SDLK_O, SDL_SCANCODE_O, false));
    EXPECT_FALSE(key(SDLK_O, SDL_SCANCODE_O, false));
}

TEST_F(DrawnBackendTest, UnboundKeysPassThrough) {
    EXPECT_FALSE(key(SDLK_X, SDL_SCANCODE_X, true));
    EXPECT_FALSE(key(SDLK_X, SDL_SCANCODE_X, false));
    EXPECT_EQ(takeClick(), 0);
}

TEST_F(DrawnBackendTest, CollectDrawGivesCommandsOnlyForWindowsWithMenus) {
    std::vector<menu::DrawCommand> cmds;
    backend.collectDraw(*win, cmds);
    ASSERT_FALSE(cmds.empty());
    EXPECT_EQ(cmds.front().rect.w, 640.0f);

    backend.clearMenu(*win);
    cmds.clear();
    backend.collectDraw(*win, cmds);
    EXPECT_TRUE(cmds.empty());
    EXPECT_FALSE(motion(300, 10));
}

TEST_F(DrawnBackendTest, OpenMenuBlocksWheelAndTextUntilClosed) {
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.windowID = id();
    EXPECT_FALSE(backend.handleEvent(wheel));

    button(true, 20, 10);
    button(false, 20, 10);
    EXPECT_TRUE(backend.handleEvent(wheel));

    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    focus.window.windowID = id();
    EXPECT_FALSE(backend.handleEvent(focus));
    EXPECT_FALSE(backend.handleEvent(wheel));
}

TEST_F(DrawnBackendTest, UpdateItemDisablesTheShortcut) {
    Item open = leaf("open", "Open");
    open.shortcut = "Ctrl+O";
    open.enabled = false;
    backend.updateItem(*win, 1, open);

    EXPECT_FALSE(key(SDLK_O, SDL_SCANCODE_O, true, SDL_KMOD_LCTRL));
    EXPECT_EQ(takeClick(), 0);
}

TEST_F(DrawnBackendTest, EventsForOtherWindowsAreIgnored) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = id() + 1000;
    e.motion.x = 20;
    e.motion.y = 10;
    EXPECT_FALSE(backend.handleEvent(e));
}

TEST_F(DrawnBackendTest, KindIsVirtualAndInsetFollowsTheMenu) {
    EXPECT_EQ(backend.kind(), menu::BackendKind::Virtual);
    EXPECT_EQ(backend.topInset(*win), 26.0f);

    backend.clearMenu(*win);
    EXPECT_EQ(backend.topInset(*win), 0.0f);
}

TEST_F(DrawnBackendTest, WindowWithoutAMenuIsLeftAlone) {
    Window other(320, 240);
    SDL_Window* sdl = other;

    EXPECT_EQ(backend.topInset(sdl), 0.0f);

    std::vector<menu::DrawCommand> cmds;
    backend.collectDraw(sdl, cmds);
    EXPECT_TRUE(cmds.empty());

    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = SDL_GetWindowID(sdl);
    e.motion.x = 20;
    e.motion.y = 10;
    EXPECT_FALSE(backend.handleEvent(e));
}

TEST(DrawnBackendNoWindow, NativeBackendsIgnoreDrawHooks) {
    menu::NullBackend native;
    EXPECT_EQ(native.kind(), menu::BackendKind::None);
    EXPECT_EQ(native.topInset(nullptr), 0.0f);

    std::vector<menu::DrawCommand> cmds;
    native.collectDraw(nullptr, cmds);
    EXPECT_TRUE(cmds.empty());

    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    EXPECT_FALSE(native.handleEvent(e));
}

TEST_F(DrawnBackendTest, WindowDestroyedDropsTheMenu) {
    backend.windowDestroyed(*win);

    EXPECT_EQ(backend.topInset(*win), 0.0f);
    std::vector<menu::DrawCommand> cmds;
    backend.collectDraw(*win, cmds);
    EXPECT_TRUE(cmds.empty());
    EXPECT_FALSE(motion(300, 10));
    EXPECT_FALSE(key(SDLK_O, SDL_SCANCODE_O, true, SDL_KMOD_LCTRL));
    EXPECT_EQ(takeClick(), 0);
}

TEST_F(DrawnBackendTest, KeyboardNavigationSwallowsKeysAndPostsTheChoice) {
    EXPECT_TRUE(key(SDLK_F10, SDL_SCANCODE_F10, true));
    EXPECT_TRUE(key(SDLK_F10, SDL_SCANCODE_F10, false));

    EXPECT_TRUE(key(SDLK_DOWN, SDL_SCANCODE_DOWN, true));
    EXPECT_TRUE(key(SDLK_DOWN, SDL_SCANCODE_DOWN, true));  // Save
    EXPECT_TRUE(key(SDLK_RETURN, SDL_SCANCODE_RETURN, true));
    EXPECT_EQ(takeClick(), 2);

    EXPECT_TRUE(key(SDLK_RETURN, SDL_SCANCODE_RETURN, false));
    EXPECT_FALSE(key(SDLK_X, SDL_SCANCODE_X, true));
}

TEST_F(DrawnBackendTest, EscapeClosesAndItsKeyUpIsSwallowed) {
    key(SDLK_F10, SDL_SCANCODE_F10, true);
    EXPECT_TRUE(key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, true));
    EXPECT_TRUE(key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, false));

    EXPECT_FALSE(key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, true));
    EXPECT_FALSE(key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, false));
}

TEST_F(DrawnBackendTest, FocusLossClosesAMenuOpenedFromTheKeyboard) {
    key(SDLK_F10, SDL_SCANCODE_F10, true);
    key(SDLK_F10, SDL_SCANCODE_F10, false);

    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    focus.window.windowID = id();
    EXPECT_FALSE(backend.handleEvent(focus));

    EXPECT_FALSE(key(SDLK_X, SDL_SCANCODE_X, true));
}
