#include <gtest/gtest.h>

import std;
import luau;

using namespace std::chrono_literals;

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

    s.postDelayed(200ms, [&] { count++; });

    EXPECT_TRUE(s.hasPending());
    EXPECT_TRUE(s.nextDue().has_value());

    EXPECT_EQ(s.drain(), 0u);
    EXPECT_EQ(count, 0);

    std::this_thread::sleep_for(250ms);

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

TEST(TaskScheduler, CancelOwnerAllowsPostFromCaptureDestructor) {
    struct PostOnDestroy {
        luau::TaskScheduler& s;
        ~PostOnDestroy() { s.post([] {}); }
    };

    // 데드락 시 스레드가 락을 쥔 채 남으므로 스케줄러는 해제하지 않음
    auto* s = new luau::TaskScheduler;
    int owner = 0;
    auto queued = std::make_shared<PostOnDestroy>(*s);
    auto timed = std::make_shared<PostOnDestroy>(*s);
    s->post([queued] {}, &owner);
    s->postDelayed(1h, [timed] {}, &owner);
    queued.reset();
    timed.reset();

    std::promise<std::size_t> removed;
    auto result = removed.get_future();
    std::thread([s, &owner, done = std::move(removed)] mutable {
        done.set_value(s->cancelOwner(&owner));
    }).detach();

    ASSERT_EQ(result.wait_for(5s), std::future_status::ready);
    EXPECT_EQ(result.get(), 2u);
    EXPECT_EQ(s->readyCount(), 2u);
    delete s;
}

TEST(TaskScheduler, NextDueReturnsEarliest) {
    luau::TaskScheduler s;

    auto before = luau::TaskScheduler::Clock::now();
    s.postDelayed(50ms, [] {});
    s.postDelayed(10ms, [] {});
    auto after = luau::TaskScheduler::Clock::now();

    auto due = s.nextDue();
    ASSERT_TRUE(due.has_value());
    EXPECT_GE(*due, before + 10ms);
    EXPECT_LE(*due, after + 10ms);
}

TEST(TaskScheduler, CancelOwnerFromInsideTask) {
    luau::TaskScheduler s;
    int owner = 0;
    int ownerRan = 0, later = 0;
    std::size_t removed = 0;

    s.postDelayed(1h, [&] { ownerRan++; }, &owner);
    s.post(
        [&] {
            removed = s.cancelOwner(&owner);
            s.postDelayed(0ms, [&] { later++; });
        },
        &owner
    );
    s.post([&] { ownerRan++; }, &owner);

    EXPECT_EQ(s.drain(), 1u);
    EXPECT_EQ(removed, 2u);
    EXPECT_EQ(ownerRan, 0);

    s.drain();
    EXPECT_EQ(later, 1);
    EXPECT_EQ(ownerRan, 0);
    EXPECT_FALSE(s.hasPending());
}

TEST(TaskScheduler, CancelOwnerSkipsDueTimerInSameDrain) {
    luau::TaskScheduler s;
    int owner = 0;
    int ran = 0, other = 0;

    s.postAt(luau::TaskScheduler::Clock::now() - 1s, [&] {
        s.cancelOwner(&owner);
    });
    s.postAt(luau::TaskScheduler::Clock::now() - 1s, [&] { ran++; }, &owner);
    s.post([&] { other++; });

    s.drain();
    EXPECT_EQ(ran, 0);
    EXPECT_EQ(other, 1);
}

TEST(TaskScheduler, PostAtSameDueRunsInInsertionOrder) {
    luau::TaskScheduler s;
    std::vector<int> order;
    auto due = luau::TaskScheduler::Clock::now() - 1s;

    constexpr int kTasks = 64;
    for (int i = 0; i < kTasks; i++)
        s.postAt(due, [&order, i] { order.push_back(i); });

    EXPECT_EQ(s.drain(), static_cast<std::size_t>(kTasks));
    std::vector<int> expected(kTasks);
    std::iota(expected.begin(), expected.end(), 0);
    EXPECT_EQ(order, expected);
}

TEST(TaskScheduler, PostAtPastDueRunsOnNextDrain) {
    luau::TaskScheduler s;
    int ran = 0, future = 0;

    s.postAt(luau::TaskScheduler::Clock::now() - 1h, [&] { ran++; });
    s.postAt(luau::TaskScheduler::Clock::now() + 1h, [&] { future++; });

    EXPECT_EQ(s.drain(), 1u);
    EXPECT_EQ(ran, 1);
    EXPECT_EQ(future, 0);
    EXPECT_TRUE(s.hasPending());
}

TEST(TaskScheduler, ShiftTimersDelaysEveryTimerKeepingOrder) {
    luau::TaskScheduler s;
    std::vector<int> order;
    auto now = luau::TaskScheduler::Clock::now();
    s.postAt(now - 2ms, [&] { order.push_back(1); });
    s.postAt(now - 1ms, [&] { order.push_back(2); });

    s.shiftTimers(1h);
    EXPECT_EQ(s.drain(), 0u);
    EXPECT_GE(*s.nextDue(), now + 1h - 2ms);

    s.shiftTimers(-2h);
    EXPECT_EQ(s.drain(), 2u);
    EXPECT_EQ(order, (std::vector<int>{1, 2}));
}

TEST(TaskScheduler, ReadyCountExcludesTimersAndRunTasks) {
    luau::TaskScheduler s;
    s.postDelayed(1h, [] {});
    EXPECT_EQ(s.readyCount(), 0u);

    s.post([&] { s.post([] {}); });
    s.post([] {});
    EXPECT_EQ(s.readyCount(), 2u);

    s.drain();
    EXPECT_EQ(s.readyCount(), 1u);
}
