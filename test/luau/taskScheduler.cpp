#include <gtest/gtest.h>

import std;
import luau;

using namespace std::chrono_literals;

TEST(TaskScheduler, NotCopyable) {
    static_assert(!std::is_copy_constructible_v<luau::TaskScheduler>);
    static_assert(!std::is_copy_assignable_v<luau::TaskScheduler>);
}

TEST(TaskScheduler, PostRunsOnDrainInOrder) {
    luau::TaskScheduler s;
    std::vector<int> order;

    s.post([&] { order.push_back(1); });
    s.post([&] { order.push_back(2); });

    EXPECT_TRUE(order.empty());
    EXPECT_TRUE(s.hasPending());

    EXPECT_EQ(s.drain(), 2u);
    EXPECT_EQ(order, (std::vector<int>{1, 2}));
    EXPECT_FALSE(s.hasPending());
}

TEST(TaskScheduler, PostFromTaskDefersToNextDrain) {
    luau::TaskScheduler s;
    int count = 0;

    s.post([&] {
        count++;
        s.post([&] { count++; });
    });

    s.drain();
    EXPECT_EQ(count, 1);

    s.drain();
    EXPECT_EQ(count, 2);
}

TEST(TaskScheduler, ThrowingTaskDoesNotStopOthers) {
    luau::TaskScheduler s;
    int count = 0;

    s.post([] { throw std::runtime_error("boom"); });
    s.post([&] { count++; });

    EXPECT_EQ(s.drain(), 2u);
    EXPECT_EQ(count, 1);
}

TEST(TaskScheduler, DelayedWaitsUntilDue) {
    luau::TaskScheduler s;
    int count = 0;

    s.postDelayed(50ms, [&] { count++; });

    EXPECT_TRUE(s.hasPending());
    EXPECT_TRUE(s.nextDue().has_value());

    EXPECT_EQ(s.drain(), 0u);
    EXPECT_EQ(count, 0);

    std::this_thread::sleep_for(80ms);

    EXPECT_EQ(s.drain(), 1u);
    EXPECT_EQ(count, 1);
    EXPECT_FALSE(s.nextDue().has_value());
}

TEST(TaskScheduler, DelayedRunsInDueOrder) {
    luau::TaskScheduler s;
    std::vector<int> order;

    s.postDelayed(30ms, [&] { order.push_back(2); });
    s.postDelayed(10ms, [&] { order.push_back(1); });
    s.postDelayed(30ms, [&] { order.push_back(3); });

    std::this_thread::sleep_for(60ms);
    s.drain();

    EXPECT_EQ(order, (std::vector<int>{1, 2, 3}));
}

TEST(TaskScheduler, PostFromOtherThreads) {
    luau::TaskScheduler s;
    std::atomic<int> count = 0;

    constexpr int kThreads = 4;
    constexpr int kPerThread = 100;

    {
        std::vector<std::jthread> threads;
        for (int i = 0; i < kThreads; i++)
            threads.emplace_back([&] {
                for (int j = 0; j < kPerThread; j++)
                    s.post([&] { count++; });
            });
    }

    std::size_t ran = 0;
    while (s.hasPending())
        ran += s.drain();

    EXPECT_EQ(ran, static_cast<std::size_t>(kThreads * kPerThread));
    EXPECT_EQ(count, kThreads * kPerThread);
}

TEST(TaskScheduler, CancelOwnerRemovesOnlyThatOwnersTasks) {
    luau::TaskScheduler s;
    int a = 0, b = 0, none = 0;
    int ownerA = 0, ownerB = 0;

    s.post([&] { a++; }, &ownerA);
    s.postDelayed(1h, [&] { a++; }, &ownerA);
    s.post([&] { b++; }, &ownerB);
    s.post([&] { none++; });

    EXPECT_EQ(s.cancelOwner(&ownerA), 2u);

    s.drain();
    EXPECT_EQ(a, 0);
    EXPECT_EQ(b, 1);
    EXPECT_EQ(none, 1);
    EXPECT_FALSE(s.hasPending());
}

TEST(TaskScheduler, CancelOwnerKeepsTimerOrder) {
    luau::TaskScheduler s;
    std::vector<int> order;
    int owner = 0;

    s.postDelayed(30ms, [&] { order.push_back(2); });
    s.postDelayed(5ms, [&] { order.push_back(1); }, &owner);
    s.postDelayed(10ms, [&] { order.push_back(3); });
    s.postDelayed(1ms, [&] { order.push_back(0); }, &owner);

    s.cancelOwner(&owner);
    std::this_thread::sleep_for(60ms);
    s.drain();

    EXPECT_EQ(order, (std::vector<int>{3, 2}));
}

TEST(TaskScheduler, CancelNullOwnerDoesNothing) {
    luau::TaskScheduler s;
    int n = 0;
    s.post([&] { n++; });

    EXPECT_EQ(s.cancelOwner(nullptr), 0u);
    s.drain();
    EXPECT_EQ(n, 1);
}
