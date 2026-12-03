#include <gtest/gtest.h>

import property;

TEST(Property, NoModification) {
    Property<bool> asdf = false;
    EXPECT_FALSE(asdf);

    asdf = true;
    EXPECT_TRUE(asdf);
}

TEST(Property, Comparison) {
    Property<int> val1 = 5;
    Property<int> val2 = 5;
    Property<int> val3 = 6;

    EXPECT_TRUE(val1 == val2);
    EXPECT_FALSE(val1 != val2);

    EXPECT_TRUE(val1 <= val3);
    EXPECT_FALSE(val3 <= val1);
}

TEST(Property, BindSet) {
    Property<int> val = 1;
    int calls = 0;
    int b_old = 0, b_req = 0;

    val.bindSet([&](const int& old, const int& req) {
        calls++;
        b_old = old;
        b_req = req;

        return 5;
    });

    val = 2;

    EXPECT_EQ(int(val), 5);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(b_old, 1);
    EXPECT_EQ(b_req, 2);
}

TEST(Property, BindSetCanRejectValue) {
    Property<bool> val = false;
    val.bindSet([](const bool& old, const bool&) { return old; });

    val = true;

    EXPECT_FALSE(val);
}

TEST(Property, BindGet) {
    Property<int> val = 1;
    int calls = 0;
    int b_now = 0;

    val.bindGet([&](const int& now) {
        calls++;
        b_now = now;

        return 7;
    });

    EXPECT_EQ(int(val), 7);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(b_now, 1);
}
