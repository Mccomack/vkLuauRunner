#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import projinfo;

using namespace std::chrono_literals;
using luau::object::EngineObject;
using luau::object::DisplayInfo;
using luau::object::LuauEngine;
using luau::object::Theme;

namespace {
    struct FakeBackend : LuauEngine {
        int quits = 0;
        std::vector<DisplayInfo> shown;
        std::string clip = "initial";
        Theme themeName = Theme::Dark;
        double dt = 0.016;
        std::vector<std::string> argList{"--a", "b"};
        std::string data = "/data";

        void quit() override { quits++; }
        std::vector<DisplayInfo> displays() const override { return shown; }
        std::string clipboard() const override { return clip; }
        void setClipboard(const std::string& t) override { clip = t; }
        Theme theme() const override { return themeName; }
        double deltaTime() const override { return dt; }
        std::vector<std::string> args() const override { return argList; }
        std::string dataPath() const override { return data; }
    };

    struct Fixture {
        FakeBackend fake;
        std::unique_ptr<luau::State> main;

        explicit Fixture(luau::SecurityType level = luau::SecurityType::eDefault)
            : main(std::make_unique<luau::State>(level)) {
            luau::global::registerDefaultFunctions(**main);
            luau::registerEnum(**main);
            luau::object::engine(**main).setBackend(&fake);
            luau::object::registerEngine(**main);
            luau::sandbox(*main);
        }

        EngineObject& engine() { return luau::object::engine(**main); }

        std::string run(const std::string& src) {
            luau::Environment env(*main);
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
}

TEST(EngineBackend, ExposesProjectInformation) {
    Fixture f;
    std::string out = f.run("print(engine.Name, engine.Version, engine.GitHash, engine.IsDebug)");
    EXPECT_THAT(out, testing::HasSubstr(std::string(project::name)));
    EXPECT_THAT(out, testing::HasSubstr(project::version));
    EXPECT_THAT(out, testing::HasSubstr(project::gitHash));
    EXPECT_THAT(out, testing::HasSubstr(project::isDebugBuild ? "true" : "false"));
}

TEST(EngineBackend, ReadsLiveValuesFromBackend) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(engine.DeltaTime, engine.Theme, engine.DataPath)"),
        testing::HasSubstr("0.016\tEnum.Theme.Dark\t/data")
    );

    f.fake.themeName = Theme::Light;
    EXPECT_THAT(
        f.run("print(engine.Theme == Enum.Theme.Light)"),
        testing::HasSubstr("true")
    );
}

TEST(EngineBackend, InformationIsReadOnly) {
    Fixture f;
    for (const char* name : {"Name", "Version", "DeltaTime", "Theme", "IsDebug", "DataPath", "GitHash"})
        EXPECT_THAT(
            f.error(std::string("engine.") + name + " = 1"),
            testing::HasSubstr("read")
        ) << name;
}

TEST(EngineBackend, QuitCallsBackend) {
    Fixture f;
    f.run("engine:Quit()");
    EXPECT_EQ(f.fake.quits, 1);
}

TEST(EngineBackend, QuitNeedsDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("engine:Quit()"), testing::HasSubstr("Cannot access"));
    EXPECT_EQ(low.fake.quits, 0);
}

TEST(EngineBackend, ClipboardReadsAndWrites) {
    Fixture f;
    EXPECT_THAT(f.run("print(engine.Clipboard)"), testing::HasSubstr("initial"));

    f.run("engine.Clipboard = 'copied'");
    EXPECT_EQ(f.fake.clip, "copied");
}

TEST(EngineBackend, ClipboardNeedsDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("print(engine.Clipboard)"), testing::HasSubstr("Cannot read property"));
    EXPECT_THAT(low.error("engine.Clipboard = 'x'"), testing::HasSubstr("Cannot write property"));
    EXPECT_EQ(low.fake.clip, "initial");
}

TEST(EngineBackend, GetDisplaysBuildsTables) {
    Fixture f;
    DisplayInfo d;
    d.id = 7;
    d.name = "Main";
    d.width = 2560;
    d.height = 1440;
    d.usableY = 25;
    d.usableHeight = 1415;
    d.refreshRate = 120;
    d.scale = 2;
    d.primary = true;
    f.fake.shown = {d, DisplayInfo{}};

    std::string out = f.run(R"(
        local list = engine:GetDisplays()
        local m = list[1]
        print(#list, m.Id, m.Name, m.Size.X, m.Size.Y, m.UsablePosition.Y, m.UsableSize.Y, m.RefreshRate, m.Scale, m.Primary)
        print(list[2].Primary)
    )");
    EXPECT_THAT(out, testing::HasSubstr("2\t7\tMain\t2560\t1440\t25\t1415\t120\t2\ttrue"));
    EXPECT_THAT(out, testing::HasSubstr("false"));
}

TEST(EngineBackend, GetDisplaysIsEmptyWithoutDisplays) {
    Fixture f;
    EXPECT_THAT(f.run("print(#engine:GetDisplays())"), testing::HasSubstr("0"));
}

TEST(EngineBackend, GetArgsReturnsList) {
    Fixture f;
    EXPECT_THAT(
        f.run("local a = engine:GetArgs() print(#a, a[1], a[2])"),
        testing::HasSubstr("2\t--a\tb")
    );
    f.fake.argList.clear();
    EXPECT_THAT(f.run("print(#engine:GetArgs())"), testing::HasSubstr("0"));
}

TEST(EngineBackend, FrameEventCarriesDeltaTime) {
    Fixture f;
    f.run("engine.Frame:Connect(function(dt) print('dt=' .. dt) end)");
    f.engine().notifyFrame(0.25);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("dt=0.25"));
}

