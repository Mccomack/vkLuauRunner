#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import menumodel;
import input;

using namespace std::chrono_literals;
using luau::object::LuauWindow;
using luau::object::WindowObject;
using luau::object::MenuBarKind;
using luau::object::WindowMode;

namespace {
    struct FakeWindow : LuauWindow {
        std::string t = "Window";
        int w = 800, h = 600, px = 10, py = 20;
        int pw = 1600, ph = 1200;
        bool isResizable = true, isVisible = true, isMinimized = false,
             isFocused = true;
        WindowMode m = WindowMode::Windowed;
        int limit = 60;
        std::vector<std::string> calls;

        // LuauWindowImpl::detach 뒤처럼 창 접근이 예외
        bool gone = false;
        void live() const {
            if (gone)
                throw std::runtime_error("window has been closed");
        }

        std::string title() const override { live(); return t; }
        void setTitle(const std::string& v) override { live(); t = v; calls.push_back("title"); }
        std::pair<int, int> size() const override { live(); return {w, h}; }
        void setSize(int a, int b) override { live(); w = a; h = b; calls.push_back("size"); }
        std::pair<int, int> pixelSize() const override { return {pw, ph}; }
        std::pair<int, int> position() const override { return {px, py}; }
        void setPosition(int a, int b) override { px = a; py = b; calls.push_back("pos"); }
        bool resizable() const override { return isResizable; }
        void setResizable(bool v) override { isResizable = v; }
        WindowMode mode() const override { return m; }
        void setMode(WindowMode v) override { m = v; }
        bool visible() const override { return isVisible; }
        void setVisible(bool v) override { isVisible = v; }
        bool minimized() const override { return isMinimized; }
        bool focused() const override { return isFocused; }
        void maximize() override { calls.push_back("maximize"); }
        void restore() override { calls.push_back("restore"); }
        void minimize() override { calls.push_back("minimize"); }
        void focus() override { calls.push_back("focus"); }
        int fpsLimit() const override { return limit; }
        void setFpsLimit(int v) override { limit = v; }
        int fps() const override { return measuredFps; }
        int measuredFps = 0;

        std::set<input::keyboard> keysDown;
        std::set<input::mouseButton> buttonsDown;
        float mx = 12.5f, my = 30.f;
        bool inside = true, text = false, relative = false, cursor = true;

        float barHeight = 0;
        MenuBarKind barKind = MenuBarKind::Native;
        float menuBarHeight() const override { return barHeight; }
        MenuBarKind menuBarKind() const override { return barKind; }

        bool isClosedFlag = false, isMaximized = false, onTop = false;
        float density = 2.0f, alpha = 1.0f;
        int display = 1, minW = 0, minH = 0;
        bool closed() const override { return isClosedFlag || gone; }
        bool maximized() const override { return isMaximized; }
        float pixelDensity() const override { return density; }
        int displayId() const override { return display; }
        bool alwaysOnTop() const override { return onTop; }
        void setAlwaysOnTop(bool v) override { onTop = v; }
        float opacity() const override { return alpha; }
        void setOpacity(float v) override { alpha = v; }
        std::pair<int, int> minSize() const override { return {minW, minH}; }
        void setMinSize(int a, int b) override { minW = a; minH = b; }
        std::optional<menu::Menu> menu() const override { return menuSet; }
        std::optional<menu::Item> menuItem(const std::string& id) const override {
            if (!menuSet)
                return std::nullopt;
            const menu::Item* item = menu::find(*menuSet, id);
            if (!item)
                return std::nullopt;
            menu::Item copy = *item;
            copy.children.clear();
            return copy;
        }

        std::optional<menu::Menu> menuSet;
        int menuClears = 0;
        std::vector<std::string> menuUpdates;

        std::optional<menu::Menu> contextShown;
        std::pair<float, float> contextAt;
        void showContextMenu(const menu::Menu& m, float a, float b) override {
            contextShown = m;
            contextAt = {a, b};
        }

        void setMenu(const menu::Menu& m) override { menuSet = m; }
        void clearMenu() override {
            menuSet.reset();
            menuClears++;
        }
        void updateMenuItem(
            const std::string& id,
            const std::optional<std::string>& title,
            const std::optional<bool>& enabled,
            const std::optional<bool>& checked
        ) override {
            if (id == "bogus")
                throw std::invalid_argument("unknown menu item 'bogus'");
            menuUpdates.push_back(std::format(
                "{}:{}:{}:{}",
                id,
                title.value_or("-"),
                enabled ? (*enabled ? "on" : "off") : "-",
                checked ? (*checked ? "yes" : "no") : "-"
            ));
        }

        bool keyDown(input::keyboard k) const override {
            return keysDown.contains(k);
        }
        bool mouseButtonDown(input::mouseButton b) const override {
            return buttonsDown.contains(b);
        }
        std::pair<float, float> mousePosition() const override { return {mx, my}; }
        bool mouseInside() const override { return inside; }
        bool textInput() const override { return text; }
        void setTextInput(bool v) override { text = v; }
        bool relativeMouse() const override { return relative; }
        void setRelativeMouse(bool v) override { relative = v; }
        bool cursorVisible() const override { return cursor; }
        void setCursorVisible(bool v) override { cursor = v; }

        std::vector<luau::object::TouchPoint> fingers;
        std::vector<luau::object::TouchPoint> touches() const override { live(); return fingers; }
    };

    struct Fixture {
        FakeWindow fake;
        WindowObject window{fake};
        int closeCalls = 0;
        luau::State main;
        std::optional<luau::Environment> holder;

        explicit Fixture(
            luau::SecurityType level = luau::SecurityType::eDefault
        )
            : main(level) {
            window.setCloseTimeout(300ms);
            window.setOnClose([this] { closeCalls++; });

            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::object::registerValueTypes(*main);
            luau::registerObject(*main, window.info());
            luau::sandbox(main);
            freshEnv();
        }

        void freshEnv() {
            holder.emplace(main);
            luau::sandbox(*holder);
        }

        std::string run(const std::string& src) {
            freshEnv();
            return runHere(src);
        }

