#include <gtest/gtest.h>

import signal_safe;
import std;

using namespace std::chrono_literals;

namespace {
    // 교착이면 테스트 프로세스가 멈추지 않도록 바로 종료
    template <typename F>
    void mustFinish(F f) {
        auto done = std::make_shared<std::promise<void>>();
        auto future = done->get_future();
        std::thread t([f = std::move(f), done] {
            f();
            done->set_value();
        });
        if (future.wait_for(10s) != std::future_status::ready) {
            std::fprintf(stderr, "deadlock: did not finish in 10s\n");
            std::fflush(stderr);
            std::_Exit(1);
        }
        t.join();
    }
}

TEST(SafeSignal, FireAndDisconnect) {
    SafeSignal<int> sig;
    int sum = 0;
    auto conn = sig.connect([&](int v) { sum += v; });

    sig.fire(2);
    conn.disconnect();
    sig.fire(3);

    EXPECT_EQ(sum, 2);
}

TEST(SafeSignal, ConnectionDestructorDisconnects) {
    SafeSignal<> sig;
    int calls = 0;
    {
        auto conn = sig.connect([&] { calls++; });
        sig.fire();
    }
    sig.fire();

    EXPECT_EQ(calls, 1);
}

TEST(SafeSignal, SelfDisconnectKeepsCallbackAliveUntilReturn) {
    SafeSignal<> sig;
    SafeSignal<>::Connection conn;
    auto token = std::make_shared<int>(7);
    std::weak_ptr<int> watch = token;
    int calls = 0;
    int seen = 0;

    conn = sig.connect([&, token = std::move(token)] {
        calls++;
        conn.disconnect();
        seen = *token;
    });
    sig.fire();
    sig.fire();

    EXPECT_EQ(calls, 1);
    EXPECT_EQ(seen, 7);
    EXPECT_TRUE(watch.expired());
}

TEST(SafeSignal, DisconnectingLaterSlotDuringFireSkipsIt) {
    SafeSignal<> sig;
    SafeSignal<>::Connection second;
    int secondCalls = 0;

    auto first = sig.connect([&] { second.disconnect(); });
    second = sig.connect([&] { secondCalls++; });
    sig.fire();

    EXPECT_EQ(secondCalls, 0);
}

TEST(SafeSignal, CrossDisconnectFromTwoThreadsCompletes) {
    for (int round = 0; round < 20; ++round) {
        SafeSignal<> a;
        SafeSignal<> b;
        SafeSignal<>::Connection connA;
        SafeSignal<>::Connection connB;
        std::barrier bothInside(2);

        connA = a.connect([&] {
            bothInside.arrive_and_wait();
            connB.disconnect();
        });
        connB = b.connect([&] {
            bothInside.arrive_and_wait();
            connA.disconnect();
        });

        mustFinish([&] {
            std::thread t1([&] { a.fire(); });
            std::thread t2([&] { b.fire(); });
            t1.join();
            t2.join();
        });
    }
}

TEST(SafeSignal, DisconnectWhileHoldingLockTheCallbackWantsCompletes) {
    SafeSignal<> sig;
    std::mutex m;
    std::atomic<bool> entered{false};
    int calls = 0;

    auto conn = sig.connect([&] {
        entered = true;
        entered.notify_one();
        std::scoped_lock lock(m);
        calls++;
    });

    mustFinish([&] {
        std::unique_lock lock(m);
        std::thread firer([&] { sig.fire(); });
        entered.wait(false);
        conn.disconnect();
        lock.unlock();
        firer.join();
    });

    sig.fire();
    EXPECT_EQ(calls, 1);
}

TEST(SafeSignal, TrackedOwnerIsCalledOnlyWhileAlive) {
    struct Owner {
        int* total;
        void hit(int v) { *total += v; }
    };
    int total = 0;
    SafeSignal<int> sig;
    auto owner = std::make_shared<Owner>(&total);

    auto conn = sig.connect(std::weak_ptr<Owner>(owner), &Owner::hit);
    sig.fire(2);
    owner.reset();
    sig.fire(5);

    EXPECT_EQ(total, 2);
}

TEST(SafeSignal, TrackedOwnerIsHeldDuringCall) {
    struct Owner {
        bool* destroyed;
        ~Owner() { *destroyed = true; }
    };
    bool destroyed = false;
    bool destroyedInside = true;
    SafeSignal<> sig;
    auto owner = std::make_shared<Owner>(&destroyed);

    auto conn = sig.connect(std::weak_ptr<Owner>(owner), [&](Owner&) {
        owner.reset();
        destroyedInside = destroyed;
    });
    sig.fire();

    EXPECT_FALSE(destroyedInside);
    EXPECT_TRUE(destroyed);

    int after = 0;
    auto other = sig.connect([&] { after++; });
    sig.fire();
    EXPECT_EQ(after, 1);
}

TEST(SafeSignal, ConcurrentFireAndConnectChurn) {
    SafeSignal<int> sig;
    std::atomic<int> total{0};
    std::atomic<bool> stop{false};

    auto keep = sig.connect([&](int v) { total += v; });

    std::vector<std::thread> firers;
    for (int i = 0; i < 4; ++i)
        firers.emplace_back([&] {
            while (!stop)
                sig.fire(1);
        });

    mustFinish([&] {
        for (int i = 0; i < 2000; ++i) {
            auto owner = std::make_shared<int>(i);
            auto c = sig.connect(std::weak_ptr<int>(owner), [](int&, int) {});
            if (i % 2)
                owner.reset();
        }
    });
    stop = true;
    for (auto& t : firers)
        t.join();

    EXPECT_GT(total.load(), 0);
}
