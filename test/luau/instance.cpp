#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import menumodel;
import ui;
import resolver.ui;
import stubWindow;

using namespace std::chrono_literals;
using luau::object::LuauWindow;
using luau::object::WindowObject;
using testing::HasSubstr;

namespace {
    struct Fixture {
        testing_support::StubWindow stub;
        WindowObject window{stub};
        std::optional<luau::State> main;
        std::optional<luau::Environment> holder;

        explicit Fixture(luau::Capability caps = luau::kDefaultCapabilities) {
            main.emplace(caps);
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::registerInstanceLibrary(**main);
            luau::object::pushWindowInstance(**main, window);
            lua_setglobal(**main, "Window");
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
            auto end = std::chrono::steady_clock::now() + 10000ms;
            while (s.hasPending() && std::chrono::steady_clock::now() < end)
                s.drain();
            return testing::internal::GetCapturedStdout();
        }

        void collect() {
            lua_gc(**main, LUA_GCCOLLECT, 0);
            pump();
        }

        // 전역 Window Instance 제외
        std::size_t count() const {
            return luau::object::instanceCountForTest(**main) - 1;
        }

        ui::Tree& tree() { return window.gui().tree; }

        void layout() { resolver::layout(tree(), {800.0f, 600.0f}, nullptr); }
    };

    struct LowEnv {
        luau::Environment env;

        LowEnv(Fixture& f, std::initializer_list<const char*> globals)
            : env(*f.main, luau::Capability::eNone) {
            luau::sandbox(env);
            for (const char* name : globals) {
                lua_getglobal(**f.holder, name);
                lua_xmove(**f.holder, *env, 1);
                lua_setglobal(*env, name);
            }
        }

        std::string run(const std::string& src) {
            try {
                return Fixture::runIn(*env, src);
            } catch (const std::exception& e) {
                return e.what();
            }
        }
    };

    std::size_t occurrences(const std::string& s, const std::string& sub) {
        std::size_t n = 0;
        for (std::size_t at = s.find(sub); at != std::string::npos;
             at = s.find(sub, at + 1))
            n++;
        return n;
    }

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
        print(t.Text, t.TextSize, t.TextXAlignment.Name, t.TextYAlignment.Name)
        print(t.TextXAlignment == Enum.TextXAlignment.Center, tostring(t.TextYAlignment))
        print(tostring(Instance.new("UICorner").CornerRadius))
    )");
    EXPECT_THAT(out, HasSubstr("Frame\tFrame\tFrame\tInstance\tnil"));
    EXPECT_THAT(out, HasSubstr("{0, 100}, {0, 100}\ttrue\t1\t0"));
    EXPECT_THAT(out, HasSubstr("Button\t14\tCenter\tCenter"));
    EXPECT_THAT(out, HasSubstr("true\tEnum.TextYAlignment.Center"));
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
        Instance.new("UICorner", { Parent = panel }).CornerRadius = UDim.new(0, 12)
        button.Text = "Click"
        button.TextXAlignment = Enum.TextXAlignment.Left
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
    EXPECT_EQ(f.tree().node(button).kind, ui::Kind::Button);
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
    EXPECT_THAT(
        f.error("button.TextXAlignment = 'Left'"),
        HasSubstr("Enum.TextXAlignment expected, got string")
    );
    EXPECT_THAT(
        f.error("button.TextYAlignment = Enum.TextXAlignment.Left"),
        HasSubstr("Enum.TextYAlignment expected, got Enum.TextXAlignment.Left")
    );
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

// 지연 이벤트 실행 순서와 Destroy 뒤 연결 해제 시점 고정
TEST(Instance, DeferredEventOrderIsStable) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        local function log(...) print(table.concat({...}, " ")) end
        gui.ChildAdded:Connect(function(c) log("gui+", c.Name) end)
        gui.ChildRemoved:Connect(function(c) log("gui-", c.Name) end)
        panel.Changed:Connect(function(p) log("panel~", p) end)
        panel.ChildRemoved:Connect(function(c) log("panel-", c.Name) end)
        panel.Destroying:Connect(function() log("panel!") end)
        button.Destroying:Connect(function() log("button!") end)
        local x = Instance.new("Frame")
        x.Changed:Connect(function(p) log("x~", p) end)
        x.Name = "X"
        x.Parent = gui
        panel.Visible = false
        panel:Destroy()
        log("sync")
    )");
    std::string messages;
    std::istringstream out(Fixture::pump());
    for (std::string line; std::getline(out, line);)
        messages += line.substr(line.find("]: ") + 3) + "\n";
    EXPECT_EQ(
        messages,
        "x~ Name\ngui+ X\nx~ Parent\npanel~ Visible\npanel!\ngui- Panel\n"
        "button!\npanel- Button\n"
    );
}