        std::string runHere(const std::string& src) {
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(**holder, src);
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

        std::string request(bool force = false) {
            testing::internal::CaptureStdout();
            window.requestClose(force);
            return testing::internal::GetCapturedStdout();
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

        template <typename Done>
        static std::string pumpUntil(
            Done done,
            std::chrono::milliseconds limit = 5000ms
        ) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (!done() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }
    };
}

TEST(Window, ReadsPropertiesFromBackend) {
    Fixture f;

    std::string out = f.run(
        "print('v=' .. Window.Title .. ',' .. Window.Size.X .. 'x' .. Window.Size.Y "
        ".. ',' .. Window.Position.X .. ',' .. Window.Position.Y .. ',' .. "
        "Window.Mode.Name .. ',' .. tostring(Window.Resizable) .. ',' .. tostring(Window.Visible))"
    );

    EXPECT_THAT(out, testing::HasSubstr("v=Window,800x600,10,20,Windowed,true,true"));
    EXPECT_THAT(
        f.run("print(Window.Mode == Enum.WindowMode.Windowed, Window.Mode)"),
        testing::HasSubstr("true\tEnum.WindowMode.Windowed")
    );
}

TEST(Window, ReadsAreLiveNotCached) {
    Fixture f;

    f.freshEnv();
    luau::run::runLuau(**f.holder, "print('a=' .. Window.Size.X)");
    f.fake.w = 1024;

    EXPECT_THAT(f.run("print('b=' .. Window.Size.X)"), testing::HasSubstr("b=1024"));
}

TEST(Window, WritesGoToBackend) {
    Fixture f;

    f.run(
        "Window.Title = 'Hello' Window.Size = Vector2.new(1280, 720) "
        "Window.Position = Vector2.new(5, -6) Window.Resizable = false "
        "Window.Mode = Enum.WindowMode.Fullscreen Window.Visible = false"
    );

    EXPECT_EQ(f.fake.t, "Hello");
    EXPECT_EQ(f.fake.w, 1280);
    EXPECT_EQ(f.fake.h, 720);
    EXPECT_EQ(f.fake.px, 5);
    EXPECT_EQ(f.fake.py, -6);
    EXPECT_FALSE(f.fake.isResizable);
    EXPECT_EQ(f.fake.m, WindowMode::Fullscreen);
    EXPECT_FALSE(f.fake.isVisible);
}

TEST(Window, FpsLimitReadsAndWritesBackend) {
    Fixture f;

    EXPECT_THAT(f.run("print('f=' .. Window.FpsLimit)"), testing::HasSubstr("f=60"));

    f.run("Window.FpsLimit = 144");
    EXPECT_EQ(f.fake.limit, 144);

    f.run("Window.FpsLimit = 0");
    EXPECT_EQ(f.fake.limit, 0);
}

TEST(Window, NegativeFpsLimitMeansUnlimited) {
    Fixture f;

    f.run("Window.FpsLimit = -1");
    EXPECT_EQ(f.fake.limit, -1);

    f.run("Window.FpsLimit = -30");
    EXPECT_EQ(f.fake.limit, -1);
}

TEST(Window, FractionsAreRounded) {
    Fixture f;

    f.run("Window.Size = Vector2.new(640.4, 480.6) Window.Position = Vector2.new(-3.6, 7.5)");
    EXPECT_EQ(f.fake.w, 640);
    EXPECT_EQ(f.fake.h, 481);
    EXPECT_EQ(f.fake.px, -4);
    EXPECT_EQ(f.fake.py, 8);
    EXPECT_THAT(
        f.run("print(Window.Size.X, Window.Size.Y, Window.Position.X)"),
        testing::HasSubstr("640\t481\t-4")
    );
}

TEST(Window, SizeAndPositionRoundTrip) {
    Fixture f;

    f.run("Window.Position = Window.Position Window.Size = Window.Size");
    EXPECT_EQ(f.fake.px, 10);
    EXPECT_EQ(f.fake.py, 20);
    EXPECT_EQ(f.fake.w, 800);
    EXPECT_EQ(f.fake.h, 600);
}

TEST(Window, ReadOnlyProperties) {
    Fixture f;

    EXPECT_THAT(
        f.run("print('p=' .. Window.PixelWidth .. 'x' .. Window.PixelHeight .. ',' "
              ".. tostring(Window.Minimized) .. ',' .. tostring(Window.Focused))"),
        testing::HasSubstr("p=1600x1200,false,true")
    );

    EXPECT_THAT(f.error("Window.PixelWidth = 1"), testing::HasSubstr("read-only"));
    EXPECT_THAT(f.error("Window.Minimized = true"), testing::HasSubstr("read-only"));
    EXPECT_THAT(f.error("Window.Focused = false"), testing::HasSubstr("read-only"));
}

TEST(Window, InvalidValuesAreScriptErrors) {
    Fixture f;

    EXPECT_THAT(
        f.error("Window.Mode = 'Fullscreen'"),
        testing::HasSubstr("Enum.WindowMode expected, got string")
    );
    EXPECT_THAT(
        f.error("Window.Mode = Enum.Theme.Dark"),
        testing::HasSubstr("Enum.WindowMode expected, got Enum.Theme.Dark")
    );
    EXPECT_THAT(
        f.error("Window.Mode = Enum.WindowMode.Sideways"),
        testing::HasSubstr("not a valid member of Enum.WindowMode")
    );
    EXPECT_THAT(f.error("Window.Size = Vector2.new(0, 10)"), testing::HasSubstr("greater than 0"));
    EXPECT_THAT(f.error("Window.Size = Vector2.new(10, -5)"), testing::HasSubstr("greater than 0"));
    EXPECT_THAT(f.error("Window.Size = Vector2.new(0.4, 10)"), testing::HasSubstr("greater than 0"));
    EXPECT_THAT(f.error("Window.Size = Vector2.new(0/0, 10)"), testing::HasSubstr("finite"));
    EXPECT_THAT(f.error("Window.Size = Vector2.new(3e9, 10)"), testing::HasSubstr("in range"));
    EXPECT_THAT(f.error("Window.Size = 800"), testing::HasSubstr("Vector2 expected"));
    EXPECT_THAT(f.error("Window.Position = UDim2.fromOffset(1, 2)"), testing::HasSubstr("Vector2 expected"));
    EXPECT_THAT(f.error("Window.Position = Vector2.new(math.huge, 0)"), testing::HasSubstr("finite"));
    EXPECT_THAT(f.error("Window.MinSize = {}"), testing::HasSubstr("Vector2 expected"));
    EXPECT_THAT(f.error("Window.Title = {}"), testing::HasSubstr("string expected"));
    EXPECT_EQ(f.fake.m, WindowMode::Windowed);
    EXPECT_EQ(f.fake.w, 800);
    EXPECT_EQ(f.fake.px, 10);
}

TEST(Window, InvalidValueErrorCanBeCaught) {
    Fixture f;

    std::string out = f.run(
        "local ok, err = pcall(function() Window.Mode = 'Sideways' end) "
        "print('ok=' .. tostring(ok))"
    );

    EXPECT_THAT(out, testing::HasSubstr("ok=false"));
}

TEST(Window, Methods) {
    Fixture f;

    f.run("Window:Maximize() Window:Restore() Window:Minimize() Window:Focus()");

    EXPECT_EQ(
        f.fake.calls,
        (std::vector<std::string>{"maximize", "restore", "minimize", "focus"})
    );
}

TEST(Window, SecurityLevels) {
    Fixture low(luau::SecurityType::eUntrusted);

    EXPECT_THAT(low.run("print('r=' .. Window.Title)"), testing::HasSubstr("r=Window"));
    EXPECT_THAT(low.error("Window.Title = 'x'"), testing::HasSubstr("Cannot write"));
    EXPECT_THAT(low.error("Window:Maximize()"), testing::HasSubstr("Cannot access"));
    EXPECT_THAT(low.error("Window:Close()"), testing::HasSubstr("Cannot access"));
    EXPECT_THAT(low.error("Window:BindOnClose(function() end)"), testing::HasSubstr("Cannot access"));
    EXPECT_EQ(low.fake.t, "Window");
}

TEST(Window, EventsReachScripts) {
    Fixture f;

    f.run(
        "Window.Resized:Connect(function(w, h) print('rs=' .. w .. 'x' .. h) end) "
        "Window.Moved:Connect(function(x, y) print('mv=' .. x .. ',' .. y) end) "
        "Window.FocusChanged:Connect(function(v) print('fc=' .. tostring(v)) end)"
    );

    f.window.notifyResized(1000, 700);
    f.window.notifyMoved(3, 4);
    f.window.notifyFocusChanged(false);

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("rs=1000x700"));
    EXPECT_THAT(out, testing::HasSubstr("mv=3,4"));
    EXPECT_THAT(out, testing::HasSubstr("fc=false"));
}

TEST(Window, RenderEventCarriesDeltaTime) {
    Fixture f;
    f.run("Window.Render:Connect(function(dt) print('render=' .. dt) end)");
    f.window.notifyRender(0.5);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("render=0.5"));
}

