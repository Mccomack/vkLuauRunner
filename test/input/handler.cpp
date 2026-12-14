#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import input;

namespace {
    SDL_Event key(SDL_Scancode sc, bool down, bool repeat = false, SDL_WindowID w = 1) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.windowID = w;
        e.key.scancode = sc;
        e.key.down = down;
        e.key.repeat = repeat;
        return e;
    }

    SDL_Event button(Uint8 b, bool down, float x, float y, SDL_WindowID w = 1) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID = w;
        e.button.button = b;
        e.button.down = down;
        e.button.x = x;
        e.button.y = y;
        return e;
    }

    SDL_Event motion(float x, float y, SDL_WindowID w = 1) {
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = w;
        e.motion.x = x;
        e.motion.y = y;
        return e;
    }

    SDL_Event windowEvent(SDL_EventType t, SDL_WindowID w) {
        SDL_Event e{};
        e.type = t;
        e.window.windowID = w;
        return e;
    }
}

using input::Status;
using input::keyboard;

TEST(InputHandler, KeyLifecycleThroughFrames) {
    input::handler h;
    EXPECT_EQ(h.getKeyStatus(keyboard::W), Status::eNone);

    h.beginFrame();
    h.process(key(SDL_SCANCODE_W, true));
    EXPECT_EQ(h.getKeyStatus(keyboard::W), Status::ePress);
    EXPECT_TRUE(h.isKeyDown(keyboard::W));

    h.beginFrame();
    EXPECT_EQ(h.getKeyStatus(keyboard::W), Status::eRepeat);
    EXPECT_TRUE(h.isKeyDown(keyboard::W));

    h.beginFrame();
    h.process(key(SDL_SCANCODE_W, false));
    EXPECT_EQ(h.getKeyStatus(keyboard::W), Status::eRelease);
    EXPECT_FALSE(h.isKeyDown(keyboard::W));

    h.beginFrame();
    EXPECT_EQ(h.getKeyStatus(keyboard::W), Status::eNone);
}

TEST(InputHandler, OsRepeatDoesNotRetriggerPress) {
    input::handler h;
    h.process(key(SDL_SCANCODE_A, true));
    h.beginFrame();
    h.process(key(SDL_SCANCODE_A, true, true));
    EXPECT_EQ(h.getKeyStatus(keyboard::A), Status::eRepeat);
}

TEST(InputHandler, PressAndReleaseInTheSameFrameReportsRelease) {
    input::handler h;
    h.beginFrame();
    h.process(key(SDL_SCANCODE_S, true));
    h.process(key(SDL_SCANCODE_S, false));
    EXPECT_EQ(h.getKeyStatus(keyboard::S), Status::eRelease);
    EXPECT_FALSE(h.isKeyDown(keyboard::S));
}

TEST(InputHandler, WasPressedAndWasReleasedSeeATapWithinOneFrame) {
    input::handler h;
    h.beginFrame();
    h.process(key(SDL_SCANCODE_S, true));
    h.process(key(SDL_SCANCODE_S, false));
    EXPECT_TRUE(h.wasPressed(keyboard::S));
    EXPECT_TRUE(h.wasReleased(keyboard::S));

    h.beginFrame();
    EXPECT_FALSE(h.wasPressed(keyboard::S));
    EXPECT_FALSE(h.wasReleased(keyboard::S));
}

TEST(InputHandler, WasPressedAndWasReleasedFollowFrames) {
    input::handler h;
    h.beginFrame();
    h.process(key(SDL_SCANCODE_W, true));
    EXPECT_TRUE(h.wasPressed(keyboard::W));
    EXPECT_FALSE(h.wasReleased(keyboard::W));

    h.beginFrame();
    h.process(key(SDL_SCANCODE_W, true, true));
    EXPECT_FALSE(h.wasPressed(keyboard::W));
    EXPECT_FALSE(h.wasReleased(keyboard::W));

    h.beginFrame();
    h.process(key(SDL_SCANCODE_W, false));
    h.process(key(SDL_SCANCODE_W, true));
    EXPECT_TRUE(h.wasPressed(keyboard::W));
    EXPECT_TRUE(h.wasReleased(keyboard::W));
    EXPECT_EQ(h.getKeyStatus(keyboard::W), Status::ePress);

    h.beginFrame();
    h.process(key(SDL_SCANCODE_J, false));
    EXPECT_FALSE(h.wasReleased(keyboard::J));
}

TEST(InputHandler, UnmappedKeysAreIgnored) {
    input::handler h;
    h.process(key(SDL_SCANCODE_UNKNOWN, true));
    h.process(key(SDL_SCANCODE_MEDIA_NEXT_TRACK, true));
    for (size_t i = 0; i < static_cast<size_t>(keyboard::Count); i++)
        EXPECT_FALSE(h.isKeyDown(static_cast<keyboard>(i)));
}

