#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import vfs;

namespace {
    struct Fixture {
        luau::Host host;
        std::vector<std::string> errors;
        luau::State main{luau::kDefaultCapabilities};
        std::optional<luau::Environment> env;

        Fixture() {
            host.errorSink = [this](const std::string& message, const auto&) {
                errors.push_back(message);
            };
            luau::limitResumeTime(*main, host, std::chrono::milliseconds(100));
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::sandbox(main);
        }

        ~Fixture() {
            env.reset();
            luau::TaskScheduler::getInstance().drain();
        }

        std::string error(const std::string& src) {
            env.emplace(main);
            luau::sandbox(*env);
            try {
                luau::run::runLuau(**env, src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }
    };

    constexpr const char* kMessage = "without yielding";
}

TEST(ResumeLimit, StopsInfiniteLoop) {
    Fixture f;

    EXPECT_THAT(f.error("while true do end"), testing::HasSubstr(kMessage));
}

TEST(ResumeLimit, PcallCannotKeepTheLoopAlive) {
    Fixture f;

    EXPECT_THAT(
        f.error("while true do pcall(function() while true do end end) end"),
        testing::HasSubstr(kMessage)
    );
}

TEST(ResumeLimit, CoversCoroutines) {
    Fixture f;

    EXPECT_THAT(
        f.error(
            "while true do "
            "  coroutine.resume(coroutine.create(function() "
            "    while true do end "
            "  end)) "
            "end"
        ),
        testing::HasSubstr(kMessage)
    );
}

TEST(ResumeLimit, NestedResumeSharesTheDeadline) {
    Fixture f;

    EXPECT_THAT(
        f.error("while true do task.spawn(function() while true do end end) end"),
        testing::HasSubstr(kMessage)
    );
    EXPECT_FALSE(f.host.resume.has_value());
}

TEST(ResumeLimit, StopsScheduledThread) {
    Fixture f;

    EXPECT_EQ(f.error("task.defer(function() while true do end end)"), "");
    auto& tasks = luau::TaskScheduler::getInstance();
    for (int i = 0; i < 10 && f.errors.empty(); i++)
        tasks.drain();

    ASSERT_EQ(f.errors.size(), 1u);
    EXPECT_THAT(f.errors[0], testing::HasSubstr(kMessage));
}

TEST(ResumeLimit, EachResumeGetsItsOwnBudget) {
    Fixture f;

    EXPECT_THAT(f.error("while true do end"), testing::HasSubstr(kMessage));
    EXPECT_FALSE(f.host.resume.has_value());
    EXPECT_EQ(f.error("local n = 0 for i = 1, 10000 do n += i end"), "");
}

TEST(ResumeLimit, TimeSpentYieldedDoesNotCount) {
    Fixture f;

    EXPECT_EQ(
        f.error("task.wait(0.3) for i = 1, 10000 do end error('resumed')"), ""
    );
    auto& tasks = luau::TaskScheduler::getInstance();
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (f.errors.empty() && std::chrono::steady_clock::now() < end) {
        tasks.drain();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    ASSERT_EQ(f.errors.size(), 1u);
    EXPECT_THAT(f.errors[0], testing::HasSubstr("resumed"));
}

TEST(ResumeLimit, KeepsRunningWhenAllowed) {
    Fixture f;
    int asked = 0;
    f.host.keepRunning = [&](auto) {
        asked++;
        return true;
    };

    EXPECT_EQ(
        f.error("local t = os.clock() while os.clock() - t < 0.5 do end"), ""
    );
    EXPECT_GE(asked, 1);
}

TEST(ResumeLimit, WaitsLongerAfterEachGrant) {
    Fixture f;
    std::vector<std::chrono::milliseconds> asked;
    f.host.keepRunning = [&](std::chrono::milliseconds ran) {
        asked.push_back(ran);
        return asked.size() < 3;
    };

    EXPECT_THAT(f.error("while true do end"), testing::HasSubstr(kMessage));
    ASSERT_EQ(asked.size(), 3u);
    EXPECT_GE(asked[1] - asked[0], std::chrono::milliseconds(200));
    EXPECT_GE(asked[2] - asked[1], std::chrono::milliseconds(400));
}

TEST(ResumeLimit, DoesNotAskAgainAfterStop) {
    Fixture f;
    int asked = 0;
    f.host.keepRunning = [&](auto) {
        asked++;
        return false;
    };

    EXPECT_THAT(
        f.error("while true do pcall(function() while true do end end) end"),
        testing::HasSubstr(kMessage)
    );
    EXPECT_EQ(asked, 1);
}

TEST(ResumeLimit, CleanupRunsAfterCatchingTheStop) {
    Fixture f;

    EXPECT_THAT(
        f.error(
            "pcall(function() while true do end end) "
            "local t = os.clock() "
            "while os.clock() - t < 0.1 do end "
            "error('cleaned up')"
        ),
        testing::HasSubstr("cleaned up")
    );
}

TEST(ResumeLimit, CleanupIsCutAfterTheGrace) {
    Fixture f;

    EXPECT_THAT(
        f.error(
            "pcall(function() while true do end end) "
            "local t = os.clock() "
            "while os.clock() - t < 2 do end "
            "error('outlived the grace')"
        ),
        testing::AllOf(
            testing::HasSubstr(kMessage),
            testing::Not(testing::HasSubstr("outlived"))
        )
    );
}

TEST(ResumeLimit, ModuleFinishedAfterStopIsNotCached) {
    namespace fs = std::filesystem;
    struct Dir {
        fs::path path =
            fs::temp_directory_path() /
            std::format(
                "resume_limit_test_{}",
                std::chrono::steady_clock::now().time_since_epoch().count()
            );
        Dir() { fs::create_directories(path); }
        ~Dir() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } dir;
    std::ofstream(dir.path / "loop.luau") << "while true do end";
    std::ofstream(dir.path / "outer.luau")
        << "return { hasLoop = (pcall(require, 'loop')) }";

    Fixture f;
    auto vfs = std::make_shared<VFS>(dir.path);
    auto load = [&] {
        luau::Environment env(f.main);
        luau::sandbox(env);
        env.envData->vfs = vfs;
        luau::run::runLuau(*env, "return require('outer')");
        lua_State* L = *env;
        lua_getfield(L, -1, "hasLoop");
        EXPECT_FALSE(lua_toboolean(L, -1));
        const void* module = lua_topointer(L, -2);
        lua_ref(L, -2);
        return module;
    };

    const void* first = load();
    const void* second = load();

    EXPECT_NE(first, second);
}