TEST(WindowInput, KeyEventsCarryNameAndRepeatFlag) {
    Fixture f;
    f.run(
        "Window.KeyDown:Connect(function(k, r) print('kd=' .. k.Name .. ',' .. tostring(r)) end) "
        "Window.KeyUp:Connect(function(k) print('ku=' .. k.Name, k == Enum.Key.A) end)"
    );

    f.window.notifyKeyDown(input::keyboard::A, false);
    f.window.notifyKeyDown(input::keyboard::A, true);
    f.window.notifyKeyUp(input::keyboard::A);

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("kd=A,false"));
    EXPECT_THAT(out, testing::HasSubstr("kd=A,true"));
    EXPECT_THAT(out, testing::HasSubstr("ku=A\ttrue"));
}

TEST(WindowInput, TextInputEventCarriesUtf8) {
    Fixture f;
    f.run("Window.TextInput:Connect(function(t) print('t=' .. t) end)");

    f.window.notifyTextInput("한글🤑");

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("t=한글🤑"));
}

TEST(WindowInput, MouseEventsCarryPositionsAndButtons) {
    Fixture f;
    f.run(
        "Window.MouseMoved:Connect(function(x, y, dx, dy) print(`mm={x},{y},{dx},{dy}`) end) "
        "Window.MouseDown:Connect(function(b, x, y) print(`md={b},{x},{y}`) end) "
        "Window.MouseUp:Connect(function(b, x, y) print(`mu={b},{x},{y}`) end) "
        "Window.MouseWheel:Connect(function(dx, dy) print(`mw={dx},{dy}`) end) "
        "Window.MouseEntered:Connect(function() print('enter') end) "
        "Window.MouseLeft:Connect(function() print('leave') end)"
    );

    f.window.notifyMouseEntered();
    f.window.notifyMouseMoved(10, 20, 1, -2);
    f.window.notifyMouseDown(input::mouseButton::Left, 10, 20);
    f.window.notifyMouseUp(input::mouseButton::Right, 11, 21);
    f.window.notifyMouseWheel(0, 3);
    f.window.notifyMouseLeft();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("mm=10,20,1,-2"));
    EXPECT_THAT(out, testing::HasSubstr("md=Enum.MouseButton.Left,10,20"));
    EXPECT_THAT(out, testing::HasSubstr("mu=Enum.MouseButton.Right,11,21"));
    EXPECT_THAT(out, testing::HasSubstr("mw=0,3"));
    EXPECT_THAT(out, testing::HasSubstr("enter"));
    EXPECT_THAT(out, testing::HasSubstr("leave"));
}

TEST(WindowInput, PollingReadsBackend) {
    Fixture f;
    f.fake.keysDown = {input::keyboard::W, input::keyboard::LeftShift};
    f.fake.buttonsDown = {input::mouseButton::Middle};

    std::string out = f.run(
        "print(Window:IsKeyDown(Enum.Key.W), Window:IsKeyDown(Enum.Key.S), "
        "Window:IsKeyDown(Enum.Key.LeftShift))"
        "print(Window:IsMouseDown(Enum.MouseButton.Left), "
        "Window:IsMouseDown(Enum.MouseButton.Middle))"
        "print(Window.MouseX, Window.MouseY, Window.MouseInside)"
    );
    EXPECT_THAT(out, testing::HasSubstr("true\tfalse\ttrue"));
    EXPECT_THAT(out, testing::HasSubstr("false\ttrue"));
    EXPECT_THAT(out, testing::HasSubstr("12.5\t30\ttrue"));
}

TEST(WindowInput, WrongArgumentsAreScriptErrors) {
    Fixture f;
    EXPECT_THAT(f.error("Window:IsKeyDown(Enum.Key.Bogus)"), testing::HasSubstr("not a valid member of Enum.Key"));
    EXPECT_THAT(f.error("Window:IsKeyDown('W')"), testing::HasSubstr("Enum.Key expected, got string"));
    EXPECT_THAT(
        f.error("Window:IsMouseDown(Enum.Key.A)"),
        testing::HasSubstr("Enum.MouseButton expected, got Enum.Key.A")
    );
    EXPECT_THAT(f.error("Window:IsKeyDown({})"), testing::HasSubstr("Enum.Key expected, got table"));
}

TEST(WindowInput, MousePositionIsReadOnly) {
    Fixture f;
    EXPECT_THAT(f.error("Window.MouseX = 1"), testing::HasSubstr("read-only"));
    EXPECT_THAT(f.error("Window.MouseInside = true"), testing::HasSubstr("read-only"));
    EXPECT_THAT(f.error("Window.Fps = 1"), testing::HasSubstr("read-only"));
}

TEST(WindowInput, ModesWriteToBackend) {
    Fixture f;
    f.run("Window.TextInputEnabled = true Window.RelativeMouse = true Window.CursorVisible = false");
    EXPECT_TRUE(f.fake.text);
    EXPECT_TRUE(f.fake.relative);
    EXPECT_FALSE(f.fake.cursor);

    EXPECT_THAT(
        f.run("print(Window.TextInputEnabled, Window.RelativeMouse, Window.CursorVisible)"),
        testing::HasSubstr("true\ttrue\tfalse")
    );
}

TEST(WindowInput, ModesNeedDefaultLevelToWrite) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("Window.CursorVisible = false"), testing::HasSubstr("Cannot write"));
    EXPECT_TRUE(low.fake.cursor);
    EXPECT_THAT(low.run("print(Window:IsKeyDown(Enum.Key.A))"), testing::HasSubstr("false"));
}

TEST(Window, CloseWithoutHandlerClosesImmediately) {
    Fixture f;

    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, ClosedEventFiresOnceAfterClose) {
    Fixture f;

    f.run("Window.Closed:Connect(function() print('closedevent;') end)");
    f.window.requestClose();
    f.window.requestClose();

    std::string out = Fixture::pump();
    EXPECT_EQ(f.closeCalls, 1);
    EXPECT_NE(out.find("closedevent;"), std::string::npos);
    EXPECT_EQ(out.find("closedevent;"), out.rfind("closedevent;"));
}

