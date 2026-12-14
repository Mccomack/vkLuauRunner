#include <gtest/gtest.h>
import std;
import win32Keys;
import globalshortcut;

TEST(Win32Keys, LettersAndDigits) {
    EXPECT_EQ(win32keys::virtualKey("a"), 0x41u);
    EXPECT_EQ(win32keys::virtualKey("z"), 0x5Au);
    EXPECT_EQ(win32keys::virtualKey("0"), 0x30u);
    EXPECT_EQ(win32keys::virtualKey("9"), 0x39u);
}

TEST(Win32Keys, NamedKeys) {
    EXPECT_EQ(win32keys::virtualKey("Enter"), 0x0Du);
    EXPECT_EQ(win32keys::virtualKey("Backspace"), 0x08u);
    EXPECT_EQ(win32keys::virtualKey("Delete"), 0x2Eu);
    EXPECT_EQ(win32keys::virtualKey("ArrowLeft"), 0x25u);
    EXPECT_EQ(win32keys::virtualKey("F1"), 0x70u);
    EXPECT_EQ(win32keys::virtualKey("F12"), 0x7Bu);
}

TEST(Win32Keys, EveryParsedNamedKeyIsMapped) {
    for (std::string name :
         {"Enter",  "Tab",       "Space",     "Escape",    "Backspace",
          "Delete", "Home",      "End",       "PageUp",    "PageDown",
          "ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "F1",
          "F2",     "F3",        "F4",        "F5",        "F6",
          "F7",     "F8",        "F9",        "F10",       "F11",
          "F12"}) {
        auto acc = globalshortcut::parse("Ctrl+" + name, false);
        ASSERT_TRUE(acc) << name;
        EXPECT_NE(win32keys::virtualKey(acc->key), 0u) << name;
    }
}

TEST(Win32Keys, UnknownAndLayoutDependentKeysAreZero) {
    for (std::string_view key : {"", "A", "-", "+", "F0", "F13", "enter"})
        EXPECT_EQ(win32keys::virtualKey(key), 0u) << key;
}

TEST(Win32Keys, ModifierFlags) {
    globalshortcut::Accelerator acc;
    EXPECT_EQ(win32keys::modifiers(acc), 0x4000u);

    acc.alt = true;
    EXPECT_EQ(win32keys::modifiers(acc), 0x4001u);
    acc = {};
    acc.ctrl = true;
    EXPECT_EQ(win32keys::modifiers(acc), 0x4002u);
    acc = {};
    acc.shift = true;
    EXPECT_EQ(win32keys::modifiers(acc), 0x4004u);
    acc = {};
    acc.meta = true;
    EXPECT_EQ(win32keys::modifiers(acc), 0x4008u);
}
