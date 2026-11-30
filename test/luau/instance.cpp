#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import menumodel;
import ui;

using namespace std::chrono_literals;
using luau::object::LuauWindow;
using luau::object::WindowObject;
using testing::HasSubstr;

namespace {
    struct StubWindow : LuauWindow {
        std::string title() const override { return "Window"; }
        void setTitle(const std::string&) override {}
        std::pair<int, int> size() const override { return {800, 600}; }
        void setSize(int, int) override {}
        std::pair<int, int> pixelSize() const override { return {1600, 1200}; }
        std::pair<int, int> position() const override { return {0, 0}; }
        void setPosition(int, int) override {}
        bool resizable() const override { return true; }
        void setResizable(bool) override {}
        std::string mode() const override { return "Windowed"; }
        void setMode(const std::string&) override {}
        bool visible() const override { return true; }
        void setVisible(bool) override {}
        bool minimized() const override { return false; }
        bool focused() const override { return true; }
        void maximize() override {}
        void restore() override {}
        void minimize() override {}
        void focus() override {}
        int fpsLimit() const override { return 60; }
        void setFpsLimit(int) override {}
        bool keyDown(const std::string&) const override { return false; }
        bool mouseButtonDown(const std::string&) const override { return false; }
        std::pair<float, float> mousePosition() const override { return {0, 0}; }
        bool mouseInside() const override { return true; }
        float menuBarHeight() const override { return 0; }
        std::string menuBarKind() const override { return "None"; }
        void setMenu(const menu::Menu&) override {}
        void clearMenu() override {}
        void updateMenuItem(
            const std::string&,
            const std::optional<std::string>&,
            const std::optional<bool>&,
            const std::optional<bool>&
        ) override {}
        bool textInput() const override { return false; }
        void setTextInput(bool) override {}
        bool relativeMouse() const override { return false; }
        void setRelativeMouse(bool) override {}
        bool cursorVisible() const override { return true; }
        void setCursorVisible(bool) override {}
        bool closed() const override { return false; }
        bool maximized() const override { return false; }
        float pixelDensity() const override { return 2.0f; }
        int displayId() const override { return 1; }
        bool alwaysOnTop() const override { return false; }
        void setAlwaysOnTop(bool) override {}
        float opacity() const override { return 1.0f; }
        void setOpacity(float) override {}
        std::pair<int, int> minSize() const override { return {0, 0}; }
        void setMinSize(int, int) override {}
        std::optional<menu::Item> menuItem(const std::string&) const override {
            return std::nullopt;
        }
        std::vector<luau::object::TouchPoint> touches() const override {
            return {};
        }
        void showContextMenu(const menu::Menu&, float, float) override {}
    };

    struct Fixture {
        StubWindow stub;
        WindowObject window{stub};
        std::optional<luau::State> main;
        std::optional<luau::Environment> holder;

        explicit Fixture(luau::SecurityType level = luau::SecurityType::eDefault) {
            main.emplace(level);
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::registerInstanceLibrary(**main);
            luau::registerObject(**main, window.info());
            luau::sandbox(*main);
            holder.emplace(*main);
            luau::sandbox(*holder);
        }

        ~Fixture() {
            holder.reset();
            main.reset();
            luau::TaskScheduler::getInstance().drain();
        }

        // 전역을 나누는 새 스레드에서 실행: 오류 난 스레드는 다시 못 씀
        static std::string runIn(lua_State* env, const std::string& src) {
            lua_State* th = lua_newthread(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(th, src);
            } catch (...) {
                lua_pop(env, 1);
                testing::internal::GetCapturedStdout();
                throw;
            }
            lua_pop(env, 1);
            return testing::internal::GetCapturedStdout();
        }

        std::string run(const std::string& src) { return runIn(**holder, src); }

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
            auto end = std::chrono::steady_clock::now() + 2000ms;
            while (s.hasPending() && std::chrono::steady_clock::now() < end)
                s.drain();
            return testing::internal::GetCapturedStdout();
        }

        void collect() {
            lua_gc(**main, LUA_GCCOLLECT, 0);
            pump();
        }

        std::size_t count() const {
            return luau::object::instanceCountForTest(**main);
        }

        ui::Tree& tree() { return window.gui().tree; }