TEST(Window, HandlerReturningFalseCancels) {
    Fixture f;

    f.run("Window:BindOnClose(function() print('asked') return false end)");

    EXPECT_THAT(f.request() + Fixture::pump(), testing::HasSubstr("asked"));
    EXPECT_EQ(f.closeCalls, 0);
    EXPECT_FALSE(f.window.closePending());
}

TEST(Window, HandlerReturningNothingOrTrueAllows) {
    {
        Fixture f;
        f.run("Window:BindOnClose(function() end)");
        f.window.requestClose();
        EXPECT_EQ(f.closeCalls, 1);
    }
    {
        Fixture f;
        f.run("Window:BindOnClose(function() return true end)");
        f.window.requestClose();
        EXPECT_EQ(f.closeCalls, 1);
    }
    {
        Fixture f;
        f.run("Window:BindOnClose(function() return nil end)");
        f.window.requestClose();
        EXPECT_EQ(f.closeCalls, 1);
    }
}

TEST(Window, HandlerErrorAllowsClose) {
    Fixture f;

    f.run("Window:BindOnClose(function() error('boom') end)");
    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, HandlerReceivesNoArgumentsAndKeepsSecurityLevel) {
    Fixture f(luau::SecurityType::eDefault);

    f.run("Window:BindOnClose(function(...) print('n=' .. select('#', ...)) printSecurityLevel() return false end)");
    std::string out = f.request() + Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("n=0"));
    EXPECT_THAT(out, testing::HasSubstr(std::format(
        "Current level: {}", static_cast<int>(luau::SecurityType::eDefault))));
}

TEST(Window, HandlerCanWaitBeforeAnswering) {
    Fixture f;

    f.run("Window:BindOnClose(function() task.wait(0.02) return false end)");
    f.window.requestClose();

    EXPECT_TRUE(f.window.closePending());
    EXPECT_EQ(f.closeCalls, 0);

    Fixture::pump();
    EXPECT_FALSE(f.window.closePending());
    EXPECT_EQ(f.closeCalls, 0);
}

TEST(Window, HandlerCanWaitAndThenAllow) {
    Fixture f;
    f.window.setCloseTimeout(10s);

    f.run("Window:BindOnClose(function() task.wait(0.02) return true end)");
    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 0);
    Fixture::pumpUntil([&] { return !f.window.closePending(); });
    EXPECT_FALSE(f.window.closePending());
    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, HandlerAllowAfterWaitDoesNotDependOnTimeout) {
    Fixture f;
    f.window.setCloseTimeout(10s);

    f.run("Window:BindOnClose(function() task.wait(0.02) end)");
    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 0);
    Fixture::pumpUntil([&] { return !f.window.closePending(); });
    EXPECT_FALSE(f.window.closePending());
    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, HandlerErrorAfterWaitAllowsClose) {
    Fixture f;
    f.window.setCloseTimeout(10s);

    f.run("Window:BindOnClose(function() task.wait(0.02) error('boom') end)");
    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 0);
    Fixture::pumpUntil([&] { return !f.window.closePending(); });
    EXPECT_FALSE(f.window.closePending());
    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, HandlerSurvivesBinderEnvironmentDestroyed) {
    Fixture f(luau::SecurityType::eDefault);

    f.holder.emplace(f.main, luau::SecurityType::ePlugin);
    luau::sandbox(*f.holder);
    f.runHere(
        "Window:BindOnClose(function() printSecurityLevel() return false end)"
    );
    f.holder.reset();
    f.freshEnv();

    std::string out = f.request() + Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr(std::format(
        "Current level: {}", static_cast<int>(luau::SecurityType::ePlugin))));
    EXPECT_EQ(f.closeCalls, 0);
    EXPECT_FALSE(f.window.closePending());
}

TEST(Window, UnbindWhilePendingKeepsCurrentRequest) {
    {
        Fixture f;
        f.window.setCloseTimeout(10s);

        f.run(
            "Window:BindOnClose(function() task.wait(0.02) return false end)"
        );
        f.window.requestClose();
        f.run("Window:BindOnClose(nil)");
        EXPECT_TRUE(f.window.closePending());

        Fixture::pumpUntil([&] { return !f.window.closePending(); });
        EXPECT_FALSE(f.window.closePending());
        EXPECT_EQ(f.closeCalls, 0);

        f.window.requestClose();
        EXPECT_EQ(f.closeCalls, 1);
    }
    {
        Fixture f;
        f.window.setCloseTimeout(10s);

        f.run("Window:BindOnClose(function() task.wait(10) return false end)");
        f.window.requestClose();
        f.run(
            "Window:BindOnClose(function() print('second;') return false end)"
        );
        EXPECT_TRUE(f.window.closePending());

        std::string out = f.request();
        EXPECT_THAT(out, testing::Not(testing::HasSubstr("second;")));
        EXPECT_FALSE(f.window.closePending());
        EXPECT_EQ(f.closeCalls, 1);
    }
}

TEST(Window, SecondRequestWhilePendingClosesImmediately) {
    Fixture f;

    f.run("Window:BindOnClose(function() task.wait(10) return false end)");
    f.window.requestClose();
    EXPECT_TRUE(f.window.closePending());

    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 1);
    EXPECT_FALSE(f.window.closePending());
}

TEST(Window, CloseInsideHandlerClosesRightAway) {
    Fixture f;

    f.run("Window:BindOnClose(function() Window:Close() return false end)");
    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, CancelThenCloseFromScriptAfterConfirm) {
    Fixture f;

    f.run(
        "dirty = true "
        "Window:BindOnClose(function() "
        "  if dirty then "
        "    task.spawn(function() task.wait(0.01) dirty = false Window:Close() end) "
        "    return false "
        "  end "
        "end)"
    );

    f.window.requestClose();
    EXPECT_EQ(f.closeCalls, 0);

    Fixture::pump();
    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, CloseForceSkipsHandler) {
    Fixture f;

    f.run("Window:BindOnClose(function() print('shouldnotask') return false end)");
    f.run("Window:Close(true)");

    EXPECT_EQ(f.closeCalls, 1);
    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("shouldnotask")));
}

TEST(Window, HandlerThatNeverFinishesTimesOut) {
    Fixture f;

    f.window.setCloseTimeout(50ms);
    f.run("Window:BindOnClose(function() coroutine.yield() return false end)");
    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 0);
    Fixture::pump();
    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, CancelledRequestCanBeAskedAgain) {
    Fixture f;

    f.run(
        "n = 0 "
        "Window:BindOnClose(function() "
        "  n = n + 1 "
        "  if n < 2 then return false end "
        "end)"
    );
    f.window.requestClose();
    EXPECT_EQ(f.closeCalls, 0);

    f.window.requestClose();
    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, UnbindClearsHandler) {
    Fixture f;

    f.run("Window:BindOnClose(function() return false end)");
    EXPECT_TRUE(f.window.closeHandlerBound());

    f.run("Window:BindOnClose(nil)");
    EXPECT_FALSE(f.window.closeHandlerBound());

    f.window.requestClose();
    EXPECT_EQ(f.closeCalls, 1);
}

