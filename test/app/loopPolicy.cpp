#include <gtest/gtest.h>
import loopPolicy;

import std;

TEST(LoopPolicy, StepsWhenAFrameIsDue) {
    using namespace std::chrono_literals;
    EXPECT_TRUE(app::trackingStepDue(0ns, 0ns));
    EXPECT_TRUE(app::trackingStepDue(-1ms, 1ms));
}

TEST(LoopPolicy, StepsOnceTheIdleCapPassesWithoutFrames) {
    using namespace std::chrono_literals;
    EXPECT_FALSE(app::trackingStepDue(5ms, app::kMaxIdle - 1ns));
    EXPECT_TRUE(app::trackingStepDue(5ms, app::kMaxIdle));
}
