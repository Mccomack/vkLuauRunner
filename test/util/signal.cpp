#include <gtest/gtest.h>

import signal;
import std;

TEST(Signal, Logic) {
    Signal<int> sig;

    int didFired = 0;
    int in = 0;

    auto conn = sig.connect([&](const int& oin) {
        didFired++;
        in = oin;
    });

    sig.fire(42);

    EXPECT_EQ(didFired, 1);
    EXPECT_EQ(in, 42);
}

TEST(Signal, Disconnect) {
    Signal sig;

    int didFired = 0;
    auto conn = sig.connect([&]() { didFired++; });

    int didFired1 = 0;

    auto conn1 = sig.connect([&]() { didFired1++; });

    sig.fire();

    conn.disconnect();

    sig.fire();

    EXPECT_EQ(didFired, 1);
    EXPECT_EQ(didFired1, 2);
}

TEST(Signal, SelfDisconnectKeepsCallbackAliveUntilReturn) {
    Signal<> sig;
    bool destroyed = false;
    bool destroyedDuringCall = true;
    int calls = 0;

    Signal<>::Connection conn;
    {
        std::shared_ptr<int> token(new int(0), [&](int* p) {
            destroyed = true;
            delete p;
        });
        conn = sig.connect([&, token] {
            calls++;
            conn.disconnect();
            destroyedDuringCall = destroyed;
        });
    }

    sig.fire();
    sig.fire();

    EXPECT_EQ(calls, 1);
    EXPECT_FALSE(destroyedDuringCall);
    EXPECT_TRUE(destroyed);
}
