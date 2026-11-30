#include <gtest/gtest.h>
import app;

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
