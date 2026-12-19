#include <gtest/gtest.h>
import lastResizeDraw;

import std;

namespace {
    constexpr app::DrawSize kSize{{1200, 800}, {600, 400}};
}

TEST(LastResizeDraw, CoversTheSameSizeAfterAResizeDraw) {
    app::LastResizeDraw last;
    last.record(kSize);
    EXPECT_TRUE(last.covers(kSize));
}

TEST(LastResizeDraw, DoesNotCoverAChangedSize) {
    app::LastResizeDraw last;
    last.record(kSize);
    EXPECT_FALSE(last.covers({{1202, 800}, {601, 400}}));
    EXPECT_FALSE(last.covers({{1200, 800}, {601, 400}}));
    EXPECT_FALSE(last.covers({{1200, 802}, {600, 400}}));
}

TEST(LastResizeDraw, CoversNothingBeforeAResizeDraw) {
    app::LastResizeDraw last;
    EXPECT_FALSE(last.covers(kSize));
    EXPECT_FALSE(last.covers({}));
}

TEST(LastResizeDraw, ForgetsWhenLuaOrAnotherPathMayChangeTheFrame) {
    app::LastResizeDraw last;
    last.record(kSize);
    last.forget();
    EXPECT_FALSE(last.covers(kSize));
}

TEST(LastResizeDraw, HugeSizesDoNotLookLikeNoDraw) {
    app::LastResizeDraw last;
    constexpr app::DrawSize huge{{0xFFFFFFFF, 0xFFFFFFFF}, {0xFFFF, 0xFFFF}};
    EXPECT_FALSE(last.covers(huge));
}
