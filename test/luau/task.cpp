#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;

using namespace std::chrono_literals;

namespace {
    struct Fixture {
        luau::State main{luau::SecurityType::eDefault};
        luau::Environment* env = nullptr;
        std::optional<luau::Environment> holder;

        Fixture() {
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::sandbox(main);
            holder.emplace(main);
            luau::sandbox(*holder);
            env = &*holder;
        }

        void pump(std::chrono::milliseconds limit = 2000ms) {
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
        }
    };
}

TEST(Task, SpawnRunsImmediately) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(**f.env, "task.spawn(function() print('in') end) print('after')");
    std::string out = testing::internal::GetCapturedStdout();

    auto in = out.find("in");
    auto after = out.find("after");
    ASSERT_NE(in, std::string::npos);
    ASSERT_NE(after, std::string::npos);
    EXPECT_LT(in, after);
}

TEST(Task, SpawnPassesArguments) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env, "task.spawn(function(a, b) print(a + b) end, 3, 4)"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("7"));
}

TEST(Task, SpawnReturnsThread) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env, "print(typeof(task.spawn(function() end)))"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("thread"));
}

TEST(Task, SpawnErrorDoesNotPropagate) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "task.spawn(function() error('boom') end) print('survived')"
    );
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("survived"));
}

TEST(Task, SpawnRejectsBadArgument) {
    Fixture f;

    EXPECT_THROW(luau::run::runLuau(**f.env, "task.spawn(1)"), std::runtime_error);
}

TEST(Task, WaitYieldsUntilDrained) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(**f.env, "print('stepone') task.wait(0.02) print('steptwo')");
    std::string before = testing::internal::GetCapturedStdout();

    EXPECT_THAT(before, testing::HasSubstr("stepone"));
    EXPECT_THAT(before, testing::Not(testing::HasSubstr("steptwo")));

    testing::internal::CaptureStdout();
    f.pump();
    std::string after = testing::internal::GetCapturedStdout();

    EXPECT_THAT(after, testing::HasSubstr("steptwo"));
}

TEST(Task, WaitReturnsElapsedSeconds) {
    Fixture f;

    luau::run::runLuau(
        **f.env, "local t = task.wait(0.05) print(t >= 0.05 and 'ok' or 'short')"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("ok"));
}

TEST(Task, WaitInsideSpawnedThread) {
    Fixture f;

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        **f.env,
        "task.spawn(function() task.wait(0.01) print('late') end) print('early')"
    );
    std::string before = testing::internal::GetCapturedStdout();
    EXPECT_THAT(before, testing::HasSubstr("early"));
    EXPECT_THAT(before, testing::Not(testing::HasSubstr("late")));

    testing::internal::CaptureStdout();
    f.pump();
    std::string after = testing::internal::GetCapturedStdout();
    EXPECT_THAT(after, testing::HasSubstr("late"));
}

TEST(Task, WaitResumesInDueOrder) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "task.spawn(function() task.wait(0.04) print('slow') end) "
        "task.spawn(function() task.wait(0.01) print('fast') end)"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    auto fast = out.find("fast");
    auto slow = out.find("slow");
    ASSERT_NE(fast, std::string::npos);
    ASSERT_NE(slow, std::string::npos);
    EXPECT_LT(fast, slow);
}

TEST(Task, WaitMultipleTimes) {
    Fixture f;

    luau::run::runLuau(
        **f.env,
        "for i = 1, 3 do task.wait(0.005) print('tick' .. i) end"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("tick1"));
    EXPECT_THAT(out, testing::HasSubstr("tick2"));
    EXPECT_THAT(out, testing::HasSubstr("tick3"));
}

TEST(Task, ErrorAfterWaitIsLoggedNotThrown) {
    Fixture f;

    luau::run::runLuau(**f.env, "task.wait(0.005) error('late boom')");

    EXPECT_NO_THROW(f.pump());
}

TEST(Task, TopLevelErrorThrows) {
    Fixture f;

    EXPECT_THROW(luau::run::runLuau(**f.env, "error('x')"), std::runtime_error);
}

TEST(Task, InheritsSecurityLevelAfterWait) {
    Fixture f;

    luau::run::runLuau(
        **f.env, "task.wait(0.005) printSecurityLevel()"
    );

    testing::internal::CaptureStdout();
    f.pump();
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(
        out,
        testing::HasSubstr(std::format(
            "Current level: {}", static_cast<int>(luau::SecurityType::eDefault)
        ))
    );
}
