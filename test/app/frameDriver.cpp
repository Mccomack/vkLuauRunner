#include <gtest/gtest.h>
import std;
import frameDriver;

using namespace std::chrono_literals;

namespace {
    using Clock = std::chrono::steady_clock;

    constexpr auto kWaitTimeout = 2s;

    template <typename Pred>
    bool waitFor(Pred pred) {
        auto deadline = Clock::now() + kWaitTimeout;
        while (!pred()) {
            if (Clock::now() > deadline)
                return false;
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }
}

TEST(FrameDriver, TimerDrawsWhenLoopStalls) {
    std::atomic<int> calls{0};
    FrameDriver driver([&] { calls++; });

    auto begin = Clock::now();
    driver.start();

    ASSERT_TRUE(waitFor([&] { return calls > 0; }));
    EXPECT_GE(Clock::now() - begin, 30ms);

    driver.stop();
}

TEST(FrameDriver, TimerIdleWhileLoopTicks) {
    std::atomic<int> calls{0};
    FrameDriver driver([&] { calls++; });

    driver.start();
    auto end = Clock::now() + 100ms;
    while (Clock::now() < end) {
        driver.markLoopTick();
        std::this_thread::sleep_for(1ms);
    }
    driver.stop();

    EXPECT_EQ(calls.load(), 0);
}

TEST(FrameDriver, RestartAfterStopResumesStallDraw) {
    std::atomic<int> calls{0};
    FrameDriver driver([&] { calls++; });

    driver.start();
    ASSERT_TRUE(waitFor([&] { return calls > 0; }));
    driver.stop();

    calls = 0;
    driver.start();
    EXPECT_TRUE(waitFor([&] { return calls > 0; }));
    driver.stop();
}

TEST(FrameDriver, DestructorWaitsForRunningCallback) {
    std::atomic<int> calls{0};
    std::atomic<bool> entered{false};
    std::atomic<bool> finished{false};

    auto driver = std::make_unique<FrameDriver>([&] {
        calls++;
        entered = true;
        std::this_thread::sleep_for(100ms);
        finished = true;
    });

    driver->start();
    ASSERT_TRUE(waitFor([&] { return entered.load(); }));
    driver.reset();
    EXPECT_TRUE(finished);

    int after = calls;
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(calls.load(), after);
}

TEST(FrameDriver, ConcurrentDrawIsSerialized) {
    std::atomic<int> inside{0};
    std::atomic<int> maxInside{0};
    std::atomic<int> calls{0};

    FrameDriver driver([&] {
        int n = ++inside;
        int seen = maxInside;
        while (n > seen && !maxInside.compare_exchange_weak(seen, n)) {
        }
        std::this_thread::sleep_for(100us);
        calls++;
        inside--;
    });

    constexpr int kThreads = 8;
    constexpr int kDrawsPerThread = 50;
    {
        std::vector<std::jthread> threads;
        for (int t = 0; t < kThreads; t++)
            threads.emplace_back([&] {
                for (int k = 0; k < kDrawsPerThread; k++)
                    driver.draw();
            });
    }

    EXPECT_EQ(maxInside.load(), 1);
    EXPECT_EQ(calls.load(), kThreads * kDrawsPerThread);
}

TEST(FrameDriver, UnlimitedFpsAlwaysDue) {
    FrameDriver driver([] {});

    driver.setFpsLimit(-1);
    for (int k = 0; k < 3; k++)
        EXPECT_TRUE(driver.isFrameDue());

    driver.setFpsLimit(-5);
    EXPECT_EQ(driver.getFpsLimit(), -1);
    for (int k = 0; k < 3; k++)
        EXPECT_TRUE(driver.isFrameDue());
}

TEST(FrameDriver, ZeroFpsNeverDrawsOrBecomesDue) {
    int calls = 0;
    FrameDriver driver([&] { calls++; });
    driver.setFpsLimit(0);

    EXPECT_EQ(driver.getFpsLimit(), 0);
    for (int k = 0; k < 3; k++) {
        driver.draw();
        driver.drawNow();
        EXPECT_FALSE(driver.isFrameDue());
    }
    EXPECT_EQ(calls, 0);

    driver.setFpsLimit(-1);
    driver.draw();
    EXPECT_EQ(calls, 1);
}

TEST(FrameDriver, ZeroFpsUntilNextFrameIsPausedSleep) {
    FrameDriver driver([] {});
    driver.setFpsLimit(0);
    EXPECT_GE(driver.untilNextFrame(), 5ms);
}

TEST(FrameDriver, UnlimitedFpsUntilNextFrameIsZero) {
    FrameDriver driver([] {});
    driver.setFpsLimit(-1);
    EXPECT_EQ(driver.untilNextFrame(), 0ns);
}

TEST(FrameDriver, FrameNotDueWithinInterval) {
    FrameDriver driver([] {});
    driver.setFpsLimit(10);

    EXPECT_TRUE(driver.isFrameDue());
    EXPECT_FALSE(driver.isFrameDue());

    std::this_thread::sleep_for(120ms);
    EXPECT_TRUE(driver.isFrameDue());
}

TEST(FrameDriver, UntilNextFrameCountsDownToInterval) {
    FrameDriver driver([] {});
    driver.setFpsLimit(20);
    ASSERT_TRUE(driver.isFrameDue());

    auto left = driver.untilNextFrame();
    EXPECT_GT(left, 0ns);
    EXPECT_LE(left, 50ms);

    std::this_thread::sleep_for(60ms);
    EXPECT_EQ(driver.untilNextFrame(), 0ns);
}

// 교착 시 멈춘 스레드가 참조하므로 ctx는 해제하지 않음
TEST(FrameDriver, StopFromTimerThreadDrawFnDoesNotDeadlock) {
    struct Ctx {
        std::atomic<bool> stopped{false};
        std::unique_ptr<FrameDriver> driver;
    };
    auto* ctx = new Ctx;
    ctx->driver = std::make_unique<FrameDriver>([ctx] {
        ctx->driver->stop();
        ctx->stopped = true;
    });

    ctx->driver->start();
    if (!waitFor([&] { return ctx->stopped.load(); })) {
        ADD_FAILURE() << "stop() in timer thread drawFn did not return";
        return;
    }
    ASSERT_TRUE(waitFor([] {
        return FrameDriver::liveTimerStatesForTest() == 0;
    }));
    delete ctx;
}

TEST(FrameDriver, StopFromMainThreadDrawFnDoesNotDeadlock) {
    struct Ctx {
        std::atomic<bool> stopped{false};
        std::atomic<bool> drawReturned{false};
        std::thread::id drawerId;
        std::unique_ptr<FrameDriver> driver;
    };
    auto* ctx = new Ctx;
    ctx->driver = std::make_unique<FrameDriver>([ctx] {
        if (std::this_thread::get_id() != ctx->drawerId)
            return;
        // 정체 판정(33ms) 뒤 타이머 콜백이 draw를 시도하는 구간
        std::this_thread::sleep_for(100ms);
        ctx->driver->stop();
        ctx->stopped = true;
    });

    std::thread([ctx] {
        ctx->drawerId = std::this_thread::get_id();
        ctx->driver->start();
        ctx->driver->draw();
        ctx->drawReturned = true;
    }).detach();

    if (!waitFor([&] { return ctx->drawReturned.load(); })) {
        ADD_FAILURE() << "stop() in main thread draw() did not return";
        return;
    }
    EXPECT_TRUE(ctx->stopped);
    ASSERT_TRUE(waitFor([] {
        return FrameDriver::liveTimerStatesForTest() == 0;
    }));
    delete ctx;
}

TEST(FrameDriver, StopLeavesNoLiveTimerState) {
    std::atomic<int> calls{0};
    FrameDriver driver([&] { calls++; });

    for (int k = 0; k < 20; k++) {
        driver.start();
        std::this_thread::sleep_for(5ms);
        driver.stop();
        EXPECT_EQ(FrameDriver::liveTimerStatesForTest(), 0) << "k=" << k;
    }
}