TEST(Instance, DestroyDisconnectsAfterQueuedEvents) {
    Fixture f;
    f.run(kSample);
    std::string now = f.run(R"(
        c1 = panel.Changed:Connect(function() end)
        c2 = button.MouseButton1Click:Connect(function() end)
        c3 = panel.ChildRemoved:Connect(function(c) print("late", c.Name) end)
        panel:Destroy()
        print("now", c1.Connected, c2.Connected, c3.Connected)
    )");
    EXPECT_THAT(now, HasSubstr("now\ttrue\ttrue\ttrue"));
    EXPECT_THAT(Fixture::pump(), HasSubstr("late\tButton"));
    EXPECT_THAT(
        f.run("print('after', c1.Connected, c2.Connected, c3.Connected)"),
        HasSubstr("after\tfalse\tfalse\tfalse")
    );
}

TEST(Instance, CachedEventRejectsConnectAfterDestroy) {
    Fixture f;
    f.run(kSample);
    f.run("changed = panel.Changed panel:Destroy()");
    Fixture::pump();

    EXPECT_THAT(
        f.error("changed:Connect(function() end)"), HasSubstr("no longer valid")
    );
    EXPECT_THAT(f.error("changed:Wait()"), HasSubstr("no longer valid"));
    EXPECT_THAT(
        f.error("panel.Changed:Connect(function() end)"),
        HasSubstr("has been destroyed")
    );
}