TEST(EngineBackend, ThemeChangedEventCarriesName) {
    Fixture f;
    f.run(
        "engine.ThemeChanged:Connect(function(t) "
        "print('theme=' .. t.Name, t == Enum.Theme.Light) end)"
    );
    f.engine().notifyThemeChanged(Theme::Light);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("theme=Light\ttrue"));
}

TEST(EngineBackend, UntrustedScriptsCanReadInfoAndQueryLists) {
    Fixture low(luau::SecurityType::eUntrusted);
    low.fake.shown = {DisplayInfo{}};

    EXPECT_THAT(
        low.run("print(engine.Theme, #engine:GetDisplays(), #engine:GetArgs())"),
        testing::HasSubstr("Enum.Theme.Dark\t1\t2")
    );
}

TEST(EngineBackend, ClipboardDenialLeavesNoPartialEffect) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(
        low.run("print('ok=' .. tostring(pcall(function() engine.Clipboard = 'x' end)))"),
        testing::HasSubstr("ok=false")
    );
    EXPECT_EQ(low.fake.clip, "initial");
}

TEST(EngineBackend, EventsPassExactlyOneArgument) {
    Fixture f;
    f.run(
        "engine.Frame:Connect(function(...) print('frame#' .. select('#', ...)) end) "
        "engine.ThemeChanged:Connect(function(...) print('theme#' .. select('#', ...)) end)"
    );
    f.engine().notifyFrame(0.5);
    f.engine().notifyThemeChanged(Theme::Dark);

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("frame#1"));
    EXPECT_THAT(out, testing::HasSubstr("theme#1"));
}

TEST(EngineBackend, DisplaysAreFreshTablesEachCall) {
    Fixture f;
    DisplayInfo d;
    d.name = "A";
    f.fake.shown = {d};

    EXPECT_THAT(
        f.run("local a = engine:GetDisplays() a[1].Name = 'changed' print(engine:GetDisplays()[1].Name)"),
        testing::HasSubstr("A")
    );
}

TEST(EngineBackend, ReadsInsideALoadedClosureAreNotFrozen) {
    Fixture f;
    f.run("engine.Frame:Connect(function() print('dt=' .. engine.DeltaTime) end)");

    f.fake.dt = 0.5;
    f.engine().notifyFrame(0);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("dt=0.5"));

    f.fake.dt = 0.25;
    f.engine().notifyFrame(0);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("dt=0.25"));
}

TEST(EngineBackend, KeepsGetServiceAndHasNoAppGlobal) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(engine:GetService('Log') ~= nil, App, typeof(engine))"),
        testing::HasSubstr("true\tnil\tEngine")
    );
}

TEST(EngineBackend, MethodsRejectOtherSelf) {
    Fixture f;
    EXPECT_THAT(
        f.error("engine.Quit(engine:GetService('Log'))"),
        testing::HasSubstr("Engine expected")
    );
    EXPECT_EQ(f.fake.quits, 0);
}

TEST(EngineBackend, BackendCanBeAttachedAfterRegistrationAndSandbox) {
    FakeBackend fake;
    luau::State main(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*main);
    luau::object::addService(*main, luau::service::logInfo());
    luau::sandbox(main);
    luau::object::engine(*main).setBackend(&fake);

    luau::Environment env(main);
    luau::sandbox(env);
    testing::internal::CaptureStdout();
    luau::run::runLuau(*env, "print(#engine:GetArgs(), engine:GetService('Log') ~= nil)");
    EXPECT_THAT(testing::internal::GetCapturedStdout(), testing::HasSubstr("2\ttrue"));
}

TEST(EngineBackend, WithoutBackendAppMembersAreScriptErrors) {
    luau::State main(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*main);
    luau::object::registerEngine(*main);
    luau::sandbox(main);

    luau::Environment env(main);
    luau::sandbox(env);
    testing::internal::CaptureStdout();
    luau::run::runLuau(*env, R"(
        for _, f in {
            function() engine:Quit() end,
            function() return engine:GetDisplays() end,
            function() return engine:GetArgs() end,
            function() return engine:SetAboutMenuItem("x") end,
            function() return engine.DeltaTime end,
            function() return engine.Theme end,
            function() return engine.DataPath end,
            function() return engine.Clipboard end,
        } do
            local ok, err = pcall(f)
            print(ok, string.find(tostring(err), "engine has no app backend", 1, true) ~= nil)
        end
        print("name=" .. engine.Name, engine:GetService("Log") ~= nil)
    )");
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("true\tfalse")));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("true\ttrue")));
    EXPECT_THAT(out, testing::HasSubstr("name="));
}
