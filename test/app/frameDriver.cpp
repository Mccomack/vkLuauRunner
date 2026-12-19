#include <gtest/gtest.h>
import std;
import frameDriver;

using namespace std::chrono_literals;

namespace {
    using Clock = std::chrono::steady_clock;

    constexpr auto kWaitTimeout = 10s;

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
    FrameDriver driver([&] { calls++; return true; });

    auto begin = Clock::now();
    driver.start();

    ASSERT_TRUE(waitFor([&] { return calls > 0; }));
    EXPECT_GE(Clock::now() - begin, 30ms);

    driver.stop();
}

// 틱 간격이 정체 기준(33ms)에 가까우면 타이머가 그리는 것이 맞아서 틱이
// 충분히 촘촘했던 시도만 판정. 회귀면 촘촘한 시도에서도 그려 실패
TEST(FrameDriver, TimerIdleWhileLoopTicks) {
    constexpr int kMaxAttempts = 30;
    for (int attempt = 0; attempt < kMaxAttempts; attempt++) {
        std::atomic<int> calls{0};
        FrameDriver driver([&] { calls++; return true; });

        driver.start();
        auto last = Clock::now();
        auto end = last + 100ms;
        Clock::duration maxGap{};
        while (Clock::now() < end) {
            driver.markLoopTick();
            auto now = Clock::now();
            maxGap = std::max(maxGap, now - last);
            last = now;
            std::this_thread::sleep_for(1ms);
        }
        driver.stop();

        if (maxGap < 25ms) {
            EXPECT_EQ(calls.load(), 0);
            return;
        }
    }
    ADD_FAILURE() << "루프 틱이 계속 늦어 판정 불가";
}

TEST(FrameDriver, RestartAfterStopResumesStallDraw) {
    std::atomic<int> calls{0};
    FrameDriver driver([&] { calls++; return true; });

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
        return true;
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
        return true;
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
    FrameDriver driver([] { return true; });

    driver.setFpsLimit(-1);
    EXPECT_EQ(driver.untilNextFrame(), 0ns);
    for (int k = 0; k < 3; k++)
        EXPECT_TRUE(driver.isFrameDue());

    driver.setFpsLimit(-5);
    EXPECT_EQ(driver.getFpsLimit(), -1);
    for (int k = 0; k < 3; k++)
        EXPECT_TRUE(driver.isFrameDue());
}

