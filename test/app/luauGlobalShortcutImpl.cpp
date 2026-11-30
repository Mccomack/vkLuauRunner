#include <gtest/gtest.h>
import std;
import globalshortcut;
import luauGlobalShortcutImpl;

namespace {
    struct FakeBackend : globalshortcut::Backend {
        bool isSupported = true;
        std::map<int, std::string> active;

        bool supported() const override { return isSupported; }
        bool registerKey(int id, const globalshortcut::Accelerator& acc) override {
            active[id] = globalshortcut::canonical(acc);
            return true;
        }
        void unregister(int id) override { active.erase(id); }
    };
}

TEST(LuauGlobalShortcutImpl, ResolvesIdsToRegisteredText) {
    FakeBackend backend;
    LuauGlobalShortcutImpl impl(backend, true);

    ASSERT_TRUE(impl.add("CmdOrCtrl+Alt+K"));
    ASSERT_EQ(backend.active.size(), 1u);
    auto [id, key] = *backend.active.begin();
    EXPECT_EQ(key, "Alt+Meta+k");
    EXPECT_EQ(impl.acceleratorFor(id), "CmdOrCtrl+Alt+K");
    EXPECT_TRUE(impl.contains("Cmd+Option+k"));

    EXPECT_TRUE(impl.remove("Cmd+Alt+K"));
    EXPECT_EQ(impl.acceleratorFor(id), std::nullopt);
}

TEST(LuauGlobalShortcutImpl, SupportedFollowsBackend) {
    FakeBackend backend;
    LuauGlobalShortcutImpl impl(backend, false);
    EXPECT_TRUE(impl.supported());
    backend.isSupported = false;
    EXPECT_FALSE(impl.supported());
}

TEST(LuauGlobalShortcutImpl, DestructionReleasesShortcuts) {
    FakeBackend backend;
    {
        LuauGlobalShortcutImpl impl(backend, false);
        impl.add("Ctrl+Alt+A");
        impl.add("Ctrl+Alt+B");
        EXPECT_EQ(backend.active.size(), 2u);
    }
    EXPECT_TRUE(backend.active.empty());
}