TEST(Instance, CloneCopiesSubtree) {
    Fixture f;
    f.run(kSample);
    std::string out = f.run(R"(
        Instance.new("UICorner", { Parent = panel }).CornerRadius = UDim.new(0, 4)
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

TEST(Instance, WithoutCapabilitiesReadsButCannotWriteOrCreate) {
    Fixture f;
    f.run(kSample);

    LowEnv low(f, {"panel"});
    EXPECT_THAT(low.run("Instance.new('Frame')"), HasSubstr("Cannot access"));
    EXPECT_THAT(low.run("panel.Name = 'x'"), HasSubstr("Cannot write property 'Name'"));
    EXPECT_THAT(low.run("panel:Destroy()"), HasSubstr("Cannot access"));
    EXPECT_THAT(low.run("panel.Changed:Connect(function() end)"), testing::Not(HasSubstr("Cannot")));
    EXPECT_THAT(low.run("print(panel.Name, #panel:GetChildren(), tostring(panel.Size))"),
                HasSubstr("Panel\t1\t{0, 240}, {0, 120}"));
}

TEST(Instance, UnreferencedDetachedInstancesAreCollected) {
    Fixture f;
    f.run(R"(
        for i = 1, 50 do
            local fr = Instance.new("Frame")
            Instance.new("TextLabel", { Parent = fr })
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
        keep = Instance.new("Frame", { Parent = holder })
        keep.Name = "Kept"
        holder.Name = "Holder"
        Instance.new("TextLabel", { Parent = panel }).Name = "Unreferenced"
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
    EXPECT_THAT(out, HasSubstr("{0, 10}, {0, 20}\tPanel\tWindow.ScreenGui"));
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

TEST(UiModifiers, NewSetsDefaults) {
    Fixture f;
    std::string out = f.run(R"(
        local l = Instance.new("UIListLayout")
        print(l.FillDirection.Name, tostring(l.Padding), l.HorizontalAlignment.Name, l.VerticalAlignment.Name, l.SortOrder.Name)
        print(l.SortOrder == Enum.SortOrder.LayoutOrder, l.FillDirection == Enum.FillDirection.Vertical)
        local p = Instance.new("UIPadding")
        print(tostring(p.PaddingTop), tostring(p.PaddingBottom), tostring(p.PaddingLeft), tostring(p.PaddingRight))
        local s = Instance.new("UIStroke")
        print(tostring(s.Color), s.Thickness, s.Transparency, s.Enabled)
        local fr = Instance.new("Frame")
        print(fr.LayoutOrder, fr.ClipsDescendants)
        local img = Instance.new("ImageLabel")
        print(img.Image == "", tostring(img.ImageColor3), img.ImageTransparency, tostring(img.Size))
        print("wrapped", Instance.new("TextLabel").TextWrapped)
        print(l:IsA("UIComponent"), l:IsA("UILayout"), s:IsA("UIComponent"), p:IsA("GuiObject"))
        local ib = Instance.new("ImageButton")
        print(ib:IsA("GuiButton"), ib:IsA("GuiObject"), img:IsA("GuiLabel"), img:IsA("GuiButton"))
    )");
    EXPECT_THAT(out, HasSubstr("Vertical\t0, 0\tLeft\tTop\tLayoutOrder"));
    EXPECT_THAT(out, HasSubstr("true\ttrue\n"));
    EXPECT_THAT(out, HasSubstr("0, 0\t0, 0\t0, 0\t0, 0"));
    EXPECT_THAT(out, HasSubstr("0, 0, 0\t1\t0\ttrue"));
    EXPECT_THAT(out, HasSubstr("0\tfalse"));
    EXPECT_THAT(out, HasSubstr("true\t1, 1, 1\t0\t{0, 100}, {0, 100}"));
    EXPECT_THAT(out, HasSubstr("wrapped\tfalse"));
    EXPECT_THAT(out, HasSubstr("true\ttrue\ttrue\tfalse"));
}

TEST(UiModifiers, ModifiersWriteParentNode) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        list = Instance.new("UIListLayout")
        list.FillDirection = Enum.FillDirection.Horizontal
        list.Padding = UDim.new(0, 4)
        list.HorizontalAlignment = Enum.TextXAlignment.Center
        list.VerticalAlignment = Enum.TextYAlignment.Bottom
        list.SortOrder = Enum.SortOrder.Custom
        list.Parent = panel
        pad = Instance.new("UIPadding", { Parent = panel })
        pad.PaddingLeft = UDim.new(0.5, 2)
        stroke = Instance.new("UIStroke", { Parent = panel })
        stroke.Color = Color3.new(1, 0, 0)
        stroke.Thickness = 3
        stroke.Transparency = 0.5
    )");
    ui::NodeId panel = f.tree().children(f.tree().roots()[0])[0];
    const ui::Node& n = f.tree().node(panel);
    ASSERT_TRUE(n.listLayout.has_value());
    EXPECT_EQ(n.listLayout->direction, ui::FillDirection::Horizontal);
    EXPECT_EQ(n.listLayout->padding, (ui::UDim{0, 4}));
    EXPECT_EQ(n.listLayout->alignX, ui::AlignX::Center);
    EXPECT_EQ(n.listLayout->alignY, ui::AlignY::Bottom);
    EXPECT_EQ(n.listLayout->sortOrder, ui::SortOrder::Custom);
    EXPECT_EQ(n.padding.left, (ui::UDim{0.5f, 2}));
    ASSERT_TRUE(n.stroke.has_value());
    EXPECT_EQ(n.stroke->color, (ui::Color{1, 0, 0}));
    EXPECT_FLOAT_EQ(n.stroke->thickness, 3);
    EXPECT_FLOAT_EQ(n.stroke->transparency, 0.5f);

    f.run("stroke.Enabled = false");
    EXPECT_FALSE(f.tree().node(panel).stroke.has_value());
    f.run("stroke.Enabled = true");
    EXPECT_TRUE(f.tree().node(panel).stroke.has_value());

    f.run("list.Parent = nil pad:Destroy() stroke.Parent = button");
    EXPECT_FALSE(f.tree().node(panel).listLayout.has_value());
    EXPECT_EQ(f.tree().node(panel).padding, (ui::Padding{}));
    EXPECT_FALSE(f.tree().node(panel).stroke.has_value());
    ui::NodeId button = f.tree().children(panel)[0];
    EXPECT_TRUE(f.tree().node(button).stroke.has_value());
}

TEST(UiModifiers, FirstModifierOfEachKindWins) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        a = Instance.new("UIStroke", { Parent = panel })
        a.Thickness = 2
        b = Instance.new("UIStroke", { Parent = panel })
        b.Thickness = 5
    )");
    ui::NodeId panel = f.tree().children(f.tree().roots()[0])[0];
    EXPECT_FLOAT_EQ(f.tree().node(panel).stroke->thickness, 2);
    f.run("b.Thickness = 7");
    EXPECT_FLOAT_EQ(f.tree().node(panel).stroke->thickness, 2);
    f.run("a:Destroy()");
    EXPECT_FLOAT_EQ(f.tree().node(panel).stroke->thickness, 7);
}