TEST(Window, RebindReplacesHandler) {
    Fixture f;

    f.run("Window:BindOnClose(function() print('first;') return false end)");
    f.run("Window:BindOnClose(function() print('second;') return false end)");

    std::string out = f.request() + Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("second;"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("first;")));
}

TEST(Window, BindOnCloseRequiresFunction) {
    Fixture f;

    EXPECT_THAT(f.error("Window:BindOnClose(1)"), testing::HasSubstr("function expected"));
    EXPECT_THAT(f.error("Window:BindOnClose('x')"), testing::HasSubstr("function expected"));
}

TEST(Window, ClosingStateDropsHandlerAndPendingRequest) {
    FakeWindow fake;
    WindowObject window(fake);
    window.setCloseTimeout(200ms);
    int closes = 0;
    window.setOnClose([&] { closes++; });

    {
        luau::State main(luau::SecurityType::eDefault);
        luau::global::registerDefaultFunctions(*main);
        luau::library::registerDefaultLibraries(*main);
        luau::registerObject(*main, window.info());
        luau::sandbox(main);
        luau::Environment env(main);
        luau::sandbox(env);

        luau::run::runLuau(*env, "Window:BindOnClose(function() task.wait(60) return false end)");
        window.requestClose();
        EXPECT_TRUE(window.closePending());
    }

    EXPECT_FALSE(window.closeHandlerBound());
    EXPECT_FALSE(window.closePending());
    EXPECT_EQ(closes, 0);

    window.requestClose();
    EXPECT_EQ(closes, 1);
}

TEST(Window, DestroyedWindowDoesNotLeaveDanglingWork) {
    FakeWindow fake;
    {
        WindowObject window(fake);
        window.setCloseTimeout(50ms);

        luau::State main(luau::SecurityType::eDefault);
        luau::global::registerDefaultFunctions(*main);
        luau::library::registerDefaultLibraries(*main);
        luau::registerObject(*main, window.info());
        luau::sandbox(main);
        luau::Environment env(main);
        luau::sandbox(env);

        luau::run::runLuau(*env, "Window:BindOnClose(function() coroutine.yield() end)");
        window.requestClose();
    }

    EXPECT_FALSE(luau::TaskScheduler::getInstance().hasPending());
}

namespace {
    struct Thing {
        int calls = 0;
    };

    int thingGreet(lua_State* L) {
        auto* t = static_cast<Thing*>(luau::checkObjectInstance(L, 1, "Thing"));
        t->calls++;
        lua_pushstring(L, luaL_checkstring(L, 2));
        return 1;
    }
}

TEST(Window, MethodRejectsOtherObjectAsSelf) {
    FakeWindow fake;
    WindowObject window(fake);
    int closes = 0;
    window.setOnClose([&] { closes++; });
    Thing thing;
    luau::objRegInfo thingInfo{
        .name = "Thing",
        .instance = &thing,
        .methods = {luau::funcRegInfo{
            .name = "greet",
            .reqLevel = luau::SecurityType::eNone,
            .func = thingGreet
        }},
    };

    luau::State main(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*main);
    luau::library::registerDefaultLibraries(*main);
    luau::registerObject(*main, window.info());
    luau::registerObject(*main, thingInfo);
    luau::sandbox(main);
    luau::Environment env(main);
    luau::sandbox(env);

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        *env,
        "print('close=', pcall(Window.Close, Thing)) "
        "print('max=', pcall(Window.Maximize, Thing)) "
        "print('greet=', pcall(Thing.greet, Window, 'x'))"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("Window expected, got Thing"));
    EXPECT_THAT(out, testing::HasSubstr("Thing expected, got Window"));
    EXPECT_EQ(closes, 0);
    EXPECT_TRUE(fake.calls.empty());
    EXPECT_EQ(thing.calls, 0);
}

namespace {
    struct Spawned {
        FakeWindow fake;
        WindowObject object;
        explicit Spawned(const WindowObject::Spec& s)
            : object(fake) {
            fake.t = s.title;
            fake.w = s.width;
            fake.h = s.height;
            fake.isVisible = s.visible;
        }
    };

    struct MultiFixture {
        std::list<Spawned> spawned;
        luau::State main{luau::SecurityType::eDefault};
        std::optional<luau::Environment> holder;

        explicit MultiFixture(
            luau::SecurityType level = luau::SecurityType::eDefault
        )
            : main(level) {
            WindowObject::setFactory([this](const WindowObject::Spec& s) -> auto& {
                return spawned.emplace_back(s).object;
            });

            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::object::registerInstanceLibrary(*main);
            luau::sandbox(main);

            holder.emplace(main);
            luau::sandbox(*holder);
        }

        ~MultiFixture() { WindowObject::setFactory({}); }