TEST(InputHandler, KeyboardFocusFollowsFocusEvents) {
    input::handler h;
    EXPECT_EQ(h.focusedWindow(), 0u);

    h.process(windowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED, 7));
    EXPECT_EQ(h.focusedWindow(), 7u);

    h.process(windowEvent(SDL_EVENT_WINDOW_FOCUS_LOST, 3));
    EXPECT_EQ(h.focusedWindow(), 7u);

    h.process(windowEvent(SDL_EVENT_WINDOW_FOCUS_LOST, 7));
    EXPECT_EQ(h.focusedWindow(), 0u);
}

TEST(InputHandler, MouseStateIsPerWindow) {
    input::handler h;
    h.process(motion(10, 20, 1));
    h.process(motion(30, 40, 2));
    h.process(button(SDL_BUTTON_LEFT, true, 10, 20, 1));

    EXPECT_EQ(h.mousePosition(1), (std::pair{10.f, 20.f}));
    EXPECT_EQ(h.mousePosition(2), (std::pair{30.f, 40.f}));
    EXPECT_TRUE(h.isMouseDown(1, input::mouseButton::Left));
    EXPECT_FALSE(h.isMouseDown(2, input::mouseButton::Left));
    EXPECT_FALSE(h.isMouseDown(1, input::mouseButton::Right));

    h.process(button(SDL_BUTTON_LEFT, false, 10, 20, 1));
    EXPECT_FALSE(h.isMouseDown(1, input::mouseButton::Left));
}

TEST(InputHandler, MouseEnterAndLeaveTrackInside) {
    input::handler h;
    EXPECT_FALSE(h.isMouseInside(1));

    h.process(windowEvent(SDL_EVENT_WINDOW_MOUSE_ENTER, 1));
    EXPECT_TRUE(h.isMouseInside(1));
    EXPECT_FALSE(h.isMouseInside(2));

    h.process(windowEvent(SDL_EVENT_WINDOW_MOUSE_LEAVE, 1));
    EXPECT_FALSE(h.isMouseInside(1));
}

TEST(InputHandler, UnknownWindowAndForgetReturnDefaults) {
    input::handler h;
    EXPECT_EQ(h.mousePosition(99), (std::pair{0.f, 0.f}));
    EXPECT_FALSE(h.isMouseDown(99, input::mouseButton::Left));

    h.process(motion(5, 6, 4));
    h.forgetWindow(4);
    EXPECT_EQ(h.mousePosition(4), (std::pair{0.f, 0.f}));
    EXPECT_FALSE(h.isMouseInside(4));
}

TEST(InputHandler, ExtraMouseButtonsAreIgnoredSafely) {
    input::handler h;
    h.process(button(9, true, 1, 1, 1));
    for (auto b : {input::mouseButton::Left, input::mouseButton::Middle,
                   input::mouseButton::Right, input::mouseButton::X1,
                   input::mouseButton::X2})
        EXPECT_FALSE(h.isMouseDown(1, b));
}

TEST(InputHandler, MotionMarksOnlyThatWindowAsInside) {
    input::handler h;
    h.process(motion(1, 1, 1));
    EXPECT_TRUE(h.isMouseInside(1));
    EXPECT_FALSE(h.isMouseInside(2));

    h.process(windowEvent(SDL_EVENT_WINDOW_MOUSE_LEAVE, 2));
    EXPECT_TRUE(h.isMouseInside(1));
}

TEST(InputHandler, ButtonEventUpdatesThePositionOfItsWindowOnly) {
    input::handler h;
    h.process(motion(5, 5, 2));
    h.process(button(SDL_BUTTON_RIGHT, true, 40, 50, 1));

    EXPECT_EQ(h.mousePosition(1), (std::pair{40.f, 50.f}));
    EXPECT_EQ(h.mousePosition(2), (std::pair{5.f, 5.f}));
    EXPECT_TRUE(h.isMouseDown(1, input::mouseButton::Right));
}

TEST(InputHandler, ForgetWindowDropsHeldButtonsAndKeepsOtherWindows) {
    input::handler h;
    h.process(button(SDL_BUTTON_LEFT, true, 1, 1, 4));
    h.process(button(SDL_BUTTON_LEFT, true, 2, 2, 5));
    h.process(windowEvent(SDL_EVENT_WINDOW_MOUSE_ENTER, 5));

    h.forgetWindow(4);
    EXPECT_FALSE(h.isMouseDown(4, input::mouseButton::Left));
    EXPECT_TRUE(h.isMouseDown(5, input::mouseButton::Left));
    EXPECT_TRUE(h.isMouseInside(5));
}

TEST(InputHandler, KeyStateIsNotPerWindow) {
    input::handler h;
    h.process(key(SDL_SCANCODE_K, true, false, 1));
    h.process(key(SDL_SCANCODE_K, false, false, 2));
    EXPECT_FALSE(h.isKeyDown(keyboard::K));
}

TEST(InputHandler, KeyUpWithoutDownIsNotARelease) {
    input::handler h;
    h.beginFrame();
    h.process(key(SDL_SCANCODE_J, false));
    EXPECT_EQ(h.getKeyStatus(keyboard::J), Status::eNone);
}