TEST(UiModifiers, ListLayoutPlacesChildrenAndReportsContentSize) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        list = Instance.new("UIListLayout")
        list.Padding = UDim.new(0, 5)
        list.Parent = panel
        second = Instance.new("Frame")
        second.Size = UDim2.fromOffset(20, 10)
        second.LayoutOrder = -1
        second.Parent = panel
    )");
    f.layout();
    std::string out = f.run(R"(
        print(tostring(second.AbsolutePosition), tostring(button.AbsolutePosition))
        print(tostring(list.AbsoluteContentSize))
        print("lone", tostring(Instance.new("UIListLayout").AbsoluteContentSize))
    )");
    EXPECT_THAT(out, HasSubstr("280, 240\t280, 255"));
    EXPECT_THAT(out, HasSubstr("100, 55"));
    EXPECT_THAT(out, HasSubstr("lone\t0, 0"));
}

TEST(UiModifiers, ChangedFiresOncePerRealChange) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        stroke = Instance.new("UIStroke", { Parent = panel })
        stroke.Changed:Connect(function(p) print("stroke", p) end)
        panel.Changed:Connect(function(p) print("panel", p) end)
        stroke.Thickness = 2
        stroke.Thickness = 2
        stroke.Color = Color3.new(0, 0, 0)
        panel.LayoutOrder = 3
        panel.ClipsDescendants = true
        panel.ClipsDescendants = true
    )");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::Not(HasSubstr("stroke\tColor")));
    EXPECT_THAT(out, HasSubstr("panel\tLayoutOrder"));
    EXPECT_EQ(occurrences(out, "stroke\tThickness"), 1u);
    EXPECT_EQ(occurrences(out, "panel\tClipsDescendants"), 1u);
}

TEST(UiModifiers, ValidationErrors) {
    Fixture f;
    f.run(kSample);
    EXPECT_THAT(f.error("Instance.new('UIListLayout').FillDirection = 'Horizontal'"), HasSubstr("Enum.FillDirection expected, got string"));
    EXPECT_THAT(f.error("Instance.new('UIListLayout').HorizontalAlignment = Enum.TextYAlignment.Top"), HasSubstr("Enum.TextXAlignment expected, got Enum.TextYAlignment.Top"));
    EXPECT_THAT(f.error("Instance.new('UIListLayout').VerticalAlignment = Enum.TextXAlignment.Left"), HasSubstr("Enum.TextYAlignment expected, got Enum.TextXAlignment.Left"));
    EXPECT_THAT(f.error("Instance.new('UIListLayout').SortOrder = Enum.SortOrder.Name"), HasSubstr("not a valid member of Enum.SortOrder"));
    EXPECT_THAT(f.error("Instance.new('UIListLayout').AbsoluteContentSize = Vector2.new()"), HasSubstr("read-only"));
    EXPECT_THAT(f.error("Instance.new('UIStroke').Thickness = -1"), HasSubstr("Thickness must be"));
    EXPECT_THAT(f.error("Instance.new('UIStroke').Thickness = 0/0"), HasSubstr("Thickness must be"));
    EXPECT_THAT(f.error("Instance.new('UIPadding').PaddingTop = 4"), HasSubstr("UDim"));
    EXPECT_THAT(f.error("panel.LayoutOrder = 1.5"), HasSubstr("LayoutOrder must be an integer"));
    EXPECT_THAT(f.error("panel.ClipsDescendants = 1"), HasSubstr("boolean"));
    EXPECT_THAT(f.error("print(panel.Image)"), HasSubstr("not a valid member of Frame"));
    EXPECT_THAT(f.error("print(panel.TextWrapped)"), HasSubstr("not a valid member of Frame"));
    EXPECT_THAT(f.error("print(Instance.new('UIStroke').CornerRadius)"), HasSubstr("not a valid member of UIStroke"));
    EXPECT_THAT(f.error("Instance.new('Frame').Parent = Instance.new('UIPadding')"), HasSubstr("cannot have children"));
    EXPECT_THAT(f.error("Instance.new('UIStroke').Parent = Window"), HasSubstr("only a ScreenGui"));
}

