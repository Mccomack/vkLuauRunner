#include <gtest/gtest.h>
import std;
import graphic;

using graphic::acquire::Image;
using graphic::acquire::Outcome;
using graphic::acquire::Phase;
using graphic::acquire::Result;
using graphic::acquire::SwapchainOutOfDate;
using graphic::acquire::Taken;
using graphic::acquire::Token;
using namespace std::chrono_literals;

namespace {
    std::optional<std::uint32_t> imageOf(const std::optional<Taken>& taken) {
        if (!taken || !std::holds_alternative<Image>(*taken))
            return std::nullopt;
        return std::get<Image>(*taken).index;
    }

    bool isOutOfDate(const std::optional<Taken>& taken) {
        return taken && std::holds_alternative<SwapchainOutOfDate>(*taken);
    }

    Token::Clock::time_point soon() { return Token::Clock::now() + 20ms; }

    void runAcquirer(Token& token, std::function<Result()> acquire) {
        while (token.waitToAcquire())
            token.finishAcquire(acquire());
    }
}

TEST(AcquireAhead, StartsOwnedByMain) {
    Token token;
    EXPECT_EQ(token.phase(), Phase::MainOwned);
}

TEST(AcquireAhead, HandsAnImageFromAcquirerToMainAndBack) {
    Token token;
    ASSERT_TRUE(token.release());
    EXPECT_EQ(token.phase(), Phase::Pending);

    ASSERT_TRUE(token.waitToAcquire());
    EXPECT_EQ(token.phase(), Phase::Acquiring);
    token.finishAcquire({Outcome::Acquired, 2});
    EXPECT_EQ(token.phase(), Phase::Ready);

    EXPECT_EQ(imageOf(token.waitReady(soon())), 2u);
    EXPECT_EQ(token.phase(), Phase::MainOwned);
    EXPECT_TRUE(token.release());
}

TEST(AcquireAhead, MainCannotTakeBeforeReady) {
    Token token;
    EXPECT_EQ(token.tryTake(), std::nullopt);

    token.release();
    EXPECT_EQ(token.tryTake(), std::nullopt);
    EXPECT_EQ(token.waitReady(soon()), std::nullopt);

    token.waitToAcquire();
    EXPECT_EQ(token.tryTake(), std::nullopt);
    EXPECT_EQ(token.phase(), Phase::Acquiring);
}

TEST(AcquireAhead, ReleaseNeedsMainOwnership) {
    Token token;
    token.release();
    EXPECT_FALSE(token.release());
    token.waitToAcquire();
    EXPECT_FALSE(token.release());
    token.finishAcquire({Outcome::Acquired, 0});
    EXPECT_FALSE(token.release());
}

TEST(AcquireAhead, NotReadyAndTimeoutRetryWithoutWakingMain) {
    int wakes = 0;
    Token token([&wakes] { wakes++; });
    token.release();

    for (Outcome failed : {Outcome::NotReady, Outcome::Timeout}) {
        ASSERT_TRUE(token.waitToAcquire());
        token.finishAcquire({failed, 0});
        EXPECT_EQ(token.phase(), Phase::Pending);
        EXPECT_EQ(token.tryTake(), std::nullopt);
    }
    EXPECT_EQ(wakes, 0);
}

TEST(AcquireAhead, OutOfDateGoesToMainForRecreation) {
    int wakes = 0;
    Token token([&wakes] { wakes++; });
    token.release();
    token.waitToAcquire();
    token.finishAcquire({Outcome::OutOfDate, 0});

    EXPECT_EQ(token.phase(), Phase::OutOfDate);
    EXPECT_EQ(wakes, 1);
    EXPECT_TRUE(isOutOfDate(token.tryTake()));
    EXPECT_EQ(token.phase(), Phase::MainOwned);
}

TEST(AcquireAhead, WakesMainOncePerReadyImage) {
    int wakes = 0;
    Token token([&wakes] { wakes++; });
    for (std::uint32_t i = 0; i < 3; i++) {
        token.release();
        token.waitToAcquire();
        token.finishAcquire({Outcome::Acquired, i});
        token.tryTake();
    }
    EXPECT_EQ(wakes, 3);
}

TEST(AcquireAhead, InvalidateReportsTheDiscardedImage) {
    Token token;
    token.release();
    token.waitToAcquire();
    token.finishAcquire({Outcome::Acquired, 1});

    EXPECT_EQ(token.invalidate(), 1u);
    EXPECT_EQ(token.phase(), Phase::MainOwned);
    EXPECT_EQ(token.tryTake(), std::nullopt);
}

