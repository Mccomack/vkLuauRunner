#include <gtest/gtest.h>
import app;
import exitPolicy;

import std;

TEST(ExitPolicy, ExitsWhenTheLastWindowClosesEvenWithPendingTasks) {
    app::ExitPolicy policy;
    EXPECT_FALSE(policy.update(false, true));
    EXPECT_FALSE(policy.update(true, true));
    EXPECT_FALSE(policy.update(true, false));
    EXPECT_TRUE(policy.update(false, true));
}

TEST(ExitPolicy, WindowlessScriptWaitsForPendingTasks) {
    app::ExitPolicy policy;
    EXPECT_FALSE(policy.update(false, true));
    EXPECT_FALSE(policy.update(false, true));
    EXPECT_TRUE(policy.update(false, false));
}

TEST(ExitPolicy, CountsAWindowClosedBeforeTheLoopSawIt) {
    app::ExitPolicy policy;
    policy.windowOpened();
    EXPECT_TRUE(policy.update(false, true));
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
