#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import luau;
import input;
import menu;
import globalshortcut;
import luauGamepadImpl;
import luauGlobalShortcutImpl;
import luauPowerImpl;
import desktopServices;
import eventRouter;

namespace {
    template <typename T>
    luau::service::Lazy<T> unmade() {
        return luau::service::Lazy<T>([]() -> std::unique_ptr<T> {
            ADD_FAILURE() << "service made by the router";
            return nullptr;
        });
    }

    // Window와 WindowObject는 SDL 비디오가 있어야 만들 수 있어서 창은
    // 찾은 id만 기록하고 visit은 부르지 않음
    class EventRouterTest : public ::testing::Test {
       protected:
        std::vector<SDL_WindowID> dispatched;
        std::vector<std::string> calls;
        bool liveWindow = false;

        menu::NullBackend menus;
        input::handler inputs;
        LuauGamepadImpl gamepadImpl;
        luau::service::Lazy<luau::object::GamepadObject> gamepad =
            unmade<luau::object::GamepadObject>();
        luau::service::Lazy<luau::object::ClipboardObject> clipboard =
            unmade<luau::object::ClipboardObject>();
        luau::service::Lazy<luau::object::PowerObject> power =
            unmade<luau::object::PowerObject>();
        globalshortcut::NullBackend shortcutBackend;
        LuauGlobalShortcutImpl shortcutImpl{shortcutBackend, false};
        luau::service::Lazy<luau::object::GlobalShortcutObject> shortcut =
            unmade<luau::object::GlobalShortcutObject>();
        DesktopServices desktop{nullptr};

        app::EventRouter router{
            {
                .dispatch =
                    [this](SDL_WindowID id, const app::WindowVisit&) {
                        dispatched.push_back(id);
                    },
                .menus = menus,
                .input = inputs,
            },
            {
                .targets =
                    {
                        .gamepadImpl = gamepadImpl,
                        .gamepad = gamepad,
                        .clipboard = clipboard,
                        .power = power,
                        .shortcutImpl = shortcutImpl,
                        .shortcut = shortcut,
                    },
                .desktop = desktop,
                .themeChanged = [this] { calls.push_back("theme"); },
                .menuSignal =
                    [this](const SDL_Event& e) {
                        calls.push_back(std::format("signal {}", e.user.code));
                    },
                .menuClick =
                    [this](SDL_WindowID w, int tag, std::uintptr_t gen) {
                        calls.push_back(std::format("click {} {} {}", w, tag, gen));
                    },
            },
            {
                .hasLiveWindow = [this] { return liveWindow; },
                .requestCloseAll = [this] { calls.push_back("closeAll"); },
                .quit = [this] { calls.push_back("quit"); },
            }
        };
    };

    SDL_Event ofType(Uint32 type) {
        SDL_Event e{};
        e.type = type;
        return e;
    }

    SDL_Event menuEvent(menu::Signal signal, SDL_WindowID w, int tag, std::uintptr_t gen) {
        SDL_Event e = ofType(menu::eventType());
        e.user.windowID = w;
        e.user.code = tag;
        e.user.data1 = reinterpret_cast<void*>(static_cast<std::intptr_t>(signal));
        e.user.data2 = reinterpret_cast<void*>(gen);
        return e;
    }
}

TEST_F(EventRouterTest, QuitAsksLiveWindowsToCloseInsteadOfQuitting) {
    liveWindow = true;
    router.handle(ofType(SDL_EVENT_QUIT), true);
    EXPECT_EQ(calls, std::vector<std::string>{"closeAll"});
}

TEST_F(EventRouterTest, QuitEndsTheLoopWithoutLiveWindows) {
    router.handle(ofType(SDL_EVENT_QUIT), true);
    EXPECT_EQ(calls, std::vector<std::string>{"quit"});
}

