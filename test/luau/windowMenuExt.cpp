#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;
import menumodel;
import input;

using namespace std::chrono_literals;
using luau::object::LuauWindow;
using luau::object::WindowObject;

namespace {
    // 메뉴와 컨텍스트 메뉴만 기록하는 창
    struct MenuWindow : LuauWindow {
        std::optional<menu::Menu> menuSet;
        std::optional<menu::Menu> contextShown;
        std::pair<float, float> contextAt;
        std::pair<float, float> mouse{33.f, 44.f};
        bool popupsSupported = true;

        std::string title() const override { return "W"; }
        void setTitle(const std::string&) override {}
        std::pair<int, int> size() const override { return {800, 600}; }
        void setSize(int, int) override {}
        std::pair<int, int> pixelSize() const override { return {800, 600}; }
        std::pair<int, int> position() const override { return {0, 0}; }
        void setPosition(int, int) override {}
        bool resizable() const override { return true; }
        void setResizable(bool) override {}
        luau::object::WindowMode mode() const override {
            return luau::object::WindowMode::Windowed;
        }
        void setMode(luau::object::WindowMode) override {}
        bool visible() const override { return true; }
        void setVisible(bool) override {}
        bool minimized() const override { return false; }
        bool focused() const override { return true; }
        void maximize() override {}
        void restore() override {}
        void minimize() override {}
        void focus() override {}
        int fpsLimit() const override { return 60; }
        int fps() const override { return 0; }
        void setFpsLimit(int) override {}
        bool vsync() const override { return true; }
        void setVSync(bool) override {}
        bool keyDown(input::keyboard) const override { return false; }
        bool mouseButtonDown(input::mouseButton) const override {
            return false;
        }
        std::pair<float, float> mousePosition() const override { return mouse; }
        bool mouseInside() const override { return true; }
        float menuBarHeight() const override { return 0; }
        luau::object::MenuBarKind menuBarKind() const override {
            return luau::object::MenuBarKind::Native;
        }
        void setMenu(const menu::Menu& m) override { menuSet = m; }
        void clearMenu() override { menuSet.reset(); }
        void updateMenuItem(
            const std::string& id,
            const std::optional<std::string>&,
            const std::optional<bool>&,
            const std::optional<bool>& checked
        ) override {
            menu::Item* item = menuSet ? menu::find(*menuSet, id) : nullptr;
            if (!item)
                throw std::invalid_argument("unknown menu item");
            if (checked && *checked && item->radio)
                menu::selectRadio(*menuSet, id);
            else if (checked)
                item->checked = *checked;
        }
        bool textInput() const override { return false; }
        void setTextInput(bool) override {}
        bool relativeMouse() const override { return false; }
        void setRelativeMouse(bool) override {}
        bool cursorVisible() const override { return true; }
        void setCursorVisible(bool) override {}
        bool closed() const override { return false; }
        bool maximized() const override { return false; }
        float pixelDensity() const override { return 1; }
        int displayId() const override { return 1; }
        bool alwaysOnTop() const override { return false; }
        void setAlwaysOnTop(bool) override {}
        float opacity() const override { return 1; }
        void setOpacity(float) override {}
        std::pair<int, int> minSize() const override { return {0, 0}; }
        void setMinSize(int, int) override {}
        std::optional<menu::Menu> menu() const override { return menuSet; }
        std::optional<menu::Item> menuItem(const std::string& id) const override {
            const menu::Item* item = menuSet ? menu::find(*menuSet, id) : nullptr;
            if (!item)
                return std::nullopt;
            menu::Item copy = *item;
            copy.children.clear();
            return copy;
        }
        std::vector<luau::object::TouchPoint> touches() const override { return {}; }
        void showContextMenu(const menu::Menu& m, float x, float y) override {
            if (!popupsSupported)
                throw std::runtime_error(
                    "context menus are not supported on this platform"
                );
            contextShown = m;
            contextAt = {x, y};
        }
    };

    struct Fixture {
        MenuWindow fake;
        WindowObject window{fake};
        luau::State main;

        explicit Fixture(luau::Capability caps = luau::kDefaultCapabilities)
            : main(caps) {
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::object::registerValueTypes(*main);
            luau::registerObject(*main, window.info());
            luau::sandbox(main);
        }

