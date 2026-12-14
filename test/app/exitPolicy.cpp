#include <gtest/gtest.h>
import app;

import std;

TEST(AppExit, KeepsRunningWhileAWindowIsOpen) {
    EXPECT_FALSE(app::shouldExit(true, true, false));
    EXPECT_FALSE(app::shouldExit(true, false, true));
}

TEST(AppExit, ExitsOnceTheLastWindowClosesEvenWithPendingTasks) {
    EXPECT_TRUE(app::shouldExit(false, true, true));
    EXPECT_TRUE(app::shouldExit(false, true, false));
}

TEST(AppExit, WindowlessScriptWaitsForPendingTasks) {
    EXPECT_FALSE(app::shouldExit(false, false, true));
    EXPECT_TRUE(app::shouldExit(false, false, false));
}

TEST(AppTracking, StepsWhenAFrameIsDue) {
    using namespace std::chrono_literals;
    EXPECT_TRUE(app::trackingStepDue(0ns, 0ns));
    EXPECT_TRUE(app::trackingStepDue(-1ms, 1ms));
}

TEST(AppTracking, StepsOnceTheIdleCapPassesWithoutFrames) {
    using namespace std::chrono_literals;
    EXPECT_FALSE(app::trackingStepDue(5ms, app::kMaxIdle - 1ns));
    EXPECT_TRUE(app::trackingStepDue(5ms, app::kMaxIdle));
}

TEST(AppIdle, WaitsWhenOnlyTheLoopsOwnFrameHandlersAreQueued) {
    EXPECT_FALSE(app::hasOutsideWork(0, 0));
    EXPECT_FALSE(app::hasOutsideWork(1, 1));
    EXPECT_FALSE(app::hasOutsideWork(3, 3));
}

TEST(AppIdle, WakesForWorkPostedOutsideTheLoopsEvents) {
    EXPECT_TRUE(app::hasOutsideWork(1, 0));
    EXPECT_TRUE(app::hasOutsideWork(2, 1));
}