        void layout() { tree().layout({800.0f, 600.0f}, nullptr); }
    };

    constexpr const char* kSample = R"(
        gui = Instance.new("ScreenGui")
        gui.Parent = Window
        panel = Instance.new("Frame")
        panel.Name = "Panel"
        panel.Size = UDim2.new(0, 240, 0, 120)
        panel.Position = UDim2.new(0.5, 0, 0.5, 0)
        panel.AnchorPoint = Vector2.new(0.5, 0.5)
        panel.Parent = gui
        button = Instance.new("TextButton")
        button.Name = "Button"
        button.Size = UDim2.fromOffset(100, 40)
        button.Position = UDim2.fromOffset(10, 10)
        button.Parent = panel
    )";
}

TEST(UiValues, UDimAndUDim2) {
    Fixture f;
    std::string out = f.run(R"(
        local a = UDim2.new(0.5, 10, 1, -20)
        print(a.X.Scale, a.X.Offset, a.Y.Scale, a.Y.Offset, a.Width.Offset)
        print(tostring(a))
        local b = UDim2.fromScale(0.25, 0.5) + UDim2.fromOffset(4, 8)
        print(tostring(b), b == UDim2.new(0.25, 4, 0.5, 8), b == a)
        print(tostring(UDim.new(1, 2) - UDim.new(0.5, 1)), typeof(UDim.new()))
        print(tostring(UDim2.new(UDim.new(1, 0), UDim.new(0, 5))))
    )");
    EXPECT_THAT(out, HasSubstr("0.5\t10\t1\t-20\t10"));
    EXPECT_THAT(out, HasSubstr("{0.5, 10}, {1, -20}"));
    EXPECT_THAT(out, HasSubstr("{0.25, 4}, {0.5, 8}\ttrue\tfalse"));
    EXPECT_THAT(out, HasSubstr("0.5, 1\tUDim"));
    EXPECT_THAT(out, HasSubstr("{1, 0}, {0, 5}"));
}

TEST(UiValues, Vector2) {
    Fixture f;
    std::string out = f.run(R"(
        local v = Vector2.new(3, 4)
        print(v.X, v.Y, v.Magnitude)
        print(tostring(v + Vector2.new(1, 1)), tostring(v * 2), tostring(2 * v))
        print(tostring(v / Vector2.new(3, 2)), tostring(-v), v == Vector2.new(3, 4))
    )");
    EXPECT_THAT(out, HasSubstr("3\t4\t5"));
    EXPECT_THAT(out, HasSubstr("4, 5\t6, 8\t6, 8"));
    EXPECT_THAT(out, HasSubstr("1, 2\t-3, -4\ttrue"));
}

TEST(UiValues, Color3) {
    Fixture f;
    std::string out = f.run(R"(
        local c = Color3.fromRGB(255, 0, 51)
        print(c.R, c.G, c.B)
        local h = Color3.fromHex("#00FF00")
        print(h.R, h.G, h.B, Color3.fromHex("f00") == Color3.new(1, 0, 0))
        local hsv = Color3.fromHSV(2 / 3, 1, 1)
        print(math.floor(hsv.B * 100 + 0.5), math.floor(hsv.R * 100 + 0.5))
        print(tostring(Color3.new(0, 0, 0):Lerp(Color3.new(1, 1, 1), 0.5)))
    )");
    EXPECT_THAT(out, HasSubstr("1\t0\t0.2"));
    EXPECT_THAT(out, HasSubstr("0\t1\t0\ttrue"));
    EXPECT_THAT(out, HasSubstr("100\t0"));
    EXPECT_THAT(out, HasSubstr("0.5, 0.5, 0.5"));
}

