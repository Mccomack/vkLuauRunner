#include <gtest/gtest.h>
import std;
import notify;
import utf8;

using namespace std::chrono_literals;

namespace {
    struct FakeBackend : notify::Backend {
        bool isSupported = true;
        bool fail = false;
        int nextId = 100;
        std::vector<notify::Notice> shown;
        std::vector<int> closed;

        bool supported() const override { return isSupported; }
        int show(const notify::Notice& n) override {
            if (fail)
                throw std::runtime_error("backend failed");
            shown.push_back(n);
            return nextId++;
        }
        void close(int id) override { closed.push_back(id); }
    };

    struct Fixture {
        FakeBackend* fake = nullptr;
        notify::Center::Clock::time_point t{};
        std::unique_ptr<notify::Center> center;

        explicit Fixture(notify::Limits limits = {}) {
            auto b = std::make_unique<FakeBackend>();
            fake = b.get();
            center = std::make_unique<notify::Center>(
                std::move(b), limits, [this] { return t; }
            );
        }

        static notify::Notice notice(std::string title, std::string body = "b") {
            return notify::Notice{std::move(title), std::move(body)};
        }
    };
}

TEST(NotifyCenter, PassesNoticeToBackendAndReturnsItsId) {
    Fixture f;
    notify::Notice n{"Title", "Body", "Sub", true};

    EXPECT_EQ(f.center->show(n), 100);
    ASSERT_EQ(f.fake->shown.size(), 1u);
    EXPECT_EQ(f.fake->shown[0].title, "Title");
    EXPECT_EQ(f.fake->shown[0].body, "Body");
    EXPECT_EQ(f.fake->shown[0].subtitle, "Sub");
    EXPECT_TRUE(f.fake->shown[0].silent);
}

TEST(NotifyCenter, RejectsEmptyTitle) {
    Fixture f;
    EXPECT_THROW(f.center->show(Fixture::notice("")), std::invalid_argument);
    EXPECT_TRUE(f.fake->shown.empty());
}

TEST(NotifyCenter, RejectsTooLongText) {
    notify::Limits limits;
    limits.title = 4;
    limits.body = 8;
    Fixture f(limits);

    EXPECT_THROW(f.center->show(Fixture::notice("12345")), std::invalid_argument);
    EXPECT_THROW(
        f.center->show(Fixture::notice("t", "123456789")), std::invalid_argument
    );
    EXPECT_NO_THROW(f.center->show(Fixture::notice("1234", "12345678")));
    EXPECT_EQ(f.fake->shown.size(), 1u);
}

TEST(NotifyCenter, RejectsNulAndInvalidUtf8) {
    Fixture f;
    EXPECT_THROW(
        f.center->show(Fixture::notice(std::string("a\0b", 3))),
        std::invalid_argument
    );
    EXPECT_THROW(
        f.center->show(Fixture::notice("t", "bad \xC3")), std::invalid_argument
    );
    notify::Notice sub{"t", "b", "\xFF"};
    EXPECT_THROW(f.center->show(sub), std::invalid_argument);
    EXPECT_TRUE(f.fake->shown.empty());
}

TEST(NotifyCenter, AcceptsMultibyteText) {
    Fixture f;
    EXPECT_NO_THROW(f.center->show(Fixture::notice("알림 \xEF\xBF\xBD", "본문")));
}

TEST(NotifyCenter, RateLimitsWithinWindow) {
    notify::Limits limits;
    limits.burst = 3;
    limits.window = 1s;
    Fixture f(limits);

    for (int i = 0; i < 3; i++)
        f.center->show(Fixture::notice("t"));
    EXPECT_THROW(f.center->show(Fixture::notice("t")), std::runtime_error);

    f.t += 999ms;
    EXPECT_THROW(f.center->show(Fixture::notice("t")), std::runtime_error);

    f.t += 1ms;
    EXPECT_NO_THROW(f.center->show(Fixture::notice("t")));
    EXPECT_EQ(f.fake->shown.size(), 4u);
}

TEST(NotifyCenter, FailedShowDoesNotUseTheRateBudget) {
    notify::Limits limits;
    limits.burst = 1;
    Fixture f(limits);

    f.fake->fail = true;
    EXPECT_THROW(f.center->show(Fixture::notice("t")), std::runtime_error);
    f.fake->fail = false;
    EXPECT_NO_THROW(f.center->show(Fixture::notice("t")));
}

TEST(NotifyCenter, UnsupportedBackendThrows) {
    Fixture f;
    f.fake->isSupported = false;
    EXPECT_FALSE(f.center->supported());
    EXPECT_THROW(f.center->show(Fixture::notice("t")), std::runtime_error);
}

TEST(NotifyCenter, NullBackendWhenNoneGiven) {
    notify::Center center(nullptr);
    EXPECT_FALSE(center.supported());
    EXPECT_THROW(center.show(Fixture::notice("t")), std::runtime_error);
}

TEST(NotifyCenter, ResolveReportsEachOpenNoticeOnce) {
    Fixture f;
    int id = f.center->show(Fixture::notice("t"));

    EXPECT_TRUE(f.center->resolve(id));
    EXPECT_FALSE(f.center->resolve(id));
    EXPECT_FALSE(f.center->resolve(12345));
}

TEST(NotifyCenter, CloseOnlyClosesOpenNotices) {
    Fixture f;
    int id = f.center->show(Fixture::notice("t"));

    EXPECT_TRUE(f.center->close(id));
    EXPECT_FALSE(f.center->close(id));
    EXPECT_EQ(f.fake->closed, (std::vector<int>{id}));
    EXPECT_FALSE(f.center->resolve(id));
}

TEST(NotifyCenter, ForgetsOldestBeyondTrackedLimit) {
    notify::Limits limits;
    limits.tracked = 2;
    limits.burst = 10;
    Fixture f(limits);

    int a = f.center->show(Fixture::notice("t"));
    int b = f.center->show(Fixture::notice("t"));
    int c = f.center->show(Fixture::notice("t"));

    EXPECT_FALSE(f.center->resolve(a));
    EXPECT_TRUE(f.center->resolve(b));
    EXPECT_TRUE(f.center->resolve(c));
}

TEST(NotifyValidText, ChecksNulAndUtf8) {
    EXPECT_TRUE(notify::validText("plain"));
    EXPECT_TRUE(notify::validText(""));
    EXPECT_TRUE(notify::validText("\xEF\xBF\xBD"));
    EXPECT_FALSE(notify::validText(std::string("\0", 1)));
    EXPECT_FALSE(notify::validText("\xED\xA0\x80"));
    EXPECT_FALSE(notify::validText("\xC0\xAF"));
}

TEST(Utf8Valid, AcceptsValidAndRejectsBrokenSequences) {
    EXPECT_TRUE(utf8::valid("한글 abc \xF0\x9F\x98\x80"));
    EXPECT_TRUE(utf8::valid("x\xEF\xBF\xBDy"));
    EXPECT_FALSE(utf8::valid("\xE0\x80\x80"));
    EXPECT_FALSE(utf8::valid("abc\xE2\x82"));
    EXPECT_FALSE(utf8::valid("\x80"));
}