        std::string run(const std::string& src) {
            luau::Environment env(main);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        std::string error(const std::string& src) {
            try {
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 2000ms) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }
    };

    constexpr const char* kRadioMenu = R"(
        Window:SetMenu({
            { Title = "View", Items = {
                { Id = "small", Title = "Small", Radio = true, Group = "size" },
                { Id = "large", Title = "Large", Radio = true, Group = "size", Checked = true },
                { Id = "grid", Title = "Grid", Check = true },
            }},
        })
    )";
}

TEST(WindowRadioMenu, RadioFieldsBuildCheckItemsWithAGroup) {
    Fixture f;
    f.run(kRadioMenu);

    ASSERT_TRUE(f.fake.menuSet);
    const auto& items = f.fake.menuSet->items[0].children;
    EXPECT_EQ(items[0].kind, menu::Kind::Check);
    EXPECT_TRUE(items[0].radio);
    EXPECT_EQ(items[0].group, "size");
    EXPECT_TRUE(items[1].checked);
    EXPECT_FALSE(items[2].radio);
}

TEST(WindowRadioMenu, GetMenuItemReportsRadioAndGroup) {
    Fixture f;
    f.run(kRadioMenu);

    std::string out = f.run(R"(
        local r = Window:GetMenuItem("large")
        print(r.Radio, r.Group, r.Check, r.Checked)
        local g = Window:GetMenuItem("grid")
        print(g.Radio, g.Group, g.Check)
    )");
    EXPECT_THAT(out, testing::HasSubstr("true\tsize\tfalse\ttrue"));
    EXPECT_THAT(out, testing::HasSubstr("false\tnil\ttrue"));
}

TEST(WindowRadioMenu, SetCheckedMovesTheSelection) {
    Fixture f;
    f.run(kRadioMenu);

    std::string out = f.run(R"(
        Window:SetMenuItem("small", { Checked = true })
        print(Window:GetMenuItem("small").Checked, Window:GetMenuItem("large").Checked)
    )");
    EXPECT_THAT(out, testing::HasSubstr("true\tfalse"));
}

TEST(WindowRadioMenu, GroupRuleErrorsAreScriptErrors) {
    Fixture f;
    auto err = [&](const char* items) {
        return f.error(std::string("Window:SetMenu({ { Title = 'V', Items = ") + items + " } })");
    };

    EXPECT_THAT(err("{ { Id = 'a', Title = 'A', Radio = true } }"), testing::HasSubstr("needs a Group"));
    EXPECT_THAT(err("{ { Id = 'a', Title = 'A', Group = 'g' } }"), testing::HasSubstr("not Radio"));
    EXPECT_THAT(
        err("{ { Id = 'a', Title = 'A', Radio = true, Group = 'g', Checked = true },"
            "  { Id = 'b', Title = 'B', Radio = true, Group = 'g', Checked = true } }"),
        testing::HasSubstr("more than one checked")
    );
    EXPECT_THAT(
        err("{ { Id = 'a', Title = 'A', Radio = true, Group = 'g' },"
            "  { Title = 'S', Items = { { Id = 'b', Title = 'B', Radio = true, Group = 'g' } } } }"),
        testing::HasSubstr("spans more than one")
    );
    EXPECT_THAT(err("{ { Id = 'a', Title = 'A', Radio = 1 } }"), testing::HasSubstr("Radio must be a boolean"));
    EXPECT_THAT(err("{ { Id = 'a', Title = 'A', Radio = true, Group = 5 } }"), testing::HasSubstr("Group must be a string"));
    EXPECT_THAT(err("{ { Title = 'S', Radio = true, Items = {} } }"), testing::HasSubstr("cannot be Radio"));
    EXPECT_FALSE(f.fake.menuSet);
}