TEST(UiModifiers, WithoutCapabilitiesCannotWriteModifierOrNewProperties) {
    Fixture f;
    f.run(kSample);
    f.run("stroke = Instance.new('UIStroke', { Parent = panel })");

    LowEnv low(f, {"panel", "stroke"});
    EXPECT_THAT(low.run("stroke.Thickness = 4"), HasSubstr("Cannot write property 'Thickness'"));
    EXPECT_THAT(low.run("panel.ClipsDescendants = true"), HasSubstr("Cannot write property"));
    EXPECT_THAT(low.run("Instance.new('UIListLayout')"), HasSubstr("Cannot access"));
    EXPECT_THAT(low.run("print(stroke.Thickness, panel.LayoutOrder)"), HasSubstr("1\t0"));
}

TEST(UiModifiers, DestroyedModifierIsLocked) {
    Fixture f;
    f.run(kSample);
    f.run("pad = Instance.new('UIPadding', { Parent = panel }) pad.PaddingTop = UDim.new(0, 9) pad:Destroy()");
    EXPECT_THAT(f.error("print(pad.PaddingTop)"), HasSubstr("UIPadding 'UIPadding' has been destroyed"));
    EXPECT_THAT(f.error("pad.PaddingTop = UDim.new()"), HasSubstr("has been destroyed"));
    ui::NodeId panel = f.tree().children(f.tree().roots()[0])[0];
    EXPECT_EQ(f.tree().node(panel).padding, (ui::Padding{}));
}

TEST(UiModifiers, CloneCopiesModifiersAndNewProperties) {
    Fixture f;
    f.run(kSample);
    std::string out = f.run(R"(
        local s = Instance.new("UIStroke", { Parent = panel })
        s.Thickness = 4
        local l = Instance.new("UIListLayout", { Parent = panel })
        l.FillDirection = Enum.FillDirection.Horizontal
        local p = Instance.new("UIPadding", { Parent = panel })
        p.PaddingRight = UDim.new(0, 6)
        panel.ClipsDescendants = true
        panel.LayoutOrder = 8
        local copy = panel:Clone()
        print(copy.ClipsDescendants, copy.LayoutOrder)
        print(copy:FindFirstChild("UIStroke").Thickness, copy:FindFirstChild("UIListLayout").FillDirection)
        print(tostring(copy:FindFirstChild("UIPadding").PaddingRight))
        copy.Parent = gui
    )");
    EXPECT_THAT(out, HasSubstr("true\t8"));
    EXPECT_THAT(out, HasSubstr("4\tEnum.FillDirection.Horizontal"));
    EXPECT_THAT(out, HasSubstr("0, 6"));
    ui::NodeId root = f.tree().roots()[0];
    ASSERT_EQ(f.tree().children(root).size(), 2u);
    const ui::Node& copy = f.tree().node(f.tree().children(root)[1]);
    EXPECT_TRUE(copy.clipsDescendants);
    ASSERT_TRUE(copy.stroke.has_value());
    EXPECT_FLOAT_EQ(copy.stroke->thickness, 4);
    ASSERT_TRUE(copy.listLayout.has_value());
    EXPECT_EQ(copy.listLayout->direction, ui::FillDirection::Horizontal);
    EXPECT_EQ(copy.padding.right, (ui::UDim{0, 6}));
}

TEST(UiImage, PropertiesReachTree) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        img = Instance.new("ImageLabel", { Parent = panel })
        img.Image = "asset/icon.png"
        img.ImageColor3 = Color3.new(1, 0.5, 0)
        img.ImageTransparency = 0.25
        label = Instance.new("TextLabel", { Parent = panel })
        label.TextWrapped = true
    )");
    ui::NodeId panel = f.tree().children(f.tree().roots()[0])[0];
    auto kids = f.tree().children(panel);
    ASSERT_EQ(kids.size(), 3u);
    EXPECT_EQ(f.tree().node(kids[1]).kind, ui::Kind::Image);
    const ui::Node& img = f.tree().node(kids[1]);
    EXPECT_EQ(img.image, "asset/icon.png");
    EXPECT_EQ(img.imageColor, (ui::Color{1, 0.5f, 0}));
    EXPECT_FLOAT_EQ(img.imageTransparency, 0.25f);
    EXPECT_TRUE(f.tree().node(kids[2]).textWrapped);
}

