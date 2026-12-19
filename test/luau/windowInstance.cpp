#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import menumodel;
import stubWindow;

using namespace std::chrono_literals;
using luau::object::WindowMode;
using luau::object::WindowObject;
using testing::HasSubstr;

namespace {
    struct FakeWindow : testing_support::StubWindow {
        std::string t = "Window";
        int w = 800, h = 600, px = 0, py = 0, minW = 0, minH = 0, fpsCap = 60;
        bool shown = true, sizable = true, onTop = false, text = false,
             relative = false, gone = false;
        float alpha = 1.0f;
        WindowMode m = WindowMode::Windowed;
        std::optional<menu::Menu> menuSet;
        std::vector<std::string> calls;

        void live() const {
            if (gone)
                throw std::runtime_error("window has been closed");
        }

        std::string title() const override { live(); return t; }
        void setTitle(const std::string& v) override { live(); t = v; calls.push_back("title"); }
        std::pair<int, int> size() const override { live(); return {w, h}; }
        void setSize(int a, int b) override { live(); w = a; h = b; calls.push_back("size"); }
        std::pair<int, int> position() const override { return {px, py}; }
        void setPosition(int a, int b) override { px = a; py = b; }
        bool resizable() const override { return sizable; }
        void setResizable(bool v) override { sizable = v; }
        WindowMode mode() const override { return m; }
        void setMode(WindowMode v) override { m = v; calls.push_back("mode"); }
        bool visible() const override { return shown; }
        void setVisible(bool v) override { shown = v; calls.push_back("visible"); }
        int fpsLimit() const override { return fpsCap; }
        void setFpsLimit(int v) override { fpsCap = v; }
        bool vsyncOn = true;
        bool vsync() const override { return vsyncOn; }
        void setVSync(bool v) override { vsyncOn = v; }
        bool textInput() const override { return text; }
        void setTextInput(bool v) override { text = v; }
        bool relativeMouse() const override { return relative; }
        void setRelativeMouse(bool v) override { relative = v; }
        bool closed() const override { return gone; }
        bool alwaysOnTop() const override { return onTop; }
        void setAlwaysOnTop(bool v) override { onTop = v; }
        float opacity() const override { return alpha; }
        void setOpacity(float v) override { alpha = v; }
        std::pair<int, int> minSize() const override { return {minW, minH}; }
        void setMinSize(int a, int b) override { minW = a; minH = b; calls.push_back("minsize"); }
        void maximize() override { calls.push_back("maximize"); }
        bool rejectMenu = false;
        void setMenu(const menu::Menu& v) override {
            if (rejectMenu)
                throw std::runtime_error("menus are not supported");
            menuSet = v;
        }
        void clearMenu() override { menuSet.reset(); }
        void updateMenuItem(
            const std::string& id,
            const std::optional<std::string>&,
            const std::optional<bool>&,
            const std::optional<bool>& checked
        ) override {
            if (menu::Item* item = menuSet ? menu::find(*menuSet, id) : nullptr)
                item->checked = checked.value_or(item->checked);
        }
        std::optional<menu::Menu> menu() const override { return menuSet; }
    };

    struct Spawned {
        FakeWindow fake;
        WindowObject object;
        int closes = 0;
        explicit Spawned(const WindowObject::Spec& s)
            : object(fake) {
            fake.t = s.title;
            fake.w = s.width;
            fake.h = s.height;
            fake.shown = s.visible;
            object.setOnClose([this] { closes++; });
            object.setCloseTimeout(50ms);
        }
    };

    struct Fixture {
        std::list<Spawned> spawned;
        bool rejectMenus = false;
        luau::Host host;
        std::optional<luau::State> main;
        std::optional<luau::Environment> holder;

        explicit Fixture(luau::Capability caps = luau::kDefaultCapabilities) {
            host.windowFactory = [this](const WindowObject::Spec& s) -> auto& {
                Spawned& made = spawned.emplace_back(s);
                made.fake.rejectMenu = rejectMenus;
                return made.object;
            };
            main.emplace(caps);
            luau::setHost(**main, &host);
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::registerInstanceLibrary(**main);
            luau::sandbox(*main);
            holder.emplace(*main);
            luau::sandbox(*holder);
        }

