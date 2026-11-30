#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import globalshortcut;

using globalshortcut::Accelerator;
using globalshortcut::Registry;

namespace {
    struct FakeBackend : globalshortcut::Backend {
        std::map<int, Accelerator> active;
        std::set<std::string> takenByOthers;
        int unregisterCalls = 0;

        bool supported() const override { return true; }
        bool registerKey(int id, const Accelerator& acc) override {
            if (takenByOthers.contains(globalshortcut::canonical(acc)))
                return false;
            active[id] = acc;
            return true;
        }
        void unregister(int id) override {
            unregisterCalls++;
            active.erase(id);
        }
    };
}

TEST(GlobalShortcutParse, ResolvesCmdOrCtrlPerPlatform) {
    auto mac = globalshortcut::parse("CmdOrCtrl+Shift+K", true);
    ASSERT_TRUE(mac);
    EXPECT_TRUE(mac->meta);
    EXPECT_FALSE(mac->ctrl);
    EXPECT_TRUE(mac->shift);
    EXPECT_EQ(mac->key, "k");

    auto other = globalshortcut::parse("CmdOrCtrl+Shift+K", false);
    ASSERT_TRUE(other);
    EXPECT_TRUE(other->ctrl);
    EXPECT_FALSE(other->meta);
}

TEST(GlobalShortcutParse, CanonicalIgnoresOrderAndCase) {
    auto a = globalshortcut::parse("shift+ctrl+a", false);
    auto b = globalshortcut::parse("Ctrl+Shift+A", false);
    ASSERT_TRUE(a && b);
    EXPECT_EQ(globalshortcut::canonical(*a), "Ctrl+Shift+a");
    EXPECT_EQ(globalshortcut::canonical(*a), globalshortcut::canonical(*b));

    auto all = globalshortcut::parse("Meta+Shift+Alt+Ctrl+F5", false);
    ASSERT_TRUE(all);
    EXPECT_EQ(globalshortcut::canonical(*all), "Ctrl+Alt+Shift+Meta+F5");
}

TEST(GlobalShortcutParse, RejectsKeysThatWouldStealTyping) {
    EXPECT_FALSE(globalshortcut::parse("A", false));
    EXPECT_FALSE(globalshortcut::parse("Space", false));
    EXPECT_FALSE(globalshortcut::parse("Shift+A", false));
    EXPECT_TRUE(globalshortcut::parse("F9", false));
    EXPECT_TRUE(globalshortcut::parse("Shift+F9", false));
    EXPECT_TRUE(globalshortcut::parse("Alt+A", false));
}

TEST(GlobalShortcutParse, RejectsMalformedAndDuplicateModifiers) {
    EXPECT_FALSE(globalshortcut::parse("", false));
    EXPECT_FALSE(globalshortcut::parse("Ctrl+", false));
    EXPECT_FALSE(globalshortcut::parse("Ctrl+Hyper+A", false));
    EXPECT_FALSE(globalshortcut::parse("Ctrl+Ctrl+A", false));
    EXPECT_FALSE(globalshortcut::parse("Ctrl+NoSuchKey", false));
    // CmdOrCtrl이 이미 있는 수정자와 겹침
    EXPECT_FALSE(globalshortcut::parse("CmdOrCtrl+Ctrl+A", false));
    EXPECT_FALSE(globalshortcut::parse("CmdOrCtrl+Cmd+A", true));
    EXPECT_TRUE(globalshortcut::parse("CmdOrCtrl+Ctrl+A", true));
}

TEST(GlobalShortcutRegistry, AddRegistersWithBackend) {
    FakeBackend backend;
    Registry reg(backend, false);

    EXPECT_TRUE(reg.add("Ctrl+Alt+P"));
    ASSERT_EQ(backend.active.size(), 1u);
    EXPECT_EQ(backend.active.begin()->second.key, "p");
    EXPECT_TRUE(reg.contains("alt+ctrl+p"));
    EXPECT_EQ(reg.size(), 1u);
}

TEST(GlobalShortcutRegistry, SameCombinationTwiceIsFalse) {
    FakeBackend backend;
    Registry reg(backend, false);

    EXPECT_TRUE(reg.add("Ctrl+Alt+P"));
    EXPECT_FALSE(reg.add("Alt+Ctrl+p"));
    EXPECT_EQ(backend.active.size(), 1u);
}