TEST(GuiPointer, ImageButtonReceivesClicks) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        ib = Instance.new("ImageButton")
        ib.Size = UDim2.fromOffset(50, 50)
        ib.Position = UDim2.fromOffset(100, 0)
        ib.Parent = panel
        ib.MouseButton1Click:Connect(function() print("image click") end)
        ib.MouseEnter:Connect(function() print("image enter") end)
    )");
    f.layout();
    luau::object::guiPointerMoved(f.window, 390, 250);
    luau::object::guiPointerButton(f.window, 390, 250, true);
    luau::object::guiPointerButton(f.window, 390, 250, false);
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("image enter"));
    EXPECT_THAT(out, HasSubstr("image click"));
}

TEST(GuiPointer, ClipsDescendantsBlocksHitsOutsideParent) {
    Fixture f;
    f.run(kSample);
    f.run(R"(
        button.Position = UDim2.fromOffset(200, 100)
        button.MouseEnter:Connect(function() print("enter") end)
        panel.ClipsDescendants = true
    )");
    f.layout();
    luau::object::guiPointerMoved(f.window, 530, 350);
    EXPECT_THAT(Fixture::pump(), testing::Not(HasSubstr("enter")));
    luau::object::guiPointerMoved(f.window, 490, 345);
    EXPECT_THAT(Fixture::pump(), HasSubstr("enter"));
}

TEST(GuiButtonState, PropertiesDefaultsChangedAndClone) {
    Fixture f;
    f.run(kSample);
    std::string out = f.run(R"(
        local ib = Instance.new("ImageButton", { Parent = panel })
        print(button.AutoButtonColor, button.Interactable, ib.AutoButtonColor, panel.Interactable)
        print("labels", Instance.new("TextLabel").Interactable, Instance.new("ImageLabel").Interactable)
        button.Changed:Connect(function(p) print("changed", p) end)
        button.AutoButtonColor = false
        button.AutoButtonColor = false
        button.Interactable = false
        button.Interactable = false
        panel.Interactable = false
        local copy = button:Clone()
        print(copy.AutoButtonColor, copy.Interactable)
    )");
    EXPECT_THAT(out, HasSubstr("true\ttrue\ttrue\ttrue"));
    EXPECT_THAT(out, HasSubstr("labels\ttrue\ttrue\n"));
    EXPECT_THAT(out, HasSubstr("false\tfalse"));
    std::string fired = Fixture::pump();
    EXPECT_EQ(occurrences(fired, "changed\tAutoButtonColor"), 1u);
    EXPECT_EQ(occurrences(fired, "changed\tInteractable"), 1u);

    ui::NodeId panel = f.tree().children(f.tree().roots()[0])[0];
    EXPECT_FALSE(f.tree().node(panel).interactable);
    const ui::Node& b = f.tree().node(f.tree().children(panel)[0]);
    EXPECT_FALSE(b.autoButtonColor);
    EXPECT_FALSE(b.interactable);
}

TEST(GuiButtonState, MembersAndSecurity) {
    Fixture f;
    f.run(kSample);
    EXPECT_THAT(f.error("print(panel.AutoButtonColor)"), HasSubstr("not a valid member of Frame"));
    EXPECT_THAT(f.error("print(Instance.new('TextLabel').AutoButtonColor)"), HasSubstr("not a valid member of TextLabel"));
    EXPECT_THAT(f.error("print(Instance.new('ImageLabel').AutoButtonColor)"), HasSubstr("not a valid member of ImageLabel"));
    EXPECT_THAT(f.error("print(Instance.new('UICorner').Interactable)"), HasSubstr("not a valid member of UICorner"));
    EXPECT_THAT(f.error("button.Interactable = 1"), HasSubstr("boolean"));
    EXPECT_THAT(f.error("button.AutoButtonColor = 'yes'"), HasSubstr("boolean"));

    LowEnv low(f, {"button"});
    EXPECT_THAT(low.run("button.Interactable = false"), HasSubstr("Cannot write property 'Interactable'"));
    EXPECT_THAT(low.run("button.AutoButtonColor = false"), HasSubstr("Cannot write property 'AutoButtonColor'"));
    EXPECT_THAT(low.run("print(button.Interactable, button.AutoButtonColor)"), HasSubstr("true\ttrue"));
}