TEST(UiValues, ImmutableAndCheckedErrors) {
    Fixture f;
    EXPECT_THAT(f.error("UDim2.new().X = UDim.new()"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("print(Vector2.new().Z)"), HasSubstr("not a valid member of Vector2"));
    EXPECT_THAT(f.error("Color3.fromHex('#12345')"), HasSubstr("invalid hex"));
    EXPECT_THAT(f.error("Color3.fromHex('zzzzzz')"), HasSubstr("invalid hex"));
    EXPECT_THAT(f.error("local x = UDim.new() + Vector2.new()"), HasSubstr("UDim"));
}

TEST(Instance, NewSetsDefaults) {
    Fixture f;
    std::string out = f.run(R"(
        local fr = Instance.new("Frame")
        print(fr.Name, fr.ClassName, tostring(fr), typeof(fr), fr.Parent)
        print(tostring(fr.Size), fr.Visible, fr.ZIndex, fr.BackgroundTransparency)
        local t = Instance.new("TextButton")
        print(t.Text, t.TextSize, t.TextXAlignment, t.TextYAlignment)
        print(tostring(Instance.new("UICorner").CornerRadius))
    )");
    EXPECT_THAT(out, HasSubstr("Frame\tFrame\tFrame\tInstance\tnil"));
    EXPECT_THAT(out, HasSubstr("{0, 100}, {0, 100}\ttrue\t1\t0"));
    EXPECT_THAT(out, HasSubstr("Button\t14\tCenter\tCenter"));
    EXPECT_THAT(out, HasSubstr("0, 8"));
}

TEST(Instance, UnknownClassFails) {
    Fixture f;
    EXPECT_THAT(f.error("Instance.new('Part')"), HasSubstr("Unable to create an Instance of type \"Part\""));
    EXPECT_THAT(f.error("Instance.new()"), HasSubstr("string expected"));
    EXPECT_EQ(f.count(), 0u);
}

TEST(Instance, HierarchyQueries) {
    Fixture f;
    f.run(kSample);
    std::string out = f.run(R"(
        local kids = panel:GetChildren()
        print(#kids, rawequal(kids[1], button))
        print(rawequal(gui:FindFirstChild("Panel"), panel), gui:FindFirstChild("Button"))
        print(rawequal(gui:FindFirstChild("Button", true), button))
        print(button:GetFullName(), rawequal(button.Parent, panel))
        print(button:IsA("GuiObject"), button:IsA("GuiButton"), panel:IsA("GuiButton"))
        print(gui:IsA("LayerCollector"), gui:IsA("Instance"), gui:IsA("Frame"))
        print(button:IsDescendantOf(gui), gui:IsDescendantOf(button))
        print(button:IsDescendantOf(Window), gui.Parent == Window)
    )");
    EXPECT_THAT(out, HasSubstr("1\ttrue"));
    EXPECT_THAT(out, HasSubstr("true\tnil"));
    EXPECT_THAT(out, HasSubstr("ScreenGui.Panel.Button\ttrue"));
    EXPECT_THAT(out, HasSubstr(": true\ttrue\tfalse\n"));
    EXPECT_THAT(out, HasSubstr(": true\tfalse\n"));
    EXPECT_THAT(out, HasSubstr(": true\ttrue\n"));
}

TEST(Instance, PropertiesReachTheWindowTree) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        panel.BackgroundColor3 = Color3.fromRGB(51, 102, 255)
        panel.ZIndex = 3
        Instance.new("UICorner", panel).CornerRadius = UDim.new(0, 12)
        button.Text = "Click"
        button.TextXAlignment = "Left"
    )");

    ASSERT_EQ(f.tree().roots().size(), 1u);
    ui::NodeId root = f.tree().roots()[0];
    ASSERT_EQ(f.tree().children(root).size(), 1u);
    ui::NodeId panel = f.tree().children(root)[0];
    const ui::Node& p = f.tree().node(panel);
    EXPECT_EQ(p.size, (ui::UDim2{{0, 240}, {0, 120}}));
    EXPECT_FLOAT_EQ(p.backgroundColor.b, 1.0f);
    EXPECT_EQ(p.zIndex, 3);
    EXPECT_EQ(p.cornerRadius, (ui::UDim{0, 12}));

    ui::NodeId button = f.tree().children(panel)[0];
    EXPECT_EQ(f.tree().kind(button), ui::Kind::Button);
    EXPECT_EQ(f.tree().node(button).text, "Click");
    EXPECT_EQ(f.tree().node(button).textAlignX, ui::AlignX::Left);

    f.run("panel:FindFirstChild('UICorner'):Destroy()");
    EXPECT_EQ(f.tree().node(panel).cornerRadius, (ui::UDim{}));
}

