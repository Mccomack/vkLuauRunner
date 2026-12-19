#include <gtest/gtest.h>
import exitPolicy;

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