namespace {
    constexpr const char* kLogButton = R"(
        for _, name in {"MouseEnter", "MouseLeave", "MouseButton1Down", "MouseButton1Up", "MouseButton1Click", "Activated"} do
            button[name]:Connect(function() print("button", name) end)
        end
    )";

    ui::Color buttonRectColor(Fixture& f) {
        f.layout();
        for (const ui::DrawCmd& cmd : resolver::build(f.tree(), f.window.gui().pointer))
            if (cmd.kind == ui::DrawKind::Rect && cmd.rect.w == 100.0f)
                return {cmd.rgba[0], cmd.rgba[1], cmd.rgba[2]};
        ADD_FAILURE() << "no button rect";
        return {};
    }
}

TEST(GuiButtonState, PointerStateReachesDrawing) {
    Fixture f;
    f.run(kSample);
    f.layout();
    EXPECT_EQ(buttonRectColor(f), (ui::Color{1, 1, 1}));

    luau::object::guiPointerMoved(f.window, 300, 260);
    ui::Color hover = buttonRectColor(f);
    EXPECT_LT(hover.r, 1.0f);
    luau::object::guiPointerButton(f.window, 300, 260, true);
    ui::Color press = buttonRectColor(f);
    EXPECT_LT(press.r, hover.r);
    luau::object::guiPointerMoved(f.window, 5, 5);
    EXPECT_EQ(buttonRectColor(f), (ui::Color{1, 1, 1}));
    luau::object::guiPointerMoved(f.window, 300, 260);
    EXPECT_EQ(buttonRectColor(f), press);
    luau::object::guiPointerButton(f.window, 300, 260, false);
    EXPECT_EQ(buttonRectColor(f), hover);
    luau::object::guiPointerLeft(f.window);
    EXPECT_EQ(buttonRectColor(f), (ui::Color{1, 1, 1}));

    f.run("button.AutoButtonColor = false");
    luau::object::guiPointerMoved(f.window, 300, 260);
    EXPECT_EQ(buttonRectColor(f), (ui::Color{1, 1, 1}));
}

TEST(GuiButtonState, NonInteractableButtonGetsNoEventsAndPassesInput) {
    Fixture f;
    f.run(kSample);
    f.run(kLogButton);
    f.run(R"(
        button.Interactable = false
        panelButton = Instance.new("TextButton")
        panelButton.Size = UDim2.fromScale(1, 1)
        panelButton.ZIndex = 0
        panelButton.Parent = panel
        panelButton.MouseButton1Click:Connect(function() print("behind click") end)
    )");
    f.layout();
    Fixture::pump();

    luau::object::guiPointerMoved(f.window, 300, 260);
    luau::object::guiPointerButton(f.window, 300, 260, true);
    luau::object::guiPointerButton(f.window, 300, 260, false);
    luau::object::guiPointerLeft(f.window);
    std::string out = Fixture::pump();

    EXPECT_THAT(out, testing::Not(HasSubstr("button\t")));
    EXPECT_THAT(out, HasSubstr("behind click"));
}

TEST(GuiButtonState, DisablingWhilePressedCancelsPress) {
    Fixture f;
    f.run(kSample);
    f.run(kLogButton);
    f.layout();

    luau::object::guiPointerMoved(f.window, 300, 260);
    luau::object::guiPointerButton(f.window, 300, 260, true);
    Fixture::pump();
    f.run("button.Interactable = false");
    EXPECT_TRUE(f.window.guiPointer().pressed.isNull());
    EXPECT_TRUE(f.window.guiPointer().hovered.isNull());
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("button\tMouseLeave"));

    ui::DrawList list = resolver::build(f.tree(), f.window.gui().pointer);
    auto rect = std::ranges::find_if(list, [](const ui::DrawCmd& c) {
        return c.kind == ui::DrawKind::Rect && c.rect.w == 100.0f;
    });
    ASSERT_NE(rect, list.end());
    EXPECT_EQ(rect->rgba, (std::array<float, 4>{1, 1, 1, 0.5f}));

    f.run("button.Interactable = true");
    luau::object::guiPointerButton(f.window, 300, 260, false);
    out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("button\tMouseEnter"));
    EXPECT_THAT(out, HasSubstr("button\tMouseButton1Up"));
    EXPECT_THAT(out, testing::Not(HasSubstr("Click")));
    EXPECT_THAT(out, testing::Not(HasSubstr("Activated")));
}

