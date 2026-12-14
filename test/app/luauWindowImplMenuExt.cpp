#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import window;
import luauWindowImpl;
import frameDriver;
import input;
import menu;

namespace {
    struct RecordingBackend : menu::Backend {
        std::vector<std::string> calls;
        bool popups = true;

        menu::BackendKind kind() const override { return menu::BackendKind::Native; }
        void setMenu(SDL_Window*, const menu::Menu&) override { calls.push_back("set"); }
        void clearMenu(SDL_Window*) override { calls.push_back("clear"); }
        void updateItem(SDL_Window*, int tag, const menu::Item& item) override {
            calls.push_back(std::format("update:{}:{}", tag, item.checked));
        }
        void showContextMenu(
            SDL_Window*,
            const menu::Menu& m,
            float x,
            float y
        ) override {
            if (!popups)
                menu::Backend::showContextMenu(nullptr, m, x, y);
            calls.push_back(std::format(
                "popup:{}:{}:{}", m.items.at(0).children.size(), x, y
            ));
        }
    };

    menu::Item radio(std::string id, bool checked = false) {
        menu::Item i;
        i.kind = menu::Kind::Check;
        i.id = id;
        i.title = id;
        i.radio = true;
        i.group = "size";
        i.checked = checked;
        return i;
    }

    // 태그: small=1 medium=2 large=3
    menu::Menu radioMenu() {
        menu::Item view{.kind = menu::Kind::Submenu, .title = "View"};
        view.children = {radio("small"), radio("medium", true), radio("large")};
        return menu::Menu{{view}};
    }

    // 태그: cut=1 wrap=2 left=3 right=4
    menu::Menu contextMenu() {
        menu::Item root{.kind = menu::Kind::Submenu, .title = "Context"};
        menu::Item wrap{.kind = menu::Kind::Check, .id = "wrap", .title = "Wrap"};
        menu::Item left = radio("left", true);
        left.group = "align";
        menu::Item right = radio("right");
        right.group = "align";
        root.children = {
            menu::Item{.kind = menu::Kind::Item, .id = "cut", .title = "Cut"},
            wrap, left, right
        };
        return menu::Menu{{root}};
    }

