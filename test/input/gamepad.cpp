#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import input;

using input::gamepadAxis;
using input::gamepadButton;
using input::gamepads;
using Kind = input::gamepads::Change::Kind;

namespace {
    SDL_Event padButton(SDL_JoystickID id, Uint8 b, bool down) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
        e.gbutton.which = id;
        e.gbutton.button = b;
        e.gbutton.down = down;
        return e;
    }

    SDL_Event padAxis(SDL_JoystickID id, Uint8 a, Sint16 v) {
        SDL_Event e{};
        e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        e.gaxis.which = id;
        e.gaxis.axis = a;
        e.gaxis.value = v;
        return e;
    }

    SDL_Event padDevice(SDL_EventType t, SDL_JoystickID id) {
        SDL_Event e{};
        e.type = t;
        e.gdevice.which = id;
        return e;
    }
}

TEST(GamepadNames, ButtonNamesRoundTripAndMatchSDLOrder) {
    EXPECT_EQ(input::gamepadButtonName(gamepadButton::South), "South");
    EXPECT_EQ(input::gamepadButtonName(gamepadButton::DPadRight), "DPadRight");
    EXPECT_EQ(input::gamepadButtonFromName("LeftShoulder"), gamepadButton::LeftShoulder);
    EXPECT_EQ(input::gamepadButtonFromSDL(SDL_GAMEPAD_BUTTON_GUIDE), gamepadButton::Guide);
    EXPECT_EQ(input::kGamepadButtons, static_cast<size_t>(SDL_GAMEPAD_BUTTON_COUNT));

    for (size_t i = 0; i < input::kGamepadButtons; i++) {
        auto b = static_cast<gamepadButton>(i);
        EXPECT_EQ(input::gamepadButtonFromName(input::gamepadButtonName(b)), b);
    }
}

TEST(GamepadNames, AxisNamesRoundTrip) {
    EXPECT_EQ(input::kGamepadAxes, static_cast<size_t>(SDL_GAMEPAD_AXIS_COUNT));
    EXPECT_EQ(input::gamepadAxisFromName("RightTrigger"), gamepadAxis::RightTrigger);
    EXPECT_EQ(input::gamepadAxisName(gamepadAxis::LeftY), "LeftY");
    EXPECT_EQ(input::gamepadAxisFromSDL(SDL_GAMEPAD_AXIS_RIGHTX), gamepadAxis::RightX);
}

TEST(GamepadNames, UnknownNamesAndCodesAreRejected) {
    EXPECT_EQ(input::gamepadButtonFromName("south"), std::nullopt);
    EXPECT_EQ(input::gamepadButtonFromName(""), std::nullopt);
    EXPECT_EQ(input::gamepadAxisFromName("LeftZ"), std::nullopt);
    EXPECT_EQ(input::gamepadButtonFromSDL(SDL_GAMEPAD_BUTTON_INVALID), std::nullopt);
    EXPECT_EQ(input::gamepadButtonFromSDL(SDL_GAMEPAD_BUTTON_COUNT), std::nullopt);
    EXPECT_EQ(input::gamepadAxisFromSDL(SDL_GAMEPAD_AXIS_COUNT), std::nullopt);
}

TEST(GamepadNames, TypeNames) {
    using input::gamepadType;
    EXPECT_EQ(input::gamepadTypeFromSDL(SDL_GAMEPAD_TYPE_PS5), gamepadType::PS5);
    EXPECT_EQ(input::gamepadTypeFromSDL(SDL_GAMEPAD_TYPE_XBOXONE), gamepadType::XboxOne);
    EXPECT_EQ(input::gamepadTypeFromSDL(SDL_GAMEPAD_TYPE_UNKNOWN), gamepadType::Unknown);
    EXPECT_EQ(
        input::gamepadTypeFromSDL(static_cast<SDL_GamepadType>(999)),
        gamepadType::Unknown
    );
    EXPECT_EQ(input::gamepadTypeName(gamepadType::PS5), "PS5");
    EXPECT_EQ(input::gamepadTypeName(gamepadType::JoyConPair), "JoyConPair");
    EXPECT_EQ(input::gamepadTypeName(gamepadType::Unknown), "Unknown");
}

TEST(GamepadNames, AxisNormalization) {
    EXPECT_FLOAT_EQ(input::normalizeAxis(0), 0.0f);
    EXPECT_FLOAT_EQ(input::normalizeAxis(32767), 1.0f);
    EXPECT_FLOAT_EQ(input::normalizeAxis(-32767), -1.0f);
    EXPECT_FLOAT_EQ(input::normalizeAxis(-32768), -1.0f);
    EXPECT_NEAR(input::normalizeAxis(16384), 0.5f, 1e-4f);
}

TEST(Gamepads, AddedPadsAreListedInIdOrder) {
    gamepads g;
    g.add(9, "Pad B", input::gamepadType::PS5);
    g.add(3, "Pad A", input::gamepadType::XboxOne);

    auto list = g.list();
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].id, 3u);
    EXPECT_EQ(list[0].name, "Pad A");
    EXPECT_EQ(list[0].type, input::gamepadType::XboxOne);
    EXPECT_EQ(list[1].id, 9u);
    EXPECT_TRUE(g.connected(9));
    EXPECT_FALSE(g.connected(4));
}