TEST(WindowContextMenu, ParsesItemsUnderARootAndUsesTheGivenPoint) {
    Fixture f;
    f.run(R"(
        Window:ShowContextMenu({
            { Id = "cut", Title = "Cut", Shortcut = "CmdOrCtrl+X" },
            { Separator = true },
            { Title = "Align", Items = {
                { Id = "left", Title = "Left", Radio = true, Group = "a", Checked = true },
                { Id = "right", Title = "Right", Radio = true, Group = "a" },
            }},
        }, Vector2.new(120, 45.5))
    )");

    ASSERT_TRUE(f.fake.contextShown);
    const menu::Menu& m = *f.fake.contextShown;
    ASSERT_EQ(m.items.size(), 1u);
    EXPECT_EQ(m.items[0].kind, menu::Kind::Submenu);
    ASSERT_EQ(m.items[0].children.size(), 3u);
    EXPECT_EQ(m.items[0].children[0].id, "cut");
    EXPECT_EQ(m.items[0].children[1].kind, menu::Kind::Separator);
    EXPECT_TRUE(m.items[0].children[2].children[0].radio);
    EXPECT_EQ(f.fake.contextAt, (std::pair{120.f, 45.5f}));
    EXPECT_FALSE(f.fake.menuSet);
}

TEST(WindowContextMenu, WithoutAPointItOpensAtTheMouse) {
    Fixture f;
    f.run("Window:ShowContextMenu({ { Id = 'a', Title = 'A' } })");
    ASSERT_TRUE(f.fake.contextShown);
    EXPECT_EQ(f.fake.contextAt, (std::pair{33.f, 44.f}));
}

TEST(WindowContextMenu, IdsAreIndependentOfTheMenuBar) {
    Fixture f;
    f.run(kRadioMenu);
    EXPECT_NO_THROW(f.run("Window:ShowContextMenu({ { Id = 'small', Title = 'Small' } }, Vector2.new())"));
}

TEST(WindowContextMenu, BadInputIsAScriptError) {
    Fixture f;
    EXPECT_THAT(f.error("Window:ShowContextMenu(5)"), testing::HasSubstr("table"));
    EXPECT_THAT(f.error("Window:ShowContextMenu({ { Title = 'A' } }, Vector2.new())"), testing::HasSubstr("needs an Id"));
    EXPECT_THAT(f.error("Window:ShowContextMenu({ 5 }, Vector2.new())"), testing::HasSubstr("items[1] must be a table"));
    EXPECT_THAT(
        f.error("Window:ShowContextMenu({ { Id = 'a', Title = 'A' }, { Id = 'a', Title = 'B' } }, Vector2.new())"),
        testing::HasSubstr("duplicate")
    );
    EXPECT_THAT(f.error("Window:ShowContextMenu({}, 'x')"), testing::HasSubstr("Vector2 expected"));
    EXPECT_THAT(f.error("Window:ShowContextMenu({}, 0, 0)"), testing::HasSubstr("Vector2 expected"));
    EXPECT_THAT(f.error("Window:ShowContextMenu({}, UDim2.new())"), testing::HasSubstr("Vector2 expected"));
    EXPECT_THAT(f.error("Window:ShowContextMenu({}, Vector2.new(0/0, 0))"), testing::HasSubstr("finite"));
    EXPECT_THAT(f.error("Window:ShowContextMenu({}, Vector2.new(math.huge, 0))"), testing::HasSubstr("finite"));
    EXPECT_FALSE(f.fake.contextShown);
}

TEST(WindowContextMenu, UnsupportedBackendIsAScriptError) {
    Fixture f;
    f.fake.popupsSupported = false;
    EXPECT_THAT(
        f.error("Window:ShowContextMenu({ { Id = 'a', Title = 'A' } }, Vector2.new())"),
        testing::HasSubstr("not supported")
    );
}

TEST(WindowContextMenu, NeedsCapability) {
    Fixture low(luau::Capability::eNone);
    EXPECT_THAT(
        low.error("Window:ShowContextMenu({ { Id = 'a', Title = 'A' } }, Vector2.new())"),
        testing::HasSubstr("Cannot access")
    );
    EXPECT_FALSE(low.fake.contextShown);
}

TEST(WindowContextMenu, ClickAndCloseEventsReachScripts) {
    Fixture f;
    f.run(R"(
        Window.ContextMenuClicked:Connect(function(id, checked)
            print("cc=" .. id .. "," .. tostring(checked))
        end)
        Window.ContextMenuClosed:Connect(function() print("closed") end)
        Window.MenuClicked:Connect(function(id) print("bar=" .. id) end)
    )");

    f.window.notifyContextMenuClicked("cut", false);
    f.window.notifyContextMenuClosed();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("cc=cut,false"));
    EXPECT_THAT(out, testing::HasSubstr("closed"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("bar=")));
    EXPECT_LT(out.find("cc=cut"), out.find("closed"));
}