TEST(AcquireAhead, InvalidateWithoutAnImageDiscardsNothing) {
    Token token;
    EXPECT_EQ(token.invalidate(), std::nullopt);

    token.release();
    EXPECT_EQ(token.invalidate(), std::nullopt);
    EXPECT_EQ(token.phase(), Phase::MainOwned);

    token.release();
    token.waitToAcquire();
    token.finishAcquire({Outcome::OutOfDate, 0});
    EXPECT_EQ(token.invalidate(), std::nullopt);
    EXPECT_EQ(token.phase(), Phase::MainOwned);
}

TEST(AcquireAhead, InvalidateWaitsForAnAcquireInProgress) {
    Token token;
    token.release();
    ASSERT_TRUE(token.waitToAcquire());

    std::atomic<bool> finished = false;
    std::thread acquirer([&] {
        std::this_thread::sleep_for(30ms);
        finished = true;
        token.finishAcquire({Outcome::Acquired, 4});
    });
    EXPECT_EQ(token.invalidate(), 4u);
    EXPECT_TRUE(finished);
    EXPECT_EQ(token.phase(), Phase::MainOwned);
    acquirer.join();
}

TEST(AcquireAhead, StopEndsAWaitingAcquirer) {
    Token token;
    std::thread acquirer(
        runAcquirer, std::ref(token), [] { return Result{Outcome::Acquired}; }
    );
    std::this_thread::sleep_for(10ms);

    EXPECT_EQ(token.stop(), std::nullopt);
    acquirer.join();
    EXPECT_EQ(token.phase(), Phase::Stopped);
}

TEST(AcquireAhead, StopReportsTheDiscardedImageAndRefusesEverything) {
    Token token;
    token.release();
    token.waitToAcquire();
    token.finishAcquire({Outcome::Acquired, 3});

    EXPECT_EQ(token.stop(), 3u);
    EXPECT_FALSE(token.release());
    EXPECT_FALSE(token.waitToAcquire());
    EXPECT_EQ(token.tryTake(), std::nullopt);
    EXPECT_EQ(token.waitReady(soon()), std::nullopt);
    EXPECT_EQ(token.invalidate(), std::nullopt);
    EXPECT_EQ(token.stop(), std::nullopt);
    EXPECT_EQ(token.phase(), Phase::Stopped);
}

TEST(AcquireAhead, StopWakesMainWaitingForReady) {
    Token token;
    token.release();
    std::thread stopper([&] {
        std::this_thread::sleep_for(10ms);
        token.stop();
    });
    auto start = Token::Clock::now();
    EXPECT_EQ(token.waitReady(start + 5s), std::nullopt);
    EXPECT_LT(Token::Clock::now() - start, 5s);
    stopper.join();
}

TEST(AcquireAhead, NoImageIsLostOrHandedTwiceUnderContention) {
    std::atomic<int> wakes = 0;
    Token token([&wakes] { wakes++; });

    int acquired = 0;
    std::uint32_t next = 0;
    std::optional<std::uint32_t> lastAcquired;
    std::mutex acquiredMutex;
    std::thread acquirer(runAcquirer, std::ref(token), [&] {
        std::scoped_lock lock(acquiredMutex);
        switch (next++ % 7) {
            case 3: return Result{Outcome::NotReady};
            case 5: return Result{Outcome::Timeout};
            case 6: return Result{Outcome::OutOfDate};
        }
        acquired++;
        lastAcquired = next % 3;
        return Result{Outcome::Acquired, *lastAcquired};
    });

    int taken = 0;
    int discarded = 0;
    token.release();
    for (int i = 0; i < 2000; i++) {
        if (i % 13 == 0) {
            if (std::optional<std::uint32_t> lost = token.invalidate()) {
                discarded++;
                std::scoped_lock lock(acquiredMutex);
                EXPECT_EQ(lost, lastAcquired);
            }
            token.release();
            continue;
        }
        std::optional<Taken> got = token.waitReady(Token::Clock::now() + 1s);
        ASSERT_TRUE(got.has_value());
        if (std::optional<std::uint32_t> index = imageOf(got)) {
            taken++;
            std::scoped_lock lock(acquiredMutex);
            EXPECT_EQ(index, lastAcquired);
        }
        ASSERT_TRUE(token.release());
    }
    if (token.stop())
        discarded++;
    acquirer.join();

    EXPECT_EQ(acquired, taken + discarded);
    EXPECT_GE(wakes.load(), taken);
}