TEST(GlobalShortcutRegistry, BackendRefusalIsFalseAndNotRecorded) {
    FakeBackend backend;
    backend.takenByOthers.insert("Ctrl+Alt+p");
    Registry reg(backend, false);

    EXPECT_FALSE(reg.add("Ctrl+Alt+P"));
    EXPECT_FALSE(reg.contains("Ctrl+Alt+P"));
    EXPECT_EQ(reg.size(), 0u);
}

TEST(GlobalShortcutRegistry, InvalidTextThrows) {
    FakeBackend backend;
    Registry reg(backend, false);

    EXPECT_THROW(reg.add("Ctrl+Nope"), std::invalid_argument);
    EXPECT_THROW(reg.remove("A"), std::invalid_argument);
    EXPECT_THROW((void)reg.contains(""), std::invalid_argument);
    EXPECT_TRUE(backend.active.empty());
}

TEST(GlobalShortcutRegistry, LimitIsEnforced) {
    FakeBackend backend;
    Registry reg(backend, false);

    for (std::size_t i = 0; i < Registry::kMaxShortcuts; i++) {
        std::string key = i < 26 ? std::string(1, static_cast<char>('a' + i))
                                 : std::string(1, static_cast<char>('0' + i - 26));
        ASSERT_TRUE(reg.add("Ctrl+Alt+" + key)) << key;
    }
    EXPECT_THROW(reg.add("Ctrl+Alt+F1"), std::length_error);
    EXPECT_EQ(backend.active.size(), Registry::kMaxShortcuts);

    // 이미 있는 조합은 한도와 상관없이 false
    EXPECT_FALSE(reg.add("Ctrl+Alt+a"));

    EXPECT_TRUE(reg.remove("Ctrl+Alt+a"));
    EXPECT_TRUE(reg.add("Ctrl+Alt+F1"));
}

TEST(GlobalShortcutRegistry, RemoveAndTextFor) {
    FakeBackend backend;
    Registry reg(backend, true);

    ASSERT_TRUE(reg.add("CmdOrCtrl+Shift+K"));
    int id = backend.active.begin()->first;
    EXPECT_EQ(reg.textFor(id), "CmdOrCtrl+Shift+K");

    EXPECT_FALSE(reg.remove("Ctrl+Shift+K"));
    EXPECT_TRUE(reg.remove("Cmd+Shift+K"));
    EXPECT_TRUE(backend.active.empty());
    EXPECT_EQ(reg.textFor(id), std::nullopt);
    EXPECT_FALSE(reg.remove("Cmd+Shift+K"));
}

TEST(GlobalShortcutRegistry, IdsAreNotReused) {
    FakeBackend backend;
    Registry reg(backend, false);

    ASSERT_TRUE(reg.add("Ctrl+Alt+A"));
    int first = backend.active.begin()->first;
    reg.remove("Ctrl+Alt+A");
    ASSERT_TRUE(reg.add("Ctrl+Alt+A"));
    EXPECT_NE(backend.active.begin()->first, first);
    EXPECT_EQ(reg.textFor(first), std::nullopt);
}

TEST(GlobalShortcutRegistry, ClearAndDestructorReleaseEverything) {
    FakeBackend backend;
    {
        Registry reg(backend, false);
        reg.add("Ctrl+Alt+A");
        reg.add("Ctrl+Alt+B");
        reg.clear();
        EXPECT_TRUE(backend.active.empty());
        EXPECT_EQ(reg.size(), 0u);

        reg.add("Ctrl+Alt+C");
        reg.add("Ctrl+Alt+D");
    }
    EXPECT_TRUE(backend.active.empty());
    EXPECT_EQ(backend.unregisterCalls, 4);
}

TEST(GlobalShortcutRegistry, NullBackendRefusesEverything) {
    globalshortcut::NullBackend backend;
    Registry reg(backend, false);
    EXPECT_FALSE(backend.supported());
    EXPECT_FALSE(reg.add("Ctrl+Alt+A"));
    EXPECT_EQ(reg.size(), 0u);
}

TEST(GlobalShortcutEvent, PostTriggerCarriesId) {
    if (!SDL_InitSubSystem(SDL_INIT_EVENTS))
        GTEST_SKIP() << SDL_GetError();

    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    globalshortcut::postTrigger(42);

    SDL_Event e{};
    bool found = false;
    while (SDL_PollEvent(&e))
        if (e.type == globalshortcut::eventType()) {
            found = true;
            EXPECT_EQ(e.user.code, 42);
        }
    EXPECT_TRUE(found);
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
}