TEST(FrameDriver, ZeroFpsNeverDrawsOrBecomesDue) {
    int calls = 0;
    FrameDriver driver([&] { calls++; return true; });
    driver.setFpsLimit(0);

    EXPECT_EQ(driver.getFpsLimit(), 0);
    EXPECT_GE(driver.untilNextFrame(), 5ms);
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

TEST(FrameDriver, DrawReportsWhetherFrameWasDrawn) {
    bool presented = true;
    FrameDriver driver([&] { return presented; });

    EXPECT_TRUE(driver.draw());
    presented = false;
    EXPECT_FALSE(driver.draw());

    presented = true;
    driver.setFpsLimit(0);
    EXPECT_FALSE(driver.draw());
}

TEST(FrameDriver, FrameNotDueWithinInterval) {
    FrameDriver driver([] { return true; });
    driver.setFpsLimit(4);

    EXPECT_TRUE(driver.isFrameDue());
    EXPECT_FALSE(driver.isFrameDue());

    std::this_thread::sleep_for(300ms);
    EXPECT_TRUE(driver.isFrameDue());
}

// 늦게 깨어난 만큼 다음 프레임을 당겨서 목표 FPS를 지킴
TEST(FrameDriver, LateFrameDoesNotDelayTheNextOne) {
    FrameDriver driver([] { return true; });
    driver.setFpsLimit(5);
    ASSERT_TRUE(driver.isFrameDue());

    std::this_thread::sleep_for(260ms);
    ASSERT_TRUE(driver.isFrameDue());
    EXPECT_LE(driver.untilNextFrame(), 170ms);
}

TEST(FrameDriver, FarBehindScheduleRestartsFromNow) {
    FrameDriver driver([] { return true; });
    driver.setFpsLimit(10);
    ASSERT_TRUE(driver.isFrameDue());

    std::this_thread::sleep_for(250ms);
    ASSERT_TRUE(driver.isFrameDue());
    EXPECT_FALSE(driver.isFrameDue());
    EXPECT_GT(driver.untilNextFrame(), 20ms);
}

TEST(FrameDriver, UntilNextFrameCountsDownToInterval) {
    FrameDriver driver([] { return true; });
    driver.setFpsLimit(5);
    ASSERT_TRUE(driver.isFrameDue());

    auto left = driver.untilNextFrame();
    EXPECT_GT(left, 0ns);
    EXPECT_LE(left, 200ms);

    std::this_thread::sleep_for(260ms);
    EXPECT_EQ(driver.untilNextFrame(), 0ns);
}

TEST(FrameDriver, DrawNowWithinIntervalDrawsOnce) {
    int calls = 0;
    FrameDriver driver([&] { calls++; return true; });
    driver.setFpsLimit(4);

    EXPECT_TRUE(driver.drawNow());
    for (int k = 0; k < 5; k++)
        EXPECT_FALSE(driver.drawNow());
    EXPECT_EQ(calls, 1);
}

TEST(FrameDriver, SkippedDrawNowLeavesOneFrameForNextTick) {
    int calls = 0;
    FrameDriver driver([&] { calls++; return true; });
    driver.setFpsLimit(4);

    ASSERT_TRUE(driver.drawNow());
    ASSERT_FALSE(driver.drawNow());
    EXPECT_FALSE(driver.isFrameDue());

    std::this_thread::sleep_for(300ms);
    ASSERT_TRUE(driver.isFrameDue());
    driver.draw();
    EXPECT_FALSE(driver.isFrameDue());
    EXPECT_EQ(calls, 2);
}

TEST(FrameDriver, TickAfterSkippedDrawNowDrawsLatestSize) {
    int size = 0;
    int drawnSize = -1;
    FrameDriver driver([&] { drawnSize = size; return true; });
    driver.setFpsLimit(4);

    size = 100;
    ASSERT_TRUE(driver.drawNow());
    size = 200;
    ASSERT_FALSE(driver.drawNow());
    EXPECT_EQ(drawnSize, 100);

    std::this_thread::sleep_for(300ms);
    ASSERT_TRUE(driver.isFrameDue());
    driver.draw();
    EXPECT_EQ(drawnSize, 200);
}

TEST(FrameDriver, UnlimitedFpsDrawNowAlwaysDraws) {
    int calls = 0;
    FrameDriver driver([&] { calls++; return true; });
    driver.setFpsLimit(-1);

    for (int k = 0; k < 3; k++)
        EXPECT_TRUE(driver.drawNow());
    EXPECT_EQ(calls, 3);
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
        return true;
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
            return false;
        // 정체 판정(33ms) 뒤 타이머 콜백이 draw를 시도하는 구간
        std::this_thread::sleep_for(300ms);
        ctx->driver->stop();
        ctx->stopped = true;
        return true;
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
    FrameDriver driver([&] { calls++; return true; });

    for (int k = 0; k < 20; k++) {
        driver.start();
        std::this_thread::sleep_for(5ms);
        driver.stop();
        EXPECT_EQ(FrameDriver::liveTimerStatesForTest(), 0) << "k=" << k;
    }
}

TEST(FrameDriver, SuspendedVSyncPresentsWithoutVSyncAndKeepsSetting) {
    FrameDriver driver([] { return true; });
    EXPECT_TRUE(driver.presentsWithVSync());

    driver.setVSyncSuspended(true);
    EXPECT_FALSE(driver.presentsWithVSync());
    EXPECT_TRUE(driver.getVSync());

    driver.setVSyncSuspended(false);
    EXPECT_TRUE(driver.presentsWithVSync());

    driver.setVSync(false);
    EXPECT_FALSE(driver.presentsWithVSync());
}
