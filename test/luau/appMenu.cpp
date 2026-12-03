#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::object::DisplayInfo;
using luau::object::LuauEngine;

namespace {
    struct AboutBackend : LuauEngine {
        std::vector<std::optional<std::string>> aboutCalls;
        bool hasAppMenu = true;

        void quit() override {}
        std::vector<DisplayInfo> displays() const override { return {}; }
        std::string clipboard() const override { return {}; }
        void setClipboard(const std::string&) override {}
        luau::object::Theme theme() const override {
            return luau::object::Theme::Dark;
        }
        double deltaTime() const override { return 0; }
        std::vector<std::string> args() const override { return {}; }
        std::string dataPath() const override { return {}; }

        bool setAboutMenuItem(const std::optional<std::string>& title) override {
            aboutCalls.push_back(title);
            return hasAppMenu;
        }
    };

    // setAboutMenuItem을 고치지 않은 구현
    struct PlainBackend : AboutBackend {
        bool setAboutMenuItem(const std::optional<std::string>& title) override {
            return LuauEngine::setAboutMenuItem(title);
        }
    };

    template <typename Backend>
    struct Fixture {
        Backend fake;
        luau::State main;

        explicit Fixture(luau::SecurityType level = luau::SecurityType::eDefault)
            : main(level) {
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::object::engine(*main).setBackend(&fake);
            luau::object::registerEngine(*main);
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
    Fixture<AboutBackend> f;
    std::string out = f.run(R"(
        print("a=" .. tostring(engine:SetAboutMenuItem("About My Tool")))
        print("b=" .. tostring(engine:SetAboutMenuItem(nil)))
        engine:SetAboutMenuItem()
    )");

    EXPECT_THAT(out, testing::HasSubstr("a=true"));
    EXPECT_THAT(out, testing::HasSubstr("b=true"));
    ASSERT_EQ(f.fake.aboutCalls.size(), 3u);
    EXPECT_EQ(f.fake.aboutCalls[0], std::optional<std::string>("About My Tool"));
    EXPECT_FALSE(f.fake.aboutCalls[1]);
    EXPECT_FALSE(f.fake.aboutCalls[2]);
}

TEST(AppAboutMenu, ReturnsFalseWithoutAnAppMenu) {
    Fixture<AboutBackend> f;
    f.fake.hasAppMenu = false;
    EXPECT_THAT(f.run("print(engine:SetAboutMenuItem('About'))"), testing::HasSubstr("false"));

    Fixture<PlainBackend> plain;
    EXPECT_THAT(plain.run("print(engine:SetAboutMenuItem('About'))"), testing::HasSubstr("false"));
}

TEST(AppAboutMenu, BadTitlesAreScriptErrors) {
    Fixture<AboutBackend> f;
    EXPECT_THAT(f.error("engine:SetAboutMenuItem('')"), testing::HasSubstr("needs a title"));
    EXPECT_THAT(f.error("engine:SetAboutMenuItem({})"), testing::HasSubstr("string"));
    EXPECT_TRUE(f.fake.aboutCalls.empty());
}

TEST(AppAboutMenu, NeedsDefaultLevel) {
    Fixture<AboutBackend> low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(low.error("engine:SetAboutMenuItem('About')"), testing::HasSubstr("Cannot access"));
    EXPECT_TRUE(low.fake.aboutCalls.empty());
}

TEST(AppAboutMenu, ClickEventReachesScripts) {
    Fixture<AboutBackend> f;
    f.run("engine.AboutMenuClicked:Connect(function() print('about clicked') end)");
    luau::object::engine(*f.main).notifyAboutMenuClicked();
    EXPECT_THAT(pump(), testing::HasSubstr("about clicked"));
}