TEST(Gamepads, ButtonsTrackPressAndRelease) {
    gamepads g;
    g.add(1, "Pad", input::gamepadType::Standard);

    auto c = g.process(padButton(1, SDL_GAMEPAD_BUTTON_SOUTH, true));
    ASSERT_TRUE(c);
    EXPECT_EQ(c->kind, Kind::Button);
    EXPECT_EQ(c->id, 1u);
    EXPECT_EQ(c->button, gamepadButton::South);
    EXPECT_TRUE(c->down);
    EXPECT_TRUE(g.isDown(1, gamepadButton::South));
    EXPECT_FALSE(g.isDown(1, gamepadButton::East));

    c = g.process(padButton(1, SDL_GAMEPAD_BUTTON_SOUTH, false));
    ASSERT_TRUE(c);
    EXPECT_FALSE(c->down);
    EXPECT_FALSE(g.isDown(1, gamepadButton::South));
}

TEST(Gamepads, RepeatedButtonStateIsNotAChange) {
    gamepads g;
    g.add(1, "Pad", input::gamepadType::Standard);
    EXPECT_TRUE(g.process(padButton(1, SDL_GAMEPAD_BUTTON_START, true)));
    EXPECT_FALSE(g.process(padButton(1, SDL_GAMEPAD_BUTTON_START, true)));
    EXPECT_FALSE(g.process(padButton(1, SDL_GAMEPAD_BUTTON_BACK, false)));
}

TEST(Gamepads, AxesAreNormalizedAndOnlyChangesReported) {
    gamepads g;
    g.add(2, "Pad", input::gamepadType::Standard);

    auto c = g.process(padAxis(2, SDL_GAMEPAD_AXIS_LEFTX, -32768));
    ASSERT_TRUE(c);
    EXPECT_EQ(c->kind, Kind::Axis);
    EXPECT_EQ(c->axis, gamepadAxis::LeftX);
    EXPECT_FLOAT_EQ(c->value, -1.0f);
    EXPECT_FLOAT_EQ(g.axis(2, gamepadAxis::LeftX), -1.0f);
    EXPECT_FLOAT_EQ(g.axis(2, gamepadAxis::LeftY), 0.0f);

    EXPECT_FALSE(g.process(padAxis(2, SDL_GAMEPAD_AXIS_LEFTX, -32768)));
    EXPECT_FALSE(g.process(padAxis(2, SDL_GAMEPAD_AXIS_RIGHTY, 0)));

    g.process(padAxis(2, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767));
    EXPECT_FLOAT_EQ(g.axis(2, gamepadAxis::RightTrigger), 1.0f);
}

TEST(Gamepads, EventsFromUnknownPadsOrButtonsAreIgnored) {
    gamepads g;
    g.add(1, "Pad", input::gamepadType::Standard);

    EXPECT_FALSE(g.process(padButton(5, SDL_GAMEPAD_BUTTON_SOUTH, true)));
    EXPECT_FALSE(g.process(padAxis(5, SDL_GAMEPAD_AXIS_LEFTX, 100)));
    EXPECT_FALSE(g.process(padButton(1, 200, true)));
    EXPECT_FALSE(g.process(padAxis(1, 200, 100)));
    EXPECT_FALSE(g.isDown(5, gamepadButton::South));
    EXPECT_FLOAT_EQ(g.axis(5, gamepadAxis::LeftX), 0.0f);
}

TEST(Gamepads, AddedEventAloneDoesNotConnect) {
    gamepads g;
    EXPECT_FALSE(g.process(padDevice(SDL_EVENT_GAMEPAD_ADDED, 4)));
    EXPECT_FALSE(g.connected(4));
}

TEST(Gamepads, RemovalClearsStateAndIsReportedOnce) {
    gamepads g;
    g.add(1, "Pad", input::gamepadType::Standard);
    g.process(padButton(1, SDL_GAMEPAD_BUTTON_NORTH, true));
    g.process(padAxis(1, SDL_GAMEPAD_AXIS_LEFTY, 20000));

    auto c = g.process(padDevice(SDL_EVENT_GAMEPAD_REMOVED, 1));
    ASSERT_TRUE(c);
    EXPECT_EQ(c->kind, Kind::Removed);
    EXPECT_EQ(c->id, 1u);
    EXPECT_FALSE(g.connected(1));
    EXPECT_FALSE(g.isDown(1, gamepadButton::North));
    EXPECT_FLOAT_EQ(g.axis(1, gamepadAxis::LeftY), 0.0f);
    EXPECT_TRUE(g.list().empty());

    EXPECT_FALSE(g.process(padDevice(SDL_EVENT_GAMEPAD_REMOVED, 1)));
}

TEST(Gamepads, ReconnectStartsFromCleanState) {
    gamepads g;
    g.add(1, "Pad", input::gamepadType::Standard);
    g.process(padButton(1, SDL_GAMEPAD_BUTTON_EAST, true));
    g.process(padDevice(SDL_EVENT_GAMEPAD_REMOVED, 1));
    g.add(1, "Pad", input::gamepadType::Standard);
    EXPECT_FALSE(g.isDown(1, gamepadButton::East));
}

TEST(Gamepads, PadsAreIndependent) {
    gamepads g;
    g.add(1, "A", input::gamepadType::Standard);
    g.add(2, "B", input::gamepadType::Standard);
    g.process(padButton(1, SDL_GAMEPAD_BUTTON_WEST, true));
    EXPECT_TRUE(g.isDown(1, gamepadButton::West));
    EXPECT_FALSE(g.isDown(2, gamepadButton::West));
}