    class LuauWindowImplMenuExtTest : public ::testing::Test {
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

TEST_F(LuauWindowImplMenuExtTest, RadioClickChecksItAndClearsTheOldOne) {
    impl->setMenu(radioMenu());
    menus.calls.clear();

    auto click = impl->onMenuClick(3);
    ASSERT_TRUE(click);
    EXPECT_EQ(click->id, "large");
    EXPECT_TRUE(click->checked);

    std::ranges::sort(menus.calls);
    EXPECT_EQ(menus.calls, (std::vector<std::string>{"update:2:false", "update:3:true"}));
    EXPECT_FALSE(impl->menuItem("medium")->checked);
    EXPECT_TRUE(impl->menuItem("large")->checked);
}

TEST_F(LuauWindowImplMenuExtTest, ClickingTheCheckedRadioKeepsItChecked) {
    impl->setMenu(radioMenu());
    menus.calls.clear();

    auto click = impl->onMenuClick(2);
    ASSERT_TRUE(click);
    EXPECT_TRUE(click->checked);
    EXPECT_TRUE(menus.calls.empty());
    EXPECT_TRUE(impl->menuItem("medium")->checked);
}

TEST_F(LuauWindowImplMenuExtTest, DisabledRadioIsIgnored) {
    impl->setMenu(radioMenu());
    impl->updateMenuItem("small", std::nullopt, false, std::nullopt);
    menus.calls.clear();

    EXPECT_FALSE(impl->onMenuClick(1));
    EXPECT_TRUE(menus.calls.empty());
    EXPECT_TRUE(impl->menuItem("medium")->checked);
}

TEST_F(LuauWindowImplMenuExtTest, SetCheckedOnARadioAppliesTheGroupRule) {
    impl->setMenu(radioMenu());
    menus.calls.clear();

    impl->updateMenuItem("small", std::nullopt, std::nullopt, true);
    std::ranges::sort(menus.calls);
    EXPECT_EQ(menus.calls, (std::vector<std::string>{"update:1:true", "update:2:false"}));
    EXPECT_FALSE(impl->menuItem("medium")->checked);

    impl->updateMenuItem("small", std::nullopt, std::nullopt, false);
    EXPECT_FALSE(impl->menuItem("small")->checked);
    EXPECT_FALSE(impl->menuItem("medium")->checked);
}

TEST_F(LuauWindowImplMenuExtTest, ContextMenuReachesTheBackend) {
    EXPECT_FALSE(impl->onContextMenuClick(1));

    impl->showContextMenu(contextMenu(), 12.5f, 40);
    EXPECT_EQ(menus.calls, (std::vector<std::string>{"popup:4:12.5:40"}));
}

TEST_F(LuauWindowImplMenuExtTest, ContextClicksResolveAgainstThePopupNotTheBar) {
    impl->setMenu(radioMenu());
    impl->showContextMenu(contextMenu(), 0, 0);
    menus.calls.clear();

    auto cut = impl->onContextMenuClick(1);
    ASSERT_TRUE(cut);
    EXPECT_EQ(cut->id, "cut");
    EXPECT_FALSE(cut->checked);

    auto wrap = impl->onContextMenuClick(2);
    ASSERT_TRUE(wrap);
    EXPECT_TRUE(wrap->checked);

    auto right = impl->onContextMenuClick(4);
    ASSERT_TRUE(right);
    EXPECT_EQ(right->id, "right");
    EXPECT_TRUE(right->checked);

    // 닫힌 팝업이라 백엔드에 맞출 상태가 없고 메뉴바 항목도 그대로
    EXPECT_TRUE(menus.calls.empty());
    EXPECT_FALSE(impl->menuItem("cut"));
    EXPECT_TRUE(impl->menuItem("medium")->checked);
    EXPECT_FALSE(impl->onContextMenuClick(9));
}

TEST_F(LuauWindowImplMenuExtTest, ANewPopupReplacesTheOldModel) {
    impl->showContextMenu(contextMenu(), 0, 0);

    menu::Item root{.kind = menu::Kind::Submenu, .title = "Context"};
    root.children = {menu::Item{.kind = menu::Kind::Item, .id = "other", .title = "Other"}};
    impl->showContextMenu(menu::Menu{{root}}, 0, 0);

    auto click = impl->onContextMenuClick(1);
    ASSERT_TRUE(click);
    EXPECT_EQ(click->id, "other");
}

TEST_F(LuauWindowImplMenuExtTest, UnsupportedBackendThrowsAndKeepsNoPopup) {
    menus.popups = false;
    EXPECT_THROW(impl->showContextMenu(contextMenu(), 0, 0), std::runtime_error);
    EXPECT_FALSE(impl->onContextMenuClick(1));
}

TEST_F(LuauWindowImplMenuExtTest, DetachedWindowRefusesPopupsAndForgetsTheLast) {
    impl->showContextMenu(contextMenu(), 0, 0);
    impl->detach();
    EXPECT_FALSE(impl->onContextMenuClick(1));
    EXPECT_THROW(impl->showContextMenu(contextMenu(), 0, 0), std::runtime_error);
}

TEST_F(LuauWindowImplMenuExtTest, ClicksQueuedBeforeAMenuSwapAreDropped) {
    impl->setMenu(radioMenu());
    auto before = menu::generation();
    impl->setMenu(radioMenu());

    EXPECT_FALSE(impl->onMenuClick(3, before));
    EXPECT_FALSE(impl->menuItem("large")->checked);

    auto click = impl->onMenuClick(3, menu::generation());
    ASSERT_TRUE(click);
    EXPECT_EQ(click->id, "large");
}

TEST_F(LuauWindowImplMenuExtTest, ContextClicksFromAnOlderPopupAreDropped) {
    impl->showContextMenu(contextMenu(), 0, 0);
    auto before = menu::generation();

    menu::Item root{.kind = menu::Kind::Submenu, .title = "Context"};
    root.children = {menu::Item{.kind = menu::Kind::Item, .id = "other", .title = "Other"}};
    impl->showContextMenu(menu::Menu{{root}}, 0, 0);

    EXPECT_FALSE(impl->onContextMenuClick(1, before));
    auto click = impl->onContextMenuClick(1);
    ASSERT_TRUE(click);
    EXPECT_EQ(click->id, "other");
}

TEST_F(LuauWindowImplMenuExtTest, SetMenuItemRejectsTitlesThatAreNotUtf8) {
    impl->setMenu(radioMenu());
    menus.calls.clear();

    EXPECT_THROW(
        impl->updateMenuItem("small", std::string("\xc3"), std::nullopt, std::nullopt),
        std::invalid_argument
    );
    EXPECT_THROW(
        impl->updateMenuItem(
            "small", std::string("a\0b", 3), std::nullopt, std::nullopt
        ),
        std::invalid_argument
    );
    EXPECT_EQ(impl->menuItem("small")->title, "small");
    EXPECT_TRUE(menus.calls.empty());
}