        ~Fixture() {
            holder.reset();
            main.reset();
            luau::TaskScheduler::getInstance().drain();
        }

        // 전역을 나누는 새 스레드에서 실행
        std::string run(const std::string& src) {
            lua_State* th = lua_newthread(**holder);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(th, src);
            } catch (...) {
                lua_pop(**holder, 1);
                testing::internal::GetCapturedStdout();
                throw;
            }
            lua_pop(**holder, 1);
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

        static std::string pump() {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + 10000ms;
            while (s.hasPending() && std::chrono::steady_clock::now() < end)
                s.drain();
            return testing::internal::GetCapturedStdout();
        }

        void collect() {
            lua_gc(**main, LUA_GCCOLLECT, 0);
            pump();
        }

        Spawned& at(std::size_t n) { return *std::next(spawned.begin(), n); }
    };
}

TEST(WindowInstance, IsAnInstance) {
    Fixture f;
    std::string out = f.run(R"(
        win = Instance.new("Window")
        print(win.ClassName, win.Name, tostring(win), typeof(win))
        print(win:IsA("Window"), win:IsA("Instance"), win:IsA("GuiObject"))
        print(win.Parent, #win:GetChildren())
        win.Name = "Main"
        print(win.Name, win:GetFullName())
    )");
    EXPECT_THAT(out, HasSubstr("Window\tWindow\tWindow\tInstance"));
    EXPECT_THAT(out, HasSubstr("true\ttrue\tfalse"));
    EXPECT_THAT(out, HasSubstr("nil\t0"));
    EXPECT_THAT(out, HasSubstr("Main\tMain"));
}

TEST(WindowInstance, ParentIsAlwaysNil) {
    Fixture f;
    f.run("win = Instance.new('Window') gui = Instance.new('ScreenGui')");
    EXPECT_NO_THROW(f.run("win.Parent = nil"));
    EXPECT_THAT(f.error("win.Parent = gui"), HasSubstr("parented to nil"));
    EXPECT_THAT(
        f.error("win.Parent = Instance.new('Window')"),
        HasSubstr("parented to nil")
    );
    EXPECT_THAT(f.error("win.ClassName = 'x'"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("win.Destroy = 1"), HasSubstr("method"));
    EXPECT_THAT(f.error("win.Close = 1"), HasSubstr("method"));
    EXPECT_THAT(f.error("win.Closed = 1"), HasSubstr("event"));
    EXPECT_THAT(f.error("win.ChildAdded = 1"), HasSubstr("event"));
    EXPECT_THAT(f.error("print(win.Nope)"), HasSubstr("not a valid member of Window"));
    EXPECT_THAT(f.error("win.Nope = 1"), HasSubstr("not a valid member of Window"));
}

TEST(WindowInstance, WindowMembersWorkThroughTheInstance) {
    Fixture f;
    std::string out = f.run(R"(
        win = Instance.new("Window", { Name = "Main", Resizable = false, Opacity = 0.5 })
        win:Maximize()
        print(win.Name, win.Resizable, win.Opacity, win.IsClosed)
    )");
    EXPECT_THAT(out, HasSubstr("Main\tfalse\t0.5\tfalse"));
    EXPECT_FALSE(f.at(0).fake.sizable);
    EXPECT_THAT(f.at(0).fake.calls, testing::Contains("maximize"));
    EXPECT_THAT(f.at(0).fake.calls, testing::Not(testing::Contains("title")));
    EXPECT_THAT(f.at(0).fake.calls, testing::Not(testing::Contains("size")));
    EXPECT_THAT(
        f.error("win.Maximize(Instance.new('Frame'))"), HasSubstr("expected")
    );
}

TEST(WindowInstance, BadPropertiesCloseTheNewWindow) {
    Fixture f;
    EXPECT_THAT(f.error("Instance.new('Window', { Nope = 1 })"), HasSubstr("not a valid member"));
    EXPECT_THAT(f.error("Instance.new('Window', { IsClosed = true })"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("Instance.new('Window', { Opacity = 2 })"), HasSubstr("Opacity"));
    EXPECT_THAT(f.error("Instance.new('Window', { Parent = Instance.new('ScreenGui') })"), HasSubstr("parented to nil"));
    EXPECT_THAT(f.error("Instance.new('Window', { Close = 1 })"), HasSubstr("method"));
    ASSERT_EQ(f.spawned.size(), 5u);
    for (Spawned& s : f.spawned) {
        EXPECT_EQ(s.closes, 1);
        EXPECT_TRUE(s.object.guiClosed());
    }
}

TEST(WindowInstance, OnlyScreenGuiCanBeAChild) {
    Fixture f;
    std::string out = f.run(R"(
        win = Instance.new("Window")
        win.ChildAdded:Connect(function(c) print("added", c.Name) end)
        win.ChildRemoved:Connect(function(c) print("removed", c.Name) end)
        gui = Instance.new("ScreenGui", { Name = "Hud", Parent = win })
        frame = Instance.new("Frame", { Parent = gui })
        print(rawequal(gui.Parent, win), rawequal(win:FindFirstChild("Hud"), gui))
        print(#win:GetChildren(), frame:GetFullName(), frame:IsDescendantOf(win))
    )");
    EXPECT_THAT(out, HasSubstr("true\ttrue"));
    EXPECT_THAT(out, HasSubstr("1\tWindow.Hud.Frame\ttrue"));
    EXPECT_THAT(f.error("Instance.new('Frame').Parent = win"), HasSubstr("only a ScreenGui"));
    EXPECT_THAT(f.error("Instance.new('UICorner').Parent = win"), HasSubstr("only a ScreenGui"));
    f.run("gui.Parent = nil");
    std::string events = f.pump();
    EXPECT_THAT(events, HasSubstr("added\tHud"));
    EXPECT_THAT(events, HasSubstr("removed\tHud"));
}

TEST(WindowInstance, DestroyClosesWithoutAskingAndFiresClosedThenDestroying) {
    Fixture f;
    f.run(R"(
        win = Instance.new("Window")
        gui = Instance.new("ScreenGui", { Parent = win })
        win:BindOnClose(function() print("asked") return false end)
        win.Closed:Connect(function() print("closed") end)
        win.Destroying:Connect(function() print("destroying") end)
        gui.Destroying:Connect(function() print("gui gone") end)
        win:Destroy()
        win:Destroy()
    )");
    std::string out = f.pump();
    EXPECT_THAT(out, testing::Not(HasSubstr("asked")));
    EXPECT_THAT(out, testing::ContainsRegex("closed(.|\n)*destroying(.|\n)*gui gone"));
    EXPECT_EQ(f.at(0).closes, 1);
    EXPECT_THAT(f.run("print(win.IsClosed)"), HasSubstr("true"));
    EXPECT_THAT(f.error("print(gui.Parent)"), HasSubstr("destroyed"));
}

TEST(WindowInstance, ClosedWindowKeepsTheWindowRules) {
    Fixture f;
    f.run("win = Instance.new('Window') win:Close()");
    f.at(0).fake.gone = true;
    EXPECT_THAT(f.run("print(win.IsClosed, win.Name, win.ClassName)"), HasSubstr("true\tWindow\tWindow"));
    EXPECT_THAT(f.error("print(win.Title)"), HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("win:GetChildren()"), HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("win.Name = 'x'"), HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("win:Clone()"), HasSubstr("window has been closed"));
    EXPECT_THAT(
        f.error("Instance.new('ScreenGui').Parent = win"), HasSubstr("closed")
    );
    EXPECT_NO_THROW(f.run("win:Close() win:Destroy()"));
}

TEST(WindowInstance, ClosedWindowRejectsEventsAndCloseHandler) {
    Fixture f;
    f.run(R"(
        win = Instance.new("Window")
        resized = win.Resized
        bind = win.BindOnClose
        win:Close()
    )");
    f.pump();

    EXPECT_THAT(f.error("win.Resized:Connect(function() end)"), HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("win.Closed:Wait()"), HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("win:BindOnClose(function() end)"), HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("win.Resizable = false"), HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("resized:Connect(function() end)"), HasSubstr("no longer valid"));
    EXPECT_THAT(f.error("bind(win, function() end)"), HasSubstr("window has been closed"));
    EXPECT_FALSE(f.at(0).object.closeHandlerBound());
    EXPECT_THAT(f.run("print(win.IsClosed)"), HasSubstr("true"));
    EXPECT_NO_THROW(f.run("win:Close() win:Destroy()"));
}

TEST(WindowInstance, ChangedFiresOnlyForScriptWrites) {
    Fixture f;
    f.run(R"(
        win = Instance.new("Window")
        win.Changed:Connect(function(p) print("changed", p) end)
        win.Title = "New"
        win.Title = "New"
        win.Size = Vector2.new(640, 480)
        win.Name = "Main"
    )");
    f.at(0).fake.w = 100;
    f.at(0).object.notifyResized(100, 600);
    std::string out = f.pump();
    EXPECT_THAT(out, HasSubstr("changed\tTitle"));
    EXPECT_THAT(out, HasSubstr("changed\tSize"));
    EXPECT_THAT(out, HasSubstr("changed\tName"));
    for (const char* line : {"changed\tTitle", "changed\tSize"}) {
        std::size_t n = 0;
        for (std::size_t p = out.find(line); p != std::string::npos;
             p = out.find(line, p + 1))
            n++;
        EXPECT_EQ(n, 1u) << line;
    }
}

TEST(WindowInstance, OpenWindowSurvivesLosingAllHandles) {
    Fixture f;
    f.run(R"(
        do
            local win = Instance.new("Window")
            win.Changed:Connect(function(p) print("changed", p) end)
            gui = Instance.new("ScreenGui", { Parent = win })
        end
    )");
    f.collect();
    f.collect();
    EXPECT_FALSE(f.at(0).object.guiClosed());
    EXPECT_THAT(
        f.run("print(gui.Parent.ClassName, rawequal(gui.Parent, gui.Parent))"),
        HasSubstr("Window\ttrue")
    );
    f.run("gui.Parent.Title = 'again'");
    EXPECT_THAT(f.pump(), HasSubstr("changed\tTitle"));
}

TEST(WindowInstance, ClosingTheStateLeavesWindowsOpen) {
    Fixture f;
    f.run("win = Instance.new('Window')");
    f.holder.reset();
    f.main.reset();
    f.pump();
    EXPECT_EQ(f.at(0).closes, 0);
    EXPECT_FALSE(f.at(0).object.guiClosed());
}

TEST(WindowInstance, NewNeedsWindowCapabilityBesidesInstance) {
    Fixture f(luau::kDefaultCapabilities & ~luau::Capability::eWindow);

    EXPECT_THAT(
        f.error("Instance.new('Window')"),
        HasSubstr("permission: \"window\"")
    );
    EXPECT_TRUE(f.spawned.empty());
    EXPECT_EQ(f.error("Instance.new('Frame')"), "");
}

TEST(WindowInstance, DestroyAndCloneNeedWindowCapabilityBesidesInstance) {
    Fixture f;
    f.run("win = Instance.new('Window') gui = Instance.new('ScreenGui')");

    f.holder->envData->capabilities =
        luau::kDefaultCapabilities & ~luau::Capability::eWindow;
    EXPECT_THAT(f.error("win:Destroy()"), HasSubstr("permission: \"window\""));
    EXPECT_THAT(f.error("win:Clone()"), HasSubstr("permission: \"window\""));
    EXPECT_EQ(f.spawned.size(), 1u);
    EXPECT_EQ(f.at(0).closes, 0);
    EXPECT_EQ(f.error("gui:Destroy()"), "");

    f.holder->envData->capabilities = luau::kDefaultCapabilities;
    EXPECT_EQ(f.error("win:Destroy()"), "");
}

TEST(WindowInstance, CloneCopiesPropertiesAndDescendants) {
    Fixture f;
    std::string out = f.run(R"(
        win = Instance.new("Window", {
            Name = "Main", Title = "T", Size = Vector2.new(640, 480), Visible = false,
            MinSize = Vector2.new(320, 200), Position = Vector2.new(5, 6),
            Resizable = false, AlwaysOnTop = true, Opacity = 0.75, FpsLimit = 30,
            VSync = false,
            TextInputEnabled = true, Mode = Enum.WindowMode.Borderless,
        })
        gui = Instance.new("ScreenGui", { Name = "Hud", Parent = win })
        Instance.new("Frame", { Name = "Box", Parent = gui })
        copy = win:Clone()
        print(copy.Name, rawequal(copy, win))
    )");
    ASSERT_EQ(f.spawned.size(), 2u);
    FakeWindow& c = f.at(1).fake;
    EXPECT_EQ(c.t, "T");
    EXPECT_EQ(c.w, 640);
    EXPECT_EQ(c.h, 480);
    EXPECT_FALSE(c.shown);
    EXPECT_THAT(c.calls, testing::Not(testing::Contains("visible")));
    EXPECT_EQ(c.minW, 320);
    EXPECT_EQ(c.px, 5);
    EXPECT_FALSE(c.sizable);
    EXPECT_TRUE(c.onTop);
    EXPECT_FLOAT_EQ(c.alpha, 0.75f);
    EXPECT_EQ(c.fpsCap, 30);
    EXPECT_FALSE(c.vsyncOn);
    EXPECT_TRUE(c.text);
    EXPECT_EQ(c.m, WindowMode::Borderless);
    EXPECT_EQ(c.calls.back(), "mode");
    EXPECT_THAT(
        f.run("print(copy.Name, copy:FindFirstChild('Box', true):GetFullName())"),
        HasSubstr("Main\tMain.Hud.Box")
    );
    EXPECT_EQ(f.at(1).object.gui().tree.size(), 2u);
    EXPECT_EQ(f.at(0).object.gui().tree.size(), 2u);
}

TEST(WindowInstance, CloneCopiesMenuButNotConnectionsOrHandler) {
    Fixture f;
    f.run(R"(
        win = Instance.new("Window")
        gui = Instance.new("ScreenGui", { Parent = win })
        win.Changed:Connect(function(p) print("changed", p) end)
        win.Resized:Connect(function(w, h) print("resized", w, h) end)
        gui.Changed:Connect(function(p) print("gui", p) end)
        win:BindOnClose(function() print("asked") return false end)
        win:SetMenu({ { Title = "File", Items = { { Id = "x", Title = "X", Check = true } } } })
        win:SetMenuItem("x", { Checked = true })
    )");
    f.pump();
    f.run("copy = win:Clone()");
    EXPECT_EQ(f.pump(), "");

    ASSERT_EQ(f.spawned.size(), 2u);
    ASSERT_TRUE(f.at(1).fake.menuSet);
    EXPECT_TRUE(menu::find(*f.at(1).fake.menuSet, "x")->checked);
    EXPECT_FALSE(f.at(1).object.closeHandlerBound());

    f.run("copy.Name = 'C' copy:GetChildren()[1].Name = 'G'");
    f.at(1).object.notifyResized(1, 2);
    EXPECT_EQ(f.pump(), "");

    testing::internal::CaptureStdout();
    f.at(1).object.requestClose();
    EXPECT_THAT(
        testing::internal::GetCapturedStdout(), testing::Not(HasSubstr("asked"))
    );
    f.pump();
    EXPECT_EQ(f.at(1).closes, 1);
    EXPECT_TRUE(f.at(0).object.closeHandlerBound());
}

TEST(WindowInstance, FailedCloneLeavesNoWindow) {
    Fixture f;
    f.run(R"(
        win = Instance.new("Window")
        win.Closed:Connect(function() print("closed") end)
        win:SetMenu({ { Title = "File", Items = { { Id = "x", Title = "X" } } } })
    )");
    f.rejectMenus = true;
    EXPECT_THAT(f.error("win:Clone()"), HasSubstr("not supported"));
    ASSERT_EQ(f.spawned.size(), 2u);
    EXPECT_EQ(f.at(1).closes, 1);
    EXPECT_EQ(f.at(0).closes, 0);
    EXPECT_EQ(f.pump(), "");
}

TEST(WindowInstance, WithoutInstanceCapabilityCannotCreate) {
    Fixture f(luau::Capability::eNone);
    EXPECT_THAT(f.error("Instance.new('Window')"), HasSubstr("permission: \"instance\""));
    EXPECT_TRUE(f.spawned.empty());
}

TEST(InstanceClone, DoesNotCopyConnections) {
    Fixture f;
    f.run(R"(
        frame = Instance.new("Frame")
        label = Instance.new("TextLabel", { Parent = frame })
        frame.Changed:Connect(function(p) print("frame", p) end)
        label.Changed:Connect(function(p) print("label", p) end)
        copy = frame:Clone()
    )");
    f.pump();
    f.run("copy.Name = 'A' copy:GetChildren()[1].Name = 'L'");
    EXPECT_EQ(f.pump(), "");
    f.run("frame.Name = 'X'");
    EXPECT_THAT(f.pump(), HasSubstr("frame\tName"));
}

TEST(WindowInstance, CloseReleasesWindowConnectionsAfterClosedRuns) {
    for (const char* close : {"win:Close()", "win:Destroy()"}) {
        Fixture f;
        f.run(R"(
            win = Instance.new("Window")
            win.Resized:Connect(function() print("resized") end)
            win.Closed:Connect(function() print("closed") end)
        )");
        f.at(0).object.notifyResized(1, 2);
        f.run(close);
        std::string out = f.pump();
        EXPECT_THAT(out, HasSubstr("resized"));
        EXPECT_THAT(out, HasSubstr("closed"));

        f.at(0).object.notifyResized(3, 4);
        EXPECT_EQ(f.pump(), "");
    }
}

TEST(WindowInstance, CloseReleasesTheCloseHandler) {
    Fixture f;
    f.run("win = Instance.new('Window') win:BindOnClose(function() end)");
    ASSERT_TRUE(f.at(0).object.closeHandlerBound());
    f.run("win:Close()");
    f.pump();
    EXPECT_EQ(f.at(0).closes, 1);
    EXPECT_FALSE(f.at(0).object.closeHandlerBound());
}

TEST(WindowInstance, CloseInsideTheCloseHandlerStillWorks) {
    Fixture f;
    f.run(R"(
        win = Instance.new("Window")
        win.Closed:Connect(function() print("closed") end)
        win:BindOnClose(function()
            print("in")
            win:Close()
            print("after")
            return false
        end)
    )");
    testing::internal::CaptureStdout();
    f.at(0).object.requestClose();
    std::string out = testing::internal::GetCapturedStdout() + f.pump();
    EXPECT_THAT(out, testing::ContainsRegex("in(.|\n)*after(.|\n)*closed"));
    EXPECT_EQ(f.at(0).closes, 1);
    EXPECT_FALSE(f.at(0).object.closeHandlerBound());
}

TEST(WindowInstance, AdoptingAClosedWindowGivesAClosedInstance) {
    Fixture f;
    FakeWindow fake;
    WindowObject closed(fake);
    closed.requestClose(true);

    luau::object::pushWindowInstance(**f.holder, closed);
    lua_setglobal(**f.holder, "Late");
    EXPECT_THAT(f.run("print(Late.IsClosed)"), HasSubstr("true"));
    EXPECT_THAT(f.error("Late:GetChildren()"), HasSubstr("window has been closed"));
    EXPECT_THAT(
        f.error("Instance.new('ScreenGui').Parent = Late"), HasSubstr("closed")
    );

    lua_pushnil(**f.holder);
    lua_setglobal(**f.holder, "Late");
    f.collect();
    f.collect();
    EXPECT_EQ(luau::object::instanceCountForTest(**f.main), 0u);
    f.holder.reset();
    f.main.reset();
}

TEST(WindowInstance, CloneOfAZeroSizedWindowUsesTheDefaultSize) {
    Fixture f;
    f.run("win = Instance.new('Window', { Size = Vector2.new(300, 200) })");
    f.at(0).fake.w = 0;
    f.at(0).fake.h = 0;
    EXPECT_NO_THROW(f.run("copy = win:Clone()"));
    ASSERT_EQ(f.spawned.size(), 2u);
    EXPECT_EQ(f.at(1).fake.w, 800);
    EXPECT_EQ(f.at(1).fake.h, 600);
}