TEST(Instance, AbsoluteValuesComeFromLastLayout) {
    Fixture f;
    f.run(kSample);
    f.layout();
    std::string out = f.run(R"(
        print(tostring(panel.AbsolutePosition), tostring(panel.AbsoluteSize))
        print(tostring(button.AbsolutePosition))
    )");
    EXPECT_THAT(out, HasSubstr("280, 240\t240, 120"));
    EXPECT_THAT(out, HasSubstr("290, 250"));
}

TEST(Instance, ParentRulesFail) {
    Fixture f;
    f.run(kSample);
    EXPECT_THAT(f.error("Instance.new('Frame').Parent = Window"), HasSubstr("only a ScreenGui"));
    EXPECT_THAT(f.error("Instance.new('ScreenGui').Parent = panel"), HasSubstr("Window or nil"));
    EXPECT_THAT(f.error("panel.Parent = button"), HasSubstr("circular reference"));
    EXPECT_THAT(f.error("panel.Parent = panel"), HasSubstr("circular reference"));
    EXPECT_THAT(f.error("Instance.new('Frame').Parent = Instance.new('UICorner')"), HasSubstr("cannot have children"));
    EXPECT_THAT(f.error("panel.Parent = 5"), HasSubstr("Parent must be"));
    EXPECT_THAT(f.error("local d = Instance.new('Frame') d:Destroy() Instance.new('Frame').Parent = d"), HasSubstr("destroyed"));
    std::string out = f.run("print(rawequal(panel.Parent, gui), #gui:GetChildren())");
    EXPECT_THAT(out, HasSubstr("true\t1"));
}

TEST(Instance, ReadOnlyAndUnknownMembersFail) {
    Fixture f;
    f.run(kSample);
    EXPECT_THAT(f.error("panel.AbsoluteSize = Vector2.new()"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("panel.ClassName = 'X'"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("panel.Destroy = nil"), HasSubstr("cannot assign to method"));
    EXPECT_THAT(f.error("button.MouseButton1Click = nil"), HasSubstr("cannot assign to event"));
    EXPECT_THAT(f.error("print(panel.Text)"), HasSubstr("not a valid member of Frame"));
    EXPECT_THAT(f.error("print(panel.MouseButton1Click)"), HasSubstr("not a valid member of Frame"));
    EXPECT_THAT(f.error("panel.Size = 5"), HasSubstr("UDim2"));
    EXPECT_THAT(f.error("panel.Visible = 1"), HasSubstr("boolean"));
    EXPECT_THAT(f.error("panel.ZIndex = 1.5"), HasSubstr("integer"));
    EXPECT_THAT(f.error("button.TextXAlignment = 'Middle'"), HasSubstr("TextXAlignment"));
    EXPECT_THAT(f.error("button.TextSize = -1"), HasSubstr("TextSize"));
}

TEST(Instance, EventsFireDeferred) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        gui.ChildAdded:Connect(function(c) print("added", c.Name) end)
        panel.ChildRemoved:Connect(function(c) print("removed", c.Name) end)
        panel.Changed:Connect(function(p) print("changed", p) end)
        local x = Instance.new("Frame")
        x.Name = "X"
        x.Parent = gui
        button.Parent = nil
        panel.Visible = false
        panel.Visible = false
        panel.Name = "Renamed"
    )");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("added\tX"));
    EXPECT_THAT(out, HasSubstr("removed\tButton"));
    EXPECT_THAT(out, HasSubstr("changed\tVisible"));
    EXPECT_THAT(out, HasSubstr("changed\tName"));
    EXPECT_EQ(out.find("changed\tVisible"), out.rfind("changed\tVisible"));
}

TEST(Instance, DestroyRemovesSubtreeAndLocksAccess) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        panel.Destroying:Connect(function() print("destroying", panel.Name) end)
        button.Destroying:Connect(function() print("button gone") end)
        panel:Destroy()
    )");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("destroying\tPanel"));
    EXPECT_THAT(out, HasSubstr("button gone"));
    EXPECT_EQ(f.tree().size(), 1u);

    EXPECT_THAT(f.error("print(panel.Parent)"), HasSubstr("has been destroyed"));
    EXPECT_THAT(f.error("print(button.Size)"), HasSubstr("has been destroyed"));
    EXPECT_THAT(f.error("panel:Destroy()"), HasSubstr("has been destroyed"));
    EXPECT_THAT(f.error("button.Text = 'x'"), HasSubstr("has been destroyed"));
    EXPECT_THAT(f.run("print(panel.Name, button.ClassName, #gui:GetChildren())"),
                HasSubstr("Panel\tTextButton\t0"));
}

