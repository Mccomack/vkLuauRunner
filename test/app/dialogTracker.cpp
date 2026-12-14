#include <gtest/gtest.h>
import std;
import dialogTracker;

namespace {
    using namespace std::chrono_literals;
    using Clock = DialogTracker::Clock;

    struct FakeDismisser {
        std::vector<void*> calls;
        // 끝내기를 받으면 바로 돌려줄 표
        std::optional<DialogTracker::Ticket> returnsNow;
        DialogTracker* tracker = nullptr;

        DialogTracker::Dismiss fn() {
            return [this](void* parent) {
                calls.push_back(parent);
                if (returnsNow && tracker)
                    tracker->returned(*returnsNow);
            };
        }
    };

    void* const kA = reinterpret_cast<void*>(0x1000);
    void* const kB = reinterpret_cast<void*>(0x2000);
    const Clock::time_point t0{};
}

TEST(DialogTracker, WindowWithoutADialogIsFreedAtOnce) {
    FakeDismisser d;
    DialogTracker t(d.fn(), 3s);
    t.opened(kB);

    EXPECT_TRUE(t.release(kA, t0));
    EXPECT_TRUE(d.calls.empty());
    EXPECT_FALSE(t.releasing());
}

TEST(DialogTracker, WaitsForTheDialogThenFreesOnALaterCall) {
    FakeDismisser d;
    DialogTracker t(d.fn(), 3s);
    auto ticket = t.opened(kA);

    EXPECT_FALSE(t.release(kA, t0));
    EXPECT_EQ(d.calls, (std::vector<void*>{kA}));
    EXPECT_TRUE(t.releasing());

    t.returned(ticket);
    EXPECT_TRUE(t.release(kA, t0 + 10ms));
    EXPECT_FALSE(t.releasing());
}

TEST(DialogTracker, SynchronousReturnStillWaitsOneMoreCall) {
    FakeDismisser d;
    DialogTracker t(d.fn(), 3s);
    d.tracker = &t;
    d.returnsNow = t.opened(kA);

    EXPECT_FALSE(t.release(kA, t0));
    EXPECT_TRUE(t.release(kA, t0 + 1ms));
}

TEST(DialogTracker, RetriesDismissAtAnInterval) {
    FakeDismisser d;
    DialogTracker t(d.fn(), 3s);
    t.opened(kA);

    t.release(kA, t0);
    t.release(kA, t0 + 50ms);
    EXPECT_EQ(d.calls.size(), 1u);
    t.release(kA, t0 + DialogTracker::kRetry);
    EXPECT_EQ(d.calls.size(), 2u);
}

TEST(DialogTracker, GivesUpAfterPatienceAndIgnoresTheLateReturn) {
    FakeDismisser d;
    DialogTracker t(d.fn(), 3s);
    auto stale = t.opened(kA);

    EXPECT_FALSE(t.release(kA, t0));
    EXPECT_FALSE(t.release(kA, t0 + 2s));
    EXPECT_TRUE(t.release(kA, t0 + 3s));
    EXPECT_FALSE(t.releasing());

    // 같은 주소의 새 창
    auto fresh = t.opened(kA);
    t.returned(stale);
    EXPECT_FALSE(t.release(kA, t0 + 4s));
    t.returned(fresh);
    EXPECT_TRUE(t.release(kA, t0 + 5s));
}

TEST(DialogTracker, WithoutPatienceWaitsUntilTheDialogReturns) {
    FakeDismisser d;
    DialogTracker t(d.fn(), std::nullopt);
    auto ticket = t.opened(kA);

    EXPECT_FALSE(t.release(kA, t0));
    EXPECT_FALSE(t.release(kA, t0 + 1h));
    t.returned(ticket);
    EXPECT_TRUE(t.release(kA, t0 + 1h + 1ms));
}

TEST(DialogTracker, EveryDialogOfTheWindowMustReturn) {
    FakeDismisser d;
    DialogTracker t(d.fn(), 3s);
    auto first = t.opened(kA);
    auto second = t.opened(kA);

    EXPECT_FALSE(t.release(kA, t0));
    t.returned(first);
    EXPECT_FALSE(t.release(kA, t0 + 1ms));
    t.returned(second);
    EXPECT_TRUE(t.release(kA, t0 + 2ms));
}

TEST(DialogTracker, ReturnFromAnotherThread) {
    FakeDismisser d;
    DialogTracker t(d.fn(), 3s);
    auto ticket = t.opened(kA);

    EXPECT_FALSE(t.release(kA, t0));
    std::thread([&] { t.returned(ticket); }).join();
    EXPECT_TRUE(t.release(kA, t0 + 1ms));
}