        std::string run(const std::string& src) {
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(**holder, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }
    };
}

TEST(WindowNew, InstanceNewCreatesWindowsWithSpec) {
    MultiFixture f;
    f.run(R"(
        local a = Instance.new("Window", {
            Title = "A", Size = Vector2.new(320, 240.5), Visible = false,
        })
        local b = Instance.new("Window")
        print(a.Title, a.Size.X, b.Title, b.Size.Y)
    )");
    ASSERT_EQ(f.spawned.size(), 2u);
    Spawned& a = f.spawned.front();
    EXPECT_EQ(a.fake.t, "A");
    EXPECT_EQ(a.fake.w, 320);
    EXPECT_EQ(a.fake.h, 241);
    EXPECT_FALSE(a.fake.isVisible);
    EXPECT_TRUE(a.fake.calls.empty());
    EXPECT_EQ(f.spawned.back().fake.t, "Window");
    EXPECT_EQ(f.spawned.back().fake.w, 800);
    EXPECT_EQ(f.spawned.back().fake.h, 600);
    EXPECT_TRUE(f.spawned.back().fake.isVisible);
}

TEST(WindowNew, CreatedWindowsAreIndependent) {
    MultiFixture f;
    f.run(R"(
        local a = Instance.new("Window", { Title = "A" })
        local b = Instance.new("Window", { Title = "B" })
        a.Title = "A2"
        a.Resized:Connect(function(w, h) print("a", w, h) end)
        b.Resized:Connect(function(w, h) print("b", w, h) end)
        print(a ~= b)
    )");
    EXPECT_EQ(f.spawned.front().fake.t, "A2");
    EXPECT_EQ(f.spawned.back().fake.t, "B");

    f.spawned.front().object.notifyResized(5, 6);
    testing::internal::CaptureStdout();
    luau::TaskScheduler::getInstance().drain();
    EXPECT_THAT(
        testing::internal::GetCapturedStdout(), testing::EndsWith("a\t5\t6\n")
    );
}

TEST(WindowNew, InvalidCreationPropsCreateNothing) {
    MultiFixture f;
    for (const char* size :
         {"Vector2.new(0, 10)",
          "Vector2.new(10, -1)",
          "Vector2.new(0/0, 10)",
          "UDim2.fromOffset(10, 10)",
          "320"})
        EXPECT_THROW(
            f.run(std::format("Instance.new('Window', {{ Size = {} }})", size)),
            std::runtime_error
        );
    EXPECT_THROW(
        f.run("Instance.new('Window', { Title = 5 })"), std::runtime_error
    );
    EXPECT_THROW(
        f.run("Instance.new('Window', { Visible = 'no' })"), std::runtime_error
    );
    EXPECT_TRUE(f.spawned.empty());
}

TEST(WindowNew, FactoryFailureIsScriptError) {
    MultiFixture f;
    WindowObject::setFactory([](const WindowObject::Spec&) -> WindowObject& {
        throw std::runtime_error("no gpu");
    });
    EXPECT_THROW(f.run("Instance.new('Window')"), std::runtime_error);
}

TEST(WindowNew, WithoutFactoryIsScriptError) {
    MultiFixture f;
    WindowObject::setFactory({});
    EXPECT_THROW(f.run("Instance.new('Window')"), std::runtime_error);
}

TEST(WindowNew, WindowGlobalIsGone) {
    MultiFixture f;
    EXPECT_THAT(f.run("print(Window == nil)"), testing::HasSubstr("true"));
}

TEST(WindowNew, CreatingNeedsDefaultLevel) {
    MultiFixture f(luau::SecurityType::eUntrusted);
    EXPECT_THROW(f.run("Instance.new('Window')"), std::runtime_error);
    EXPECT_TRUE(f.spawned.empty());
}

TEST(WindowMenu, SetMenuBuildsTheTree) {
    Fixture f;
    f.run(R"(
        Window:SetMenu({
            { Title = "File", Items = {
                { Id = "open", Title = "Open", Shortcut = "Cmd+O" },
                { Separator = true },
                { Id = "grid", Title = "Grid", Check = true, Checked = true },
                { Title = "Recent", Items = {
                    { Id = "r1", Title = "One", Enabled = false },
                }},
            }},
            { Title = "Help", Items = {} },
        })
    )");

    ASSERT_TRUE(f.fake.menuSet);
    const menu::Menu& m = *f.fake.menuSet;
    ASSERT_EQ(m.items.size(), 2u);
    EXPECT_EQ(m.items[0].title, "File");
    EXPECT_EQ(m.items[0].kind, menu::Kind::Submenu);
    ASSERT_EQ(m.items[0].children.size(), 4u);
    EXPECT_EQ(m.items[0].children[0].id, "open");
    EXPECT_EQ(m.items[0].children[0].shortcut, "Cmd+O");
    EXPECT_EQ(m.items[0].children[1].kind, menu::Kind::Separator);
    EXPECT_EQ(m.items[0].children[2].kind, menu::Kind::Check);
    EXPECT_TRUE(m.items[0].children[2].checked);
    EXPECT_EQ(m.items[0].children[3].kind, menu::Kind::Submenu);
    EXPECT_FALSE(m.items[0].children[3].children[0].enabled);
    EXPECT_TRUE(m.items[1].children.empty());
}

TEST(WindowMenu, NilClearsTheMenu) {
    Fixture f;
    f.run("Window:SetMenu({ { Title = 'A', Items = { { Id = 'x', Title = 'X' } } } })");
    ASSERT_TRUE(f.fake.menuSet);

    f.run("Window:SetMenu(nil)");
    EXPECT_FALSE(f.fake.menuSet);
    EXPECT_EQ(f.fake.menuClears, 1);
}

TEST(WindowMenu, StructureErrorsAreScriptErrors) {
    Fixture f;
    auto err = [&](const char* body) {
        return f.error(std::string("Window:SetMenu(") + body + ")");
    };

    EXPECT_THAT(err("{ { Id = 'a', Title = 'A' } }"), testing::HasSubstr("top-level"));
    EXPECT_THAT(err("{ { Separator = true } }"), testing::HasSubstr("top-level"));
    EXPECT_THAT(err("{ 5 }"), testing::HasSubstr("menu[1] must be a table"));
    EXPECT_THAT(err("{ { Title = 3 } }"), testing::HasSubstr("menu[1].Title must be a string"));
    EXPECT_THAT(
        err("{ { Title = 'A', Items = { { Id = 'x', Title = 'X', Enabled = 'no' } } } }"),
        testing::HasSubstr("menu[1].Items[1].Enabled must be a boolean")
    );
    EXPECT_THAT(err("{ { Title = 'A', Items = 5 } }"), testing::HasSubstr("Items must be a table"));
    EXPECT_THAT(
        err("{ { Title = 'A', Items = { { Title = 'X' } } } }"),
        testing::HasSubstr("needs an Id")
    );
    EXPECT_THAT(
        err("{ { Title = 'A', Items = { { Id = 'x', Title = 'X' }, { Id = 'x', Title = 'Y' } } } }"),
        testing::HasSubstr("duplicate")
    );
    EXPECT_THAT(
        err("{ { Title = 'A', Id = 'sub', Items = {} } }"),
        testing::HasSubstr("submenu cannot have an Id")
    );
    EXPECT_THAT(
        err("{ { Title = 'A', Items = { { Id = 'x', Title = 'X', Shortcut = 'Ctrl+' } } } }"),
        testing::HasSubstr("invalid shortcut")
    );
    EXPECT_THAT(f.error("Window:SetMenu(5)"), testing::HasSubstr("table"));
    EXPECT_FALSE(f.fake.menuSet);
}

TEST(WindowMenu, NestingAndSizeAreLimited) {
    Fixture f;
    EXPECT_THAT(
        f.error(R"(
            local function nest(d)
                if d == 0 then return { Id = "leaf", Title = "Leaf" } end
                return { Title = "L" .. d, Items = { nest(d - 1) } }
            end
            Window:SetMenu({ nest(12) })
        )"),
        testing::HasSubstr("nest too deeply")
    );

    EXPECT_THAT(
        f.error(R"(
            local items = {}
            for i = 1, 600 do items[i] = { Id = "i" .. i, Title = "I" } end
            Window:SetMenu({ { Title = "Big", Items = items } })
        )"),
        testing::HasSubstr("too many entries")
    );
}

TEST(WindowMenu, SetMenuItemPassesOnlyGivenProps) {
    Fixture f;
    f.run(R"(
        Window:SetMenuItem("a", { Enabled = false })
        Window:SetMenuItem("b", { Checked = true, Title = "Bee" })
        Window:SetMenuItem("c", {})
    )");

    ASSERT_EQ(f.fake.menuUpdates.size(), 3u);
    EXPECT_EQ(f.fake.menuUpdates[0], "a:-:off:-");
    EXPECT_EQ(f.fake.menuUpdates[1], "b:Bee:-:yes");
    EXPECT_EQ(f.fake.menuUpdates[2], "c:-:-:-");
}

TEST(WindowMenu, SetMenuItemErrors) {
    Fixture f;
    EXPECT_THAT(f.error("Window:SetMenuItem('bogus', {})"), testing::HasSubstr("unknown menu item"));
    EXPECT_THAT(f.error("Window:SetMenuItem('a', { Enabled = 1 })"), testing::HasSubstr("props.Enabled must be a boolean"));
    EXPECT_THAT(f.error("Window:SetMenuItem('a')"), testing::HasSubstr("table"));
    EXPECT_THAT(f.error("Window:SetMenuItem({}, {})"), testing::HasSubstr("string"));
}

TEST(WindowMenu, ClickEventCarriesIdAndCheckedState) {
    Fixture f;
    f.run("Window.MenuClicked:Connect(function(id, checked) print('mc=' .. id .. ',' .. tostring(checked)) end)");

    f.window.notifyMenuClicked("open", false);
    f.window.notifyMenuClicked("grid", true);

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("mc=open,false"));
    EXPECT_THAT(out, testing::HasSubstr("mc=grid,true"));
}

