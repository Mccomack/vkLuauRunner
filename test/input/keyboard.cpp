#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import input;

TEST(InputKeyboard, NamesRoundTripForEveryKey) {
    for (size_t i = 0; i < static_cast<size_t>(input::keyboard::Count); i++) {
        auto key = static_cast<input::keyboard>(i);
        auto name = input::keyName(key);
        ASSERT_FALSE(name.empty());
        EXPECT_EQ(input::keyFromName(name), key) << name;
    }
}

TEST(InputKeyboard, KnownNames) {
    EXPECT_EQ(input::keyName(input::keyboard::W), "W");
    EXPECT_EQ(input::keyName(input::keyboard::LeftShift), "LeftShift");
    EXPECT_EQ(input::keyFromName("ArrowUp"), input::keyboard::ArrowUp);
    EXPECT_EQ(input::keyFromName("NumPadEnter"), input::keyboard::NumPadEnter);
}

TEST(InputKeyboard, UnknownNamesAreRejectedAndCaseMatters) {
    EXPECT_FALSE(input::keyFromName("Bogus").has_value());
    EXPECT_FALSE(input::keyFromName("w").has_value());
    EXPECT_FALSE(input::keyFromName("").has_value());
}

TEST(InputKeyboard, ScancodeMappingIsInverse) {
    EXPECT_EQ(input::fromScancode(SDL_SCANCODE_A), input::keyboard::A);
    EXPECT_EQ(input::toScancode(input::keyboard::Space), SDL_SCANCODE_SPACE);
    EXPECT_EQ(input::fromScancode(SDL_SCANCODE_UNKNOWN), input::keyboard::Unknown);
}

TEST(InputMouse, ButtonNamesAndSDLMapping) {
    EXPECT_EQ(input::mouseButtonName(input::mouseButton::X2), "X2");
    EXPECT_EQ(input::mouseButtonFromName("Middle"), input::mouseButton::Middle);
    EXPECT_FALSE(input::mouseButtonFromName("left").has_value());

    EXPECT_EQ(input::mouseButtonFromSDL(SDL_BUTTON_LEFT), input::mouseButton::Left);
    EXPECT_EQ(input::mouseButtonFromSDL(SDL_BUTTON_RIGHT), input::mouseButton::Right);
    EXPECT_EQ(input::mouseButtonFromSDL(SDL_BUTTON_X2), input::mouseButton::X2);
    EXPECT_FALSE(input::mouseButtonFromSDL(0).has_value());
    EXPECT_FALSE(input::mouseButtonFromSDL(6).has_value());
}

TEST(InputKeyboard, UnknownKeyHasTheNameUnknown) {
    EXPECT_EQ(input::keyName(input::keyboard::Unknown), "Unknown");
    EXPECT_EQ(input::fromScancode(SDL_SCANCODE_MEDIA_PLAY), input::keyboard::Unknown);
}

TEST(InputModifiers, EmptyWhenNoModifierIsHeld) {
    EXPECT_EQ(input::modifierNames(SDL_KMOD_NONE), "");
}

TEST(InputModifiers, LeftAndRightMapToOneName) {
    EXPECT_EQ(input::modifierNames(SDL_KMOD_LCTRL), "Ctrl");
    EXPECT_EQ(input::modifierNames(SDL_KMOD_RCTRL), "Ctrl");
    EXPECT_EQ(input::modifierNames(SDL_KMOD_CTRL), "Ctrl");
    EXPECT_EQ(input::modifierNames(SDL_KMOD_RALT), "Alt");
    EXPECT_EQ(input::modifierNames(SDL_KMOD_LSHIFT), "Shift");
    EXPECT_EQ(input::modifierNames(SDL_KMOD_RGUI), "Super");
}

TEST(InputModifiers, CombinationsUseCtrlAltShiftSuperOrder) {
    EXPECT_EQ(
        input::modifierNames(SDL_KMOD_GUI | SDL_KMOD_SHIFT | SDL_KMOD_ALT | SDL_KMOD_CTRL),
        "Ctrl+Alt+Shift+Super"
    );
    EXPECT_EQ(input::modifierNames(SDL_KMOD_RSHIFT | SDL_KMOD_LCTRL), "Ctrl+Shift");
    EXPECT_EQ(input::modifierNames(SDL_KMOD_LGUI | SDL_KMOD_LALT), "Alt+Super");
}

TEST(InputModifiers, LockAndModeKeysAreIgnored) {
    EXPECT_EQ(input::modifierNames(SDL_KMOD_NUM | SDL_KMOD_CAPS | SDL_KMOD_MODE | SDL_KMOD_SCROLL), "");
    EXPECT_EQ(input::modifierNames(SDL_KMOD_CAPS | SDL_KMOD_LSHIFT), "Shift");
}
