#include <gtest/gtest.h>
import std;
import graphic;

using graphic::image::SlotLru;

TEST(ImageSlots, TakesFreeSlotsUntilFull) {
    SlotLru lru(2);
    EXPECT_EQ(lru.take(), 0u);
    EXPECT_EQ(lru.take(), 1u);
    EXPECT_EQ(lru.take(), std::nullopt);
    EXPECT_EQ(lru.live(), 2u);
}

TEST(ImageSlots, EvictsLeastRecentlyUsed) {
    SlotLru lru(3);
    lru.take();
    lru.take();
    lru.take();
    lru.touch(0);
    lru.touch(2);

    EXPECT_EQ(lru.evict(5), 1u);
    EXPECT_FALSE(lru.isLive(1));
    EXPECT_EQ(lru.live(), 2u);
    EXPECT_EQ(lru.pending(), 1u);
    EXPECT_EQ(lru.evict(5), 0u);
}

TEST(ImageSlots, EvictedSlotIsNotReusedUntilItsSubmissionsComplete) {
    SlotLru lru(1);
    lru.take();
    ASSERT_EQ(lru.evict(7), 0u);
    EXPECT_EQ(lru.take(), std::nullopt);

    EXPECT_TRUE(lru.reclaim(6).empty());
    EXPECT_EQ(lru.take(), std::nullopt);

    EXPECT_EQ(lru.reclaim(7), (std::vector<std::uint32_t>{0}));
    EXPECT_EQ(lru.pending(), 0u);
    EXPECT_EQ(lru.take(), 0u);
}

TEST(ImageSlots, ReclaimReturnsOnlyCompletedEvictions) {
    SlotLru lru(3);
    lru.take();
    lru.take();
    lru.take();
    lru.evict(1);
    lru.evict(4);
    lru.evict(9);

    EXPECT_EQ(lru.reclaim(4), (std::vector<std::uint32_t>{0, 1}));
    EXPECT_EQ(lru.pending(), 1u);
    EXPECT_TRUE(lru.reclaim(8).empty());
    EXPECT_EQ(lru.reclaim(9), (std::vector<std::uint32_t>{2}));
}

TEST(ImageSlots, TouchAfterTakeOrdersByUse) {
    SlotLru lru(2);
    lru.take();
    lru.take();
    lru.touch(0);
    EXPECT_EQ(lru.evict(0), 1u);
}

TEST(ImageSlots, CancelFreesImmediately) {
    SlotLru lru(1);
    ASSERT_EQ(lru.take(), 0u);
    lru.cancel(0);
    EXPECT_EQ(lru.live(), 0u);
    EXPECT_EQ(lru.pending(), 0u);
    EXPECT_EQ(lru.take(), 0u);
}

TEST(ImageSlots, IgnoresNonLiveSlots) {
    SlotLru lru(2);
    lru.touch(0);
    lru.cancel(1);
    lru.touch(99);
    EXPECT_FALSE(lru.isLive(99));
    EXPECT_EQ(lru.evict(0), std::nullopt);
    EXPECT_EQ(lru.live(), 0u);
}

TEST(ImageSlots, ZeroCapacityNeverYieldsSlots) {
    SlotLru lru(0);
    EXPECT_EQ(lru.take(), std::nullopt);
    EXPECT_EQ(lru.evict(0), std::nullopt);
}
