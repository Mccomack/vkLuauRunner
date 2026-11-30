#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::object::AppObject;
using luau::object::DisplayInfo;
using luau::object::LuauApp;

namespace {
    struct AboutApp : LuauApp {
        std::vector<std::optional<std::string>> aboutCalls;
        bool hasAppMenu = true;

        void quit() override {}
        std::vector<DisplayInfo> displays() const override { return {}; }
        std::string clipboard() const override { return {}; }
        void setClipboard(const std::string&) override {}
        std::string theme() const override { return "Dark"; }
        int fps() const override { return 0; }
        double deltaTime() const override { return 0; }
        std::vector<std::string> args() const override { return {}; }
        std::string dataPath() const override { return {}; }

        bool setAboutMenuItem(const std::optional<std::string>& title) override {
            aboutCalls.push_back(title);
            return hasAppMenu;
        }
    };

    // setAboutMenuItem을 고치지 않은 구현
    struct PlainApp : AboutApp {
        bool setAboutMenuItem(const std::optional<std::string>& title) override {
            return LuauApp::setAboutMenuItem(title);
        }
    };

    template <typename App>
    struct Fixture {
        App fake;
        AppObject app{fake};
        luau::State main;

        explicit Fixture(luau::SecurityType level = luau::SecurityType::eDefault)
            : main(level) {
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::registerObject(*main, app.info());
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
    };

    std::string pump(std::chrono::milliseconds limit = 2000ms) {
        testing::internal::CaptureStdout();
        auto& s = luau::TaskScheduler::getInstance();
        auto end = std::chrono::steady_clock::now() + limit;
        while (s.hasPending() && std::chrono::steady_clock::now() < end) {
            s.drain();
            std::this_thread::sleep_for(1ms);
        }
        return testing::internal::GetCapturedStdout();
    }
}

TEST(AppAboutMenu, TitleAndNilReachTheImplementation) {
    Fixture<AboutApp> f;
    std::string out = f.run(R"(
        print("a=" .. tostring(App:SetAboutMenuItem("About My Tool")))
        print("b=" .. tostring(App:SetAboutMenuItem(nil)))
        App:SetAboutMenuItem()
    )");

    EXPECT_THAT(out, testing::HasSubstr("a=true"));
    EXPECT_THAT(out, testing::HasSubstr("b=true"));
    ASSERT_EQ(f.fake.aboutCalls.size(), 3u);
    EXPECT_EQ(f.fake.aboutCalls[0], std::optional<std::string>("About My Tool"));
    EXPECT_FALSE(f.fake.aboutCalls[1]);
    EXPECT_FALSE(f.fake.aboutCalls[2]);
}

TEST(AppAboutMenu, ReturnsFalseWithoutAnAppMenu) {
    Fixture<AboutApp> f;
    f.fake.hasAppMenu = false;
    EXPECT_THAT(f.run("print(App:SetAboutMenuItem('About'))"), testing::HasSubstr("false"));

    Fixture<PlainApp> plain;
    EXPECT_THAT(plain.run("print(App:SetAboutMenuItem('About'))"), testing::HasSubstr("false"));
}

TEST(AppAboutMenu, BadTitlesAreScriptErrors) {
    Fixture<AboutApp> f;
    EXPECT_THAT(f.error("App:SetAboutMenuItem('')"), testing::HasSubstr("needs a title"));
    EXPECT_THAT(f.error("App:SetAboutMenuItem({})"), testing::HasSubstr("string"));
    EXPECT_TRUE(f.fake.aboutCalls.empty());
}

TEST(AppAboutMenu, NeedsDefaultLevel) {
    Fixture<AboutApp> low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("App:SetAboutMenuItem('About')"), testing::HasSubstr("Cannot access"));
    EXPECT_TRUE(low.fake.aboutCalls.empty());
}

TEST(AppAboutMenu, ClickEventReachesScripts) {
    Fixture<AboutApp> f;
    f.run("App.AboutMenuClicked:Connect(function() print('about clicked') end)");
    f.app.notifyAboutMenuClicked();
    EXPECT_THAT(pump(), testing::HasSubstr("about clicked"));
}