TEST(Instance, CloneCopiesSubtree) {
    Fixture f;
    f.run(kSample);
    std::string out = f.run(R"(
        Instance.new("UICorner", panel).CornerRadius = UDim.new(0, 4)
        button.Text = "Go"
        local c = panel:Clone()
        print(c.Parent, c.Name, rawequal(c, panel), tostring(c.Size))
        local b = c:FindFirstChild("Button")
        print(b.Text, rawequal(b, button), tostring(c:FindFirstChild("UICorner").CornerRadius))
        c.Parent = gui
        print(#gui:GetChildren())
    )");
    EXPECT_THAT(out, HasSubstr("nil\tPanel\tfalse\t{0, 240}, {0, 120}"));
    EXPECT_THAT(out, HasSubstr("Go\tfalse\t0, 4"));
    EXPECT_THAT(out, HasSubstr(": 2\n"));

    ui::NodeId root = f.tree().roots()[0];
    ASSERT_EQ(f.tree().children(root).size(), 2u);
    ui::NodeId copy = f.tree().children(root)[1];
    EXPECT_EQ(f.tree().node(copy).cornerRadius, (ui::UDim{0, 4}));
    EXPECT_EQ(f.tree().node(f.tree().children(copy)[0]).text, "Go");
}

TEST(Instance, SameNodeGivesSameUserdata) {
    Fixture f;
    f.run(kSample);
    std::string out = f.run(R"(
        local seen = {}
        seen[gui:FindFirstChild("Panel")] = true
        print(seen[panel], rawequal(panel:FindFirstChild("Button"), button.Parent:GetChildren()[1]))
    )");
    EXPECT_THAT(out, HasSubstr("true\ttrue"));
}

TEST(Instance, LowLevelReadsButCannotWriteOrCreate) {
    Fixture f;
    f.run(kSample);

    luau::Environment low(*f.main, luau::SecurityType::eNone);
    luau::sandbox(low);
    lua_getglobal(**f.holder, "panel");
    lua_xmove(**f.holder, *low, 1);
    lua_setglobal(*low, "panel");

    auto run = [&](const std::string& src) -> std::string {
        try {
            return Fixture::runIn(*low, src);
        } catch (const std::exception& e) {
            return e.what();
        }
    };
    EXPECT_THAT(run("Instance.new('Frame')"), HasSubstr("Cannot access"));
    EXPECT_THAT(run("panel.Name = 'x'"), HasSubstr("Cannot write property 'Name'"));
    EXPECT_THAT(run("panel:Destroy()"), HasSubstr("Cannot access"));
    EXPECT_THAT(run("panel.Changed:Connect(function() end)"), testing::Not(HasSubstr("Cannot")));
    EXPECT_THAT(run("print(panel.Name, #panel:GetChildren(), tostring(panel.Size))"),
                HasSubstr("Panel\t1\t{0, 240}, {0, 120}"));
}

TEST(Instance, UnreferencedDetachedInstancesAreCollected) {
    Fixture f;
    f.run(R"(
        for i = 1, 50 do
            local fr = Instance.new("Frame")
            Instance.new("TextLabel", fr)
            fr.ChildAdded:Connect(function() end)
        end
    )");
    EXPECT_EQ(f.count(), 100u);
    f.collect();
    EXPECT_EQ(f.count(), 0u);
}

TEST(Instance, ParentedOrReferencedInstancesSurviveCollection) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        local holder = Instance.new("Frame")
        keep = Instance.new("Frame", holder)
        keep.Name = "Kept"
        holder.Name = "Holder"
        Instance.new("TextLabel", panel).Name = "Unreferenced"
        panel, button = nil, nil
    )");
    f.collect();
    f.collect();
    std::string out = f.run(R"(
        print(keep.Parent.Name, gui:FindFirstChild("Unreferenced", true).ClassName)
        print(gui:FindFirstChild("Button", true).Text)
    )");
    EXPECT_THAT(out, HasSubstr("Holder\tTextLabel"));
    EXPECT_THAT(out, HasSubstr("Button"));
    EXPECT_EQ(f.tree().size(), 4u);
}