TEST(WindowMenu, NeedsDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("Window:SetMenu({})"), testing::HasSubstr("Cannot access"));
    EXPECT_THAT(low.error("Window:SetMenuItem('a', {})"), testing::HasSubstr("Cannot access"));
}

TEST(WindowMenu, MenuBarHeightAndKindComeFromTheBackend) {
    Fixture f;
    std::string out = f.run("print(Window.MenuBarHeight, Window.MenuBarKind)");
    EXPECT_THAT(out, testing::HasSubstr("0\tEnum.MenuBarKind.Native"));

    f.fake.barHeight = 26;
    f.fake.barKind = MenuBarKind::Virtual;
    out = f.run("print(Window.MenuBarHeight, Window.MenuBarKind == Enum.MenuBarKind.Virtual)");
    EXPECT_THAT(out, testing::HasSubstr("26\ttrue"));

    f.fake.barKind = MenuBarKind::None;
    EXPECT_THAT(f.run("print(Window.MenuBarKind.Name)"), testing::HasSubstr("None"));
}

TEST(WindowMenu, MenuBarHeightAndKindAreReadOnly) {
    Fixture f;
    EXPECT_THAT(f.error("Window.MenuBarHeight = 10"), testing::HasSubstr("read-only"));
    EXPECT_THAT(f.error("Window.MenuBarKind = Enum.MenuBarKind.Native"), testing::HasSubstr("read-only"));
}

TEST(WindowMenu, WindowWithoutAMenuHasNoneSetAndCanReadTheBarProps) {
    Fixture f;
    f.run("local h = Window.MenuBarHeight local k = Window.MenuBarKind");
    EXPECT_FALSE(f.fake.menuSet);
    EXPECT_EQ(f.fake.menuClears, 0);
}

TEST(WindowMenu, MenuBarPropsAreReadableAtAnyLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.run("print(Window.MenuBarKind)"), testing::HasSubstr("Native"));
}

TEST(WindowInfo, IsClosedFollowsAcceptedCloseAndBackend) {
    Fixture f;
    EXPECT_THAT(f.run("print(Window.IsClosed)"), testing::HasSubstr("false"));

    f.window.requestClose(true);
    EXPECT_THAT(f.run("print(Window.IsClosed)"), testing::HasSubstr("true"));
}

TEST(WindowInfo, IsClosedIsTrueWhenBackendIsGone) {
    Fixture f;
    f.fake.isClosedFlag = true;
    EXPECT_THAT(f.run("print(Window.IsClosed)"), testing::HasSubstr("true"));
}

TEST(WindowInfo, ReportsDensityDisplayAndMaximized) {
    Fixture f;
    f.fake.isMaximized = true;
    f.fake.density = 1.5f;
    f.fake.display = 3;
    EXPECT_THAT(
        f.run("print(Window.Maximized, Window.PixelDensity, Window.DisplayId)"),
        testing::HasSubstr("true\t1.5\t3")
    );
}

TEST(WindowInfo, DensityDisplayAndMaximizedAreReadOnly) {
    Fixture f;
    EXPECT_THAT(f.error("Window.Maximized = true"), testing::HasSubstr("read"));
    EXPECT_THAT(f.error("Window.PixelDensity = 2"), testing::HasSubstr("read"));
    EXPECT_THAT(f.error("Window.IsClosed = true"), testing::HasSubstr("read"));
}

TEST(WindowAttributes, AlwaysOnTopOpacityAndMinSizeWriteThrough) {
    Fixture f;
    f.run("Window.AlwaysOnTop = true Window.Opacity = 0.5 Window.MinSize = Vector2.new(200, 100)");
    EXPECT_TRUE(f.fake.onTop);
    EXPECT_FLOAT_EQ(f.fake.alpha, 0.5f);
    EXPECT_EQ(f.fake.minW, 200);
    EXPECT_EQ(f.fake.minH, 100);

    EXPECT_THAT(
        f.run("print(Window.AlwaysOnTop, Window.Opacity, Window.MinSize.X, Window.MinSize.Y)"),
        testing::HasSubstr("true\t0.5\t200\t100")
    );

    f.run("Window.MinSize = Vector2.new(0, 0)");
    EXPECT_EQ(f.fake.minW, 0);
    EXPECT_EQ(f.fake.minH, 0);
}

TEST(WindowAttributes, RejectsOutOfRangeValues) {
    Fixture f;
    EXPECT_THAT(f.error("Window.Opacity = 1.5"), testing::HasSubstr("between 0 and 1"));
    EXPECT_THAT(f.error("Window.Opacity = -0.1"), testing::HasSubstr("between 0 and 1"));
    EXPECT_THAT(f.error("Window.MinSize = Vector2.new(-1, 0)"), testing::HasSubstr("MinSize"));
    EXPECT_THAT(f.error("Window.MinSize = Vector2.new(0, -1)"), testing::HasSubstr("MinSize"));
}

TEST(WindowAttributes, WritesNeedDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("Window.AlwaysOnTop = true"), testing::HasSubstr("Cannot write property"));
}

TEST(WindowMenuQuery, ReturnsTitleEnabledAndCheckedState) {
    Fixture f;
    f.run(R"(Window:SetMenu({
        {Title = "File", Items = {
            {Id = "open", Title = "Open", Shortcut = "CmdOrCtrl+O", Enabled = false},
            {Id = "grid", Title = "Grid", Check = true, Checked = true},
        }},
    }))");

    EXPECT_THAT(
        f.run("local m = Window:GetMenuItem('open') print(m.Title, m.Enabled, m.Check, m.Checked, m.Shortcut)"),
        testing::HasSubstr("Open\tfalse\tfalse\tfalse\tCmdOrCtrl+O")
    );
    EXPECT_THAT(
        f.run("local m = Window:GetMenuItem('grid') print(m.Check, m.Checked)"),
        testing::HasSubstr("true\ttrue")
    );
}