TEST(GuiButtonState, DisablingHoveredButtonEntersButtonBehind) {
    Fixture f;
    f.run(kSample);
    f.run(kLogButton);
    f.run(R"(
        local behind = Instance.new("TextButton")
        behind.Size = UDim2.fromScale(1, 1)
        behind.ZIndex = 0
        behind.Parent = panel
        behind.MouseEnter:Connect(function(x, y) print("behind enter", x, y) end)
    )");
    f.layout();
    luau::object::guiPointerMoved(f.window, 300, 260);
    EXPECT_THAT(Fixture::pump(), testing::Not(HasSubstr("behind enter")));

    f.run("button.Interactable = false");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("button\tMouseLeave"));
    EXPECT_THAT(out, HasSubstr("behind enter\t300\t260"));
    EXPECT_LT(out.find("button\tMouseLeave"), out.find("behind enter"));
}

TEST(GuiButtonState, ReenablingUnderPointerReentersButton) {
    Fixture f;
    f.run(kSample);
    f.run(kLogButton);
    f.run(R"(
        button.Interactable = false
        button.Active = true
    )");
    f.layout();
    Fixture::pump();

    luau::object::guiPointerMoved(f.window, 300, 260);
    EXPECT_THAT(Fixture::pump(), testing::Not(HasSubstr("button\t")));
    f.run("button.Interactable = true");
    EXPECT_THAT(Fixture::pump(), HasSubstr("button\tMouseEnter"));
    f.run("button.Interactable = false");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("button\tMouseLeave"));
    luau::object::guiPointerButton(f.window, 300, 260, true);
    luau::object::guiPointerButton(f.window, 300, 260, false);
    luau::object::guiPointerMoved(f.window, 5, 5);
    out = Fixture::pump();
    EXPECT_THAT(out, testing::Not(HasSubstr("button\t")));
}

TEST(Instance, NewAppliesProperties) {
    Fixture f;
    f.run(kSample);
    std::string out = f.run(R"(
        local c = Instance.new("TextButton", {
            Parent = panel,
            Name = "Made",
            Text = "hi",
            Size = UDim2.fromOffset(30, 20),
        })
        print(c.Name, c.Text, tostring(c.Size), c.Parent == panel)
        local s = Instance.new("ScreenGui", { Parent = Window })
        print(s.Parent == Window)
        print(Instance.new("Frame", {}).Parent, Instance.new("Frame", nil).Parent)
    )");
    EXPECT_THAT(out, HasSubstr("Made\thi\t{0, 30}, {0, 20}\ttrue"));
    EXPECT_THAT(out, HasSubstr("]: true\n"));
    EXPECT_THAT(out, HasSubstr("nil\tnil"));
}

TEST(Instance, NewRejectsBadPropertiesAndLeavesNothing) {
    Fixture f;
    f.run(kSample);
    EXPECT_THAT(f.error("Instance.new('Frame', { Parent = panel, Nope = 1 })"),
                HasSubstr("'Nope' is not a valid member of Frame"));
    EXPECT_THAT(f.error("Instance.new('Frame', { Parent = panel, ClassName = 'x' })"),
                HasSubstr("read-only"));
    EXPECT_THAT(f.error("Instance.new('Frame', { Parent = panel, Size = 1 })"),
                testing::Not(testing::IsEmpty()));
    EXPECT_THAT(f.error("Instance.new('TextButton', { Parent = panel, Activated = 1 })"),
                HasSubstr("cannot assign to event"));
    EXPECT_THAT(f.error("Instance.new('Frame', { [1] = panel })"),
                HasSubstr("not a valid member"));
    EXPECT_THAT(f.error("Instance.new('Frame', { Parent = 1 })"),
                HasSubstr("Parent must be"));
    EXPECT_THAT(f.error("Instance.new('Frame', panel)"), HasSubstr("table expected"));
    EXPECT_THAT(f.error("Instance.new('Frame', Window)"), HasSubstr("table expected"));
    EXPECT_THAT(f.run("print(#panel:GetChildren())"), HasSubstr("1"));
    f.collect();
    EXPECT_EQ(f.count(), 3u);
}