TEST(Instance, WindowCloseDestroysItsGui) {
    Fixture f;
    f.run(kSample);
    f.run("gui.Destroying:Connect(function() print('gui destroying') end)");
    f.window.requestClose(true);
    std::string out = Fixture::pump();

    EXPECT_THAT(out, HasSubstr("gui destroying"));
    EXPECT_EQ(f.tree().size(), 0u);
    EXPECT_THAT(f.error("print(gui.Parent)"), HasSubstr("has been destroyed"));
    EXPECT_THAT(f.error("Instance.new('ScreenGui').Parent = Window"), HasSubstr("closed"));
}

TEST(Instance, StateCloseEmptiesWindowTree) {
    Fixture f;
    f.run(kSample);
    EXPECT_EQ(f.tree().size(), 3u);
    f.holder.reset();
    f.main.reset();
    EXPECT_EQ(f.tree().size(), 0u);
    luau::object::guiPointerMoved(f.window, 300, 260);
}

TEST(Instance, ReparentAcrossTreesKeepsProperties) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        panel.Parent = nil
        panel.Size = UDim2.fromOffset(10, 20)
        other = Instance.new("ScreenGui")
        panel.Parent = other
    )");
    EXPECT_EQ(f.tree().size(), 1u);
    f.run("other.Parent = Window");
    EXPECT_EQ(f.tree().size(), 4u);
    std::string out = f.run("print(tostring(panel.Size), button.Parent.Name, other:GetFullName())");
    EXPECT_THAT(out, HasSubstr("{0, 10}, {0, 20}\tPanel\tScreenGui"));
}

TEST(GuiPointer, HoverAndClickRouteToButton) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        for _, name in {"MouseEnter", "MouseLeave", "MouseButton1Down", "MouseButton1Up"} do
            button[name]:Connect(function(x, y) print(name, x, y) end)
        end
        button.MouseButton1Click:Connect(function() print("click") end)
        button.Activated:Connect(function() print("activated") end)
    )");
    f.layout();

    luau::object::guiPointerMoved(f.window, 300, 260);
    luau::object::guiPointerMoved(f.window, 310, 265);
    luau::object::guiPointerButton(f.window, 310, 265, true);
    luau::object::guiPointerButton(f.window, 312, 266, false);
    luau::object::guiPointerMoved(f.window, 10, 10);
    std::string out = Fixture::pump();

    std::vector<std::string> expected{
        "MouseEnter\t300\t260", "MouseButton1Down\t310\t265",
        "MouseButton1Up\t312\t266", "click", "activated", "MouseLeave\t10\t10",
    };
    std::size_t at = 0;
    for (const std::string& line : expected) {
        std::size_t found = out.find(": " + line + "\n", at);
        ASSERT_NE(found, std::string::npos) << line << " in " << out;
        at = found + 1;
    }
}

TEST(GuiPointer, ReleaseOutsideIsNotAClick) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        button.MouseButton1Click:Connect(function() print("click") end)
        button.MouseButton1Up:Connect(function() print("up") end)
        button.MouseLeave:Connect(function() print("leave") end)
    )");
    f.layout();

    luau::object::guiPointerButton(f.window, 300, 260, true);
    luau::object::guiPointerButton(f.window, 5, 5, false);
    luau::object::guiPointerButton(f.window, 5, 5, true);
    luau::object::guiPointerButton(f.window, 300, 260, false);
    luau::object::guiPointerLeft(f.window);
    std::string out = Fixture::pump();

    EXPECT_THAT(out, testing::Not(HasSubstr("click")));
    EXPECT_THAT(out, HasSubstr("up"));
    EXPECT_THAT(out, HasSubstr("leave"));
}

TEST(GuiPointer, HiddenAndDestroyedButtonsDoNotReceiveInput) {
    Fixture f;
    f.run(kSample);
    f.run("button.MouseEnter:Connect(function() print('enter') end)");
    f.layout();

    f.run("panel.Visible = false");
    luau::object::guiPointerMoved(f.window, 300, 260);
    f.run("panel.Visible = true");
    luau::object::guiPointerMoved(f.window, 0, 0);
    f.run("button:Destroy()");
    luau::object::guiPointerMoved(f.window, 300, 260);

    EXPECT_THAT(Fixture::pump(), testing::Not(HasSubstr("enter")));
}