TEST(WindowMenuQuery, UnknownIdOrNoMenuIsNil) {
    Fixture f;
    EXPECT_THAT(f.run("print(Window:GetMenuItem('x'))"), testing::HasSubstr("nil"));

    f.run(R"(Window:SetMenu({{Title = "File", Items = {{Id = "a", Title = "A"}}}}))");
    EXPECT_THAT(f.run("print(Window:GetMenuItem('nope'))"), testing::HasSubstr("nil"));
}

TEST(WindowEvents, KeyEventsCarryModifiers) {
    Fixture f;
    f.run(R"(
        Window.KeyDown:Connect(function(k, rep, mods) print('kd=' .. k.Name .. ',' .. tostring(rep) .. ',' .. mods) end)
        Window.KeyUp:Connect(function(k, mods) print('ku=' .. k.Name .. ',' .. mods) end)
    )");

    f.window.notifyKeyDown(input::keyboard::S, false, "Ctrl+Shift");
    f.window.notifyKeyDown(input::keyboard::A, false);
    f.window.notifyKeyUp(input::keyboard::S, "Ctrl");

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("kd=S,false,Ctrl+Shift"));
    EXPECT_THAT(out, testing::HasSubstr("kd=A,false,\n"));
    EXPECT_THAT(out, testing::HasSubstr("ku=S,Ctrl"));
}

TEST(WindowEvents, FileDroppedCarriesPathAndPosition) {
    Fixture f;
    f.run("Window.FileDropped:Connect(function(path, x, y) print('drop=' .. path .. ',' .. x .. ',' .. y) end)");
    f.window.notifyFileDropped("/tmp/a b.txt", 10.5f, 20.0f);

    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("drop=/tmp/a b.txt,10.5,20"));
}

TEST(WindowInfo, ReadingAClosedWindowIsACatchableScriptError) {
    Fixture f;
    f.fake.gone = true;

    EXPECT_THAT(f.error("print(Window.Title)"), testing::HasSubstr("window has been closed"));
    EXPECT_THAT(f.error("Window.Size = Vector2.new(5, 5)"), testing::HasSubstr("window has been closed"));
    EXPECT_THAT(
        f.run("print('ok=' .. tostring(pcall(function() return Window.Size end)))"),
        testing::HasSubstr("ok=false")
    );
    EXPECT_THAT(f.run("print(Window.IsClosed)"), testing::HasSubstr("true"));
}

TEST(Window, CancelledCloseLeavesTheWindowOpen) {
    Fixture f;
    f.run("Window:BindOnClose(function() return false end)");
    f.window.requestClose();

    EXPECT_EQ(f.closeCalls, 0);
    EXPECT_THAT(f.run("print(Window.IsClosed)"), testing::HasSubstr("false"));
}

TEST(Window, ForceCloseFromScriptWhileHandlerIsPendingClosesNow) {
    Fixture f;
    f.window.setCloseTimeout(10s);
    f.run("Window:BindOnClose(function() task.wait(10) return false end)");
    f.window.requestClose();
    ASSERT_TRUE(f.window.closePending());

    f.run("Window:Close(true)");
    EXPECT_EQ(f.closeCalls, 1);
    EXPECT_FALSE(f.window.closePending());
    EXPECT_THAT(f.run("print(Window.IsClosed)"), testing::HasSubstr("true"));
}

TEST(Window, AnswerAfterTimeoutIsIgnored) {
    Fixture f;
    f.window.setCloseTimeout(30ms);
    f.run("Window:BindOnClose(function() task.wait(0.15) print('late;') return false end)");
    f.window.requestClose();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("late;"));
    EXPECT_EQ(f.closeCalls, 1);
    EXPECT_FALSE(f.window.closePending());
}

TEST(Window, CloseAfterAcceptedDoesNotAskAgain) {
    Fixture f;
    f.run("n = 0 Window:BindOnClose(function() n = n + 1 print('ask' .. n) end)");

    std::string out = f.request() + f.request() + f.request(true);
    EXPECT_EQ(f.closeCalls, 1);
    EXPECT_THAT(out, testing::HasSubstr("ask1"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("ask2")));
}

TEST(WindowTouch, GetTouchesBuildsTables) {
    Fixture f;
    f.fake.fingers = {{7, 100, 50, 0.5f}, {9, 10.5f, 20, 1}};
    EXPECT_THAT(
        f.run(R"(
            local t = Window:GetTouches()
            print(#t, t[1].Id, t[1].X, t[1].Y, t[1].Pressure, t[2].Id, t[2].X)
        )"),
        testing::HasSubstr("2\t7\t100\t50\t0.5\t9\t10.5")
    );
    f.fake.fingers.clear();
    EXPECT_THAT(f.run("print(#Window:GetTouches())"), testing::HasSubstr("0"));
}

TEST(WindowTouch, GetTouchesOnAClosedWindowIsAScriptError) {
    Fixture f;
    f.fake.gone = true;
    EXPECT_THAT(f.error("Window:GetTouches()"), testing::HasSubstr("closed"));
}

TEST(WindowTouch, TouchAndPenEventsCarryTheirArguments) {
    Fixture f;
    f.run(R"(
        Window.TouchDown:Connect(function(...) print('td', select('#', ...), ...) end)
        Window.TouchMoved:Connect(function(...) print('tm', select('#', ...), ...) end)
        Window.TouchUp:Connect(function(...) print('tu', select('#', ...), ...) end)
        Window.PenDown:Connect(function(...) print('pd', select('#', ...), ...) end)
        Window.PenMoved:Connect(function(...) print('pm', select('#', ...), ...) end)
        Window.PenUp:Connect(function(...) print('pu', select('#', ...), ...) end)
    )");

    f.window.notifyTouchDown(3, 400, 150, 0.75f);
    f.window.notifyTouchMoved(3, 200, 300, -200, -0.0f, 0.5f);
    f.window.notifyTouchUp(3, 200, 300);
    f.window.notifyPenDown(10, 20, 0.5f, true);
    f.window.notifyPenMoved(12, 22, 0.25f, 45, -0.0f);
    f.window.notifyPenUp(13, 23);

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("td\t4\t3\t400\t150\t0.75"));
    EXPECT_THAT(out, testing::HasSubstr("tm\t6\t3\t200\t300\t-200\t0\t0.5"));
    EXPECT_THAT(out, testing::HasSubstr("tu\t3\t3\t200\t300"));
    EXPECT_THAT(out, testing::HasSubstr("pd\t4\t10\t20\t0.5\ttrue"));
    EXPECT_THAT(out, testing::HasSubstr("pm\t5\t12\t22\t0.25\t45\t0"));
    EXPECT_THAT(out, testing::HasSubstr("pu\t2\t13\t23"));
}

TEST(WindowTouch, UntrustedScriptsCanPollAndListen) {
    Fixture low(luau::SecurityType::eUntrusted);
    low.fake.fingers = {{1, 5, 6, 1}};
    EXPECT_THAT(
        low.run("Window.TouchDown:Connect(function(id) print('touch', id) end) print('n=' .. #Window:GetTouches())"),
        testing::HasSubstr("n=1")
    );
    low.window.notifyTouchDown(1, 5, 6, 1);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("touch\t1"));
}