TEST_F(EventRouterTest, WindowEventsGoToTheWindowNamedByTheirOwnField) {
    SDL_Event key = ofType(SDL_EVENT_KEY_DOWN);
    key.key.windowID = 3;
    SDL_Event text = ofType(SDL_EVENT_TEXT_INPUT);
    text.text.windowID = 4;
    SDL_Event wheel = ofType(SDL_EVENT_MOUSE_WHEEL);
    wheel.wheel.windowID = 5;
    SDL_Event button = ofType(SDL_EVENT_MOUSE_BUTTON_UP);
    button.button.windowID = 6;
    button.button.button = SDL_BUTTON_LEFT;
    SDL_Event finger = ofType(SDL_EVENT_FINGER_DOWN);
    finger.tfinger.windowID = 7;
    char path[] = "/tmp/a.txt";
    SDL_Event drop = ofType(SDL_EVENT_DROP_FILE);
    drop.drop.windowID = 8;
    drop.drop.data = path;
    SDL_Event moved = ofType(SDL_EVENT_WINDOW_MOVED);
    moved.window.windowID = 9;

    for (const SDL_Event& e : {key, text, wheel, button, finger, drop, moved})
        router.handle(e, true);

    EXPECT_EQ(dispatched, (std::vector<SDL_WindowID>{3, 4, 5, 6, 7, 8, 9}));
    EXPECT_TRUE(calls.empty());
}

TEST_F(EventRouterTest, MouseMotionReachesTheWindowEvenWhenNotForLua) {
    SDL_Event motion = ofType(SDL_EVENT_MOUSE_MOTION);
    motion.motion.windowID = 2;
    router.handle(motion, false);
    EXPECT_EQ(dispatched, std::vector<SDL_WindowID>{2});
}

TEST_F(EventRouterTest, DropWithoutPathAndUnknownMouseButtonFindNoWindow) {
    SDL_Event drop = ofType(SDL_EVENT_DROP_FILE);
    drop.drop.windowID = 1;
    SDL_Event button = ofType(SDL_EVENT_MOUSE_BUTTON_DOWN);
    button.button.windowID = 1;
    button.button.button = 0;

    router.handle(drop, true);
    router.handle(button, true);

    EXPECT_TRUE(dispatched.empty());
}

TEST_F(EventRouterTest, IgnoredJoystickAndPenEventsTouchNothing) {
    for (Uint32 type : {SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_SENSOR_UPDATE, SDL_EVENT_PEN_AXIS})
        router.handle(ofType(type), true);

    EXPECT_TRUE(dispatched.empty());
    EXPECT_TRUE(calls.empty());
}

TEST_F(EventRouterTest, MenuClicksAndOtherSignalsTakeSeparatePaths) {
    router.handle(menuEvent(menu::Signal::Click, 4, 12, 7), true);
    router.handle(menuEvent(menu::Signal::ContextClosed, 4, 0, 7), true);
    router.handle(menuEvent(menu::Signal::AboutClick, 0, 5, 7), true);

    EXPECT_EQ(calls, (std::vector<std::string>{"click 4 12 7", "signal 0", "signal 5"}));
    EXPECT_TRUE(dispatched.empty());
}

TEST_F(EventRouterTest, ThemeChangeGoesToTheEngine) {
    router.handle(ofType(SDL_EVENT_SYSTEM_THEME_CHANGED), true);
    EXPECT_EQ(calls, std::vector<std::string>{"theme"});
}

TEST_F(EventRouterTest, ServiceEventsWaitForTheScriptToMakeTheService) {
    SDL_Event suspend = ofType(power::eventType());
    suspend.user.code = power::kSuspend;
    SDL_Event trigger = ofType(globalshortcut::eventType());
    trigger.user.code = 1;

    router.handle(ofType(SDL_EVENT_CLIPBOARD_UPDATE), true);
    router.handle(suspend, true);
    router.handle(trigger, true);

    EXPECT_EQ(clipboard.find(), nullptr);
    EXPECT_EQ(power.find(), nullptr);
    EXPECT_EQ(shortcut.find(), nullptr);
    EXPECT_TRUE(dispatched.empty());
    EXPECT_TRUE(calls.empty());
}
