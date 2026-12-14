#include <gtest/gtest.h>

#include <algorithm>

#include "notify/commandArgs.h"

namespace {
    using Args = std::vector<std::string>;

    Args afterSeparator(const Args& args) {
        auto it = std::find(args.begin(), args.end(), "--");
        return it == args.end() ? Args{} : Args(it + 1, args.end());
    }
}

TEST(NotifyCommandArgs, OsascriptKeepsOptionLikeStringsAfterSeparator) {
    Args args = notify::osascriptArgs("-e", "-l", "--");

    EXPECT_EQ(afterSeparator(args), (Args{"-e", "--", "-l"}));
}

TEST(NotifyCommandArgs, OsascriptSourceDoesNotDependOnStrings) {
    Args plain = notify::osascriptArgs("a", "b", "c");
    Args hostile = notify::osascriptArgs("\"; do shell script \"x", "", "\n");

    ASSERT_EQ(plain.size(), 10u);
    ASSERT_EQ(hostile.size(), plain.size());
    EXPECT_EQ(
        Args(plain.begin(), plain.end() - 3),
        Args(hostile.begin(), hostile.end() - 3)
    );
}

TEST(NotifyCommandArgs, OsascriptOrderIsTitleBodySubtitle) {
    Args args = notify::osascriptArgs("title", "subtitle", "body");

    EXPECT_EQ(afterSeparator(args), (Args{"title", "body", "subtitle"}));
}

TEST(NotifyCommandArgs, NotifySendKeepsOptionLikeStringsAfterSeparator) {
    EXPECT_EQ(
        notify::notifySendArgs("-e", "", "--urgency=critical"),
        (Args{
            "notify-send", "--app-name=vkLuauRunner", "--", "-e",
            "--urgency=critical"
        })
    );
}

TEST(NotifyCommandArgs, SubtitleIsPrependedToBody) {
    EXPECT_EQ(notify::joinedBody("", "body"), "body");
    EXPECT_EQ(notify::joinedBody("sub", "body"), "sub\nbody");
    EXPECT_EQ(notify::notifySendArgs("t", "sub", "body").back(), "sub\nbody");
}
