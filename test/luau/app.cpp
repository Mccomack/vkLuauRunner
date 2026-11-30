#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import projinfo;

using namespace std::chrono_literals;
using luau::object::AppObject;
using luau::object::DisplayInfo;
using luau::object::LuauApp;

namespace {
    struct FakeApp : LuauApp {
        int quits = 0;
        std::vector<DisplayInfo> shown;
        std::string clip = "initial";
        std::string themeName = "Dark";
        int framesPerSecond = 59;
        double dt = 0.016;
        std::vector<std::string> argList{"--a", "b"};
        std::string data = "/data";

        void quit() override { quits++; }
        std::vector<DisplayInfo> displays() const override { return shown; }
        std::string clipboard() const override { return clip; }
        void setClipboard(const std::string& t) override { clip = t; }
        std::string theme() const override { return themeName; }
        int fps() const override { return framesPerSecond; }
        double deltaTime() const override { return dt; }
        std::vector<std::string> args() const override { return argList; }
        std::string dataPath() const override { return data; }
    };

    struct Fixture {
        FakeApp fake;
        AppObject app{fake};
        std::unique_ptr<luau::State> main;

        explicit Fixture(luau::SecurityType level = luau::SecurityType::eDefault)
            : main(std::make_unique<luau::State>(level)) {
            luau::global::registerDefaultFunctions(**main);
            luau::registerObject(**main, app.info());
            luau::sandbox(*main);
        }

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

TEST(App, ExposesProjectInformation) {
    Fixture f;
    std::string out = f.run("print(App.Name, App.Version, App.GitHash, App.IsDebug)");
    EXPECT_THAT(out, testing::HasSubstr(std::string(project::name)));
    EXPECT_THAT(out, testing::HasSubstr(project::version));
    EXPECT_THAT(out, testing::HasSubstr(project::gitHash));
    EXPECT_THAT(out, testing::HasSubstr(project::isDebugBuild ? "true" : "false"));
}

TEST(App, ReadsLiveValuesFromBackend) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(App.Fps, App.DeltaTime, App.Theme, App.DataPath)"),
        testing::HasSubstr("59\t0.016\tDark\t/data")
    );

    f.fake.framesPerSecond = 30;
    f.fake.themeName = "Light";
    EXPECT_THAT(f.run("print(App.Fps, App.Theme)"), testing::HasSubstr("30\tLight"));
}

TEST(App, InformationIsReadOnly) {
    Fixture f;
    for (const char* name : {"Name", "Version", "Fps", "DeltaTime", "Theme", "IsDebug", "DataPath", "GitHash"})
        EXPECT_THAT(
            f.error(std::string("App.") + name + " = 1"),
            testing::HasSubstr("read")
        ) << name;
}

TEST(App, QuitCallsBackend) {
    Fixture f;
    f.run("App:Quit()");
    EXPECT_EQ(f.fake.quits, 1);
}

TEST(App, QuitNeedsDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("App:Quit()"), testing::HasSubstr("Cannot access"));
    EXPECT_EQ(low.fake.quits, 0);
}

TEST(App, ClipboardReadsAndWrites) {
    Fixture f;
    EXPECT_THAT(f.run("print(App.Clipboard)"), testing::HasSubstr("initial"));

    f.run("App.Clipboard = 'copied'");
    EXPECT_EQ(f.fake.clip, "copied");
}

TEST(App, ClipboardNeedsDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("print(App.Clipboard)"), testing::HasSubstr("Cannot read property"));
    EXPECT_THAT(low.error("App.Clipboard = 'x'"), testing::HasSubstr("Cannot write property"));
    EXPECT_EQ(low.fake.clip, "initial");
}

TEST(App, GetDisplaysBuildsTables) {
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
        local list = App:GetDisplays()
        local m = list[1]
        print(#list, m.Id, m.Name, m.Width, m.Height, m.UsableY, m.UsableHeight, m.RefreshRate, m.Scale, m.Primary)
        print(list[2].Primary)
    )");
    EXPECT_THAT(out, testing::HasSubstr("2\t7\tMain\t2560\t1440\t25\t1415\t120\t2\ttrue"));
    EXPECT_THAT(out, testing::HasSubstr("false"));
}

TEST(App, GetDisplaysIsEmptyWithoutDisplays) {
    Fixture f;
    EXPECT_THAT(f.run("print(#App:GetDisplays())"), testing::HasSubstr("0"));
}

TEST(App, GetArgsReturnsList) {
    Fixture f;
    EXPECT_THAT(
        f.run("local a = App:GetArgs() print(#a, a[1], a[2])"),
        testing::HasSubstr("2\t--a\tb")
    );
    f.fake.argList.clear();
    EXPECT_THAT(f.run("print(#App:GetArgs())"), testing::HasSubstr("0"));
}

TEST(App, FrameEventCarriesDeltaTime) {
    Fixture f;
    f.run("App.Frame:Connect(function(dt) print('dt=' .. dt) end)");
    f.app.notifyFrame(0.25);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("dt=0.25"));
}

TEST(App, ThemeChangedEventCarriesName) {
    Fixture f;
    f.run("App.ThemeChanged:Connect(function(t) print('theme=' .. t) end)");
    f.app.notifyThemeChanged("Light");
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("theme=Light"));
}

TEST(App, UntrustedScriptsCanReadInfoAndQueryLists) {
    Fixture low(luau::SecurityType::eUntrusted);
    low.fake.shown = {DisplayInfo{}};

    EXPECT_THAT(
        low.run("print(App.Theme, App.Fps, #App:GetDisplays(), #App:GetArgs())"),
        testing::HasSubstr("Dark\t59\t1\t2")
    );
}

TEST(App, ClipboardDenialLeavesNoPartialEffect) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(
        low.run("print('ok=' .. tostring(pcall(function() App.Clipboard = 'x' end)))"),
        testing::HasSubstr("ok=false")
    );
    EXPECT_EQ(low.fake.clip, "initial");
}

TEST(App, EventsPassExactlyOneArgument) {
    Fixture f;
    f.run(
        "App.Frame:Connect(function(...) print('frame#' .. select('#', ...)) end) "
        "App.ThemeChanged:Connect(function(...) print('theme#' .. select('#', ...)) end)"
    );
    f.app.notifyFrame(0.5);
    f.app.notifyThemeChanged("Dark");

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("frame#1"));
    EXPECT_THAT(out, testing::HasSubstr("theme#1"));
}

TEST(App, DisplaysAreFreshTablesEachCall) {
    Fixture f;
    DisplayInfo d;
    d.name = "A";
    f.fake.shown = {d};

    EXPECT_THAT(
        f.run("local a = App:GetDisplays() a[1].Name = 'changed' print(App:GetDisplays()[1].Name)"),
        testing::HasSubstr("A")
    );
}
