#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::object::LuauWindow;
using luau::object::WindowObject;

namespace {
    struct FakeWindow : LuauWindow {
        std::string t = "Window";
        int w = 800, h = 600, px = 10, py = 20;
        int pw = 1600, ph = 1200;
        bool isResizable = true, isVisible = true, isMinimized = false,
             isFocused = true;
        std::string m = "Windowed";
        int fps = 60;
        std::vector<std::string> calls;

        std::string title() const override { return t; }
        void setTitle(const std::string& v) override { t = v; calls.push_back("title"); }
        std::pair<int, int> size() const override { return {w, h}; }
        void setSize(int a, int b) override { w = a; h = b; calls.push_back("size"); }
        std::pair<int, int> pixelSize() const override { return {pw, ph}; }
        std::pair<int, int> position() const override { return {px, py}; }
        void setPosition(int a, int b) override { px = a; py = b; calls.push_back("pos"); }
        bool resizable() const override { return isResizable; }
        void setResizable(bool v) override { isResizable = v; }
        std::string mode() const override { return m; }
        void setMode(const std::string& v) override { m = v; }
        bool visible() const override { return isVisible; }
        void setVisible(bool v) override { isVisible = v; }
        bool minimized() const override { return isMinimized; }
        bool focused() const override { return isFocused; }
        void maximize() override { calls.push_back("maximize"); }
        void restore() override { calls.push_back("restore"); }
        void minimize() override { calls.push_back("minimize"); }
        void focus() override { calls.push_back("focus"); }
        int fpsLimit() const override { return fps; }
        void setFpsLimit(int v) override { fps = v; }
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
        "print('v=' .. Window.Title .. ',' .. Window.Width .. 'x' .. Window.Height "
        ".. ',' .. Window.X .. ',' .. Window.Y .. ',' .. Window.Mode .. ',' .. "
        "tostring(Window.Resizable) .. ',' .. tostring(Window.Visible))"
    );

    EXPECT_THAT(out, testing::HasSubstr("v=Window,800x600,10,20,Windowed,true,true"));
}

TEST(Window, ReadsAreLiveNotCached) {
    Fixture f;

    f.freshEnv();
    luau::run::runLuau(**f.holder, "print('a=' .. Window.Width)");
    f.fake.w = 1024;

    EXPECT_THAT(f.run("print('b=' .. Window.Width)"), testing::HasSubstr("b=1024"));
}

TEST(Window, WritesGoToBackend) {
    Fixture f;

    f.run(
        "Window.Title = 'Hello' Window.Width = 1280 Window.Height = 720 "
        "Window.X = 5 Window.Y = 6 Window.Resizable = false "
        "Window.Mode = 'Fullscreen' Window.Visible = false"
    );

    EXPECT_EQ(f.fake.t, "Hello");
    EXPECT_EQ(f.fake.w, 1280);
    EXPECT_EQ(f.fake.h, 720);
    EXPECT_EQ(f.fake.px, 5);
    EXPECT_EQ(f.fake.py, 6);
    EXPECT_FALSE(f.fake.isResizable);
    EXPECT_EQ(f.fake.m, "Fullscreen");
    EXPECT_FALSE(f.fake.isVisible);
}

TEST(Window, FpsLimitReadsAndWritesBackend) {
    Fixture f;

    EXPECT_THAT(f.run("print('f=' .. Window.FpsLimit)"), testing::HasSubstr("f=60"));

    f.run("Window.FpsLimit = 144");
    EXPECT_EQ(f.fake.fps, 144);

    f.run("Window.FpsLimit = 0");
    EXPECT_EQ(f.fake.fps, 0);
}

TEST(Window, NegativeFpsLimitIsScriptError) {
    Fixture f;

    EXPECT_THAT(f.error("Window.FpsLimit = -1"), testing::HasSubstr("0 or greater"));
    EXPECT_EQ(f.fake.fps, 60);
}

TEST(Window, SizeChangesKeepTheOtherDimension) {
    Fixture f;

    f.run("Window.Width = 900");
    EXPECT_EQ(f.fake.w, 900);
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

    EXPECT_THAT(f.error("Window.Mode = 'Sideways'"), testing::HasSubstr("invalid window mode"));
    EXPECT_THAT(f.error("Window.Width = 0"), testing::HasSubstr("greater than 0"));
    EXPECT_THAT(f.error("Window.Height = -5"), testing::HasSubstr("greater than 0"));
    EXPECT_THAT(f.error("Window.Width = 'wide'"), testing::HasSubstr("number expected"));
    EXPECT_THAT(f.error("Window.Title = {}"), testing::HasSubstr("string expected"));
    EXPECT_EQ(f.fake.m, "Windowed");
    EXPECT_EQ(f.fake.w, 800);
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
