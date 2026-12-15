#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import notify;

using namespace std::chrono_literals;
using luau::object::NotificationObject;

namespace {
    struct FakeBackend : notify::Backend {
        bool isSupported = true;
        int nextId = 7;
        std::vector<notify::Notice> shown;
        std::vector<int> closed;

        bool supported() const override { return isSupported; }
        int show(const notify::Notice& n) override {
            shown.push_back(n);
            return nextId++;
        }
        void close(int id) override { closed.push_back(id); }
    };

    constexpr const char* kPrologue =
        "local Notification = engine:GetService('Notification') ";

    struct Fixture {
        FakeBackend* fake;
        notify::Center center;
        NotificationObject object{center};
        luau::State main;
        std::optional<luau::Environment> holder;

        static std::unique_ptr<FakeBackend> make(FakeBackend*& out) {
            auto b = std::make_unique<FakeBackend>();
            out = b.get();
            return b;
        }

        explicit Fixture(
            luau::Capability caps = luau::kDefaultCapabilities,
            notify::Limits limits = {}
        )
            : center(make(fake), limits),
              main(caps) {
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::object::addService(*main, object.info());
            luau::sandbox(main);
            holder.emplace(main);
            luau::sandbox(*holder);
        }

        std::string run(const std::string& src) {
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(**holder, kPrologue + src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        // 오류 난 스레드는 다시 못 씀: 전역을 공유하는 자식 스레드에서 실행
        std::string error(const std::string& src) {
            lua_State* th = lua_newthread(**holder);
            std::string message;
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(th, kPrologue + src);
            } catch (const std::exception& e) {
                message = e.what();
            }
            testing::internal::GetCapturedStdout();
            lua_pop(**holder, 1);
            return message;
        }

        static std::string pump() {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + 2000ms;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }
    };
}

TEST(Notification, ShowReturnsIdAndReachesBackend) {
    Fixture f;

    std::string out = f.run(
        "local id = Notification:Show('Hello', 'World', { Subtitle = 'Sub', "
        "Silent = true }) print('id=' .. id)"
    );

    EXPECT_THAT(out, testing::HasSubstr("id=7"));
    ASSERT_EQ(f.fake->shown.size(), 1u);
    EXPECT_EQ(f.fake->shown[0].title, "Hello");
    EXPECT_EQ(f.fake->shown[0].body, "World");
    EXPECT_EQ(f.fake->shown[0].subtitle, "Sub");
    EXPECT_TRUE(f.fake->shown[0].silent);
}

TEST(Notification, BodyAndOptionsAreOptional) {
    Fixture f;

    f.run("Notification:Show('Only title')");

    ASSERT_EQ(f.fake->shown.size(), 1u);
    EXPECT_EQ(f.fake->shown[0].body, "");
    EXPECT_FALSE(f.fake->shown[0].silent);
}

TEST(Notification, SupportedReflectsBackend) {
    Fixture f;
    EXPECT_THAT(
        f.run("print('s=' .. tostring(Notification.Supported))"),
        testing::HasSubstr("s=true")
    );

    f.fake->isSupported = false;
    EXPECT_THAT(
        f.run("print('s=' .. tostring(Notification.Supported))"),
        testing::HasSubstr("s=false")
    );
    EXPECT_THAT(
        f.error("Notification:Show('x')"), testing::HasSubstr("not supported")
    );
    EXPECT_THAT(
        f.error("Notification.Supported = true"), testing::HasSubstr("read-only")
    );
}

TEST(Notification, BadArgumentsAreScriptErrors) {
    Fixture f;

    EXPECT_THAT(f.error("Notification:Show()"), testing::HasSubstr("title must be a string"));
    EXPECT_THAT(f.error("Notification:Show(1)"), testing::HasSubstr("title must be a string"));
    EXPECT_THAT(f.error("Notification:Show('')"), testing::HasSubstr("must not be empty"));
    EXPECT_THAT(f.error("Notification:Show('t', {})"), testing::HasSubstr("body must be a string"));
    EXPECT_THAT(f.error("Notification:Show('t', 'b', 5)"), testing::HasSubstr("options must be a table"));
    EXPECT_THAT(
        f.error("Notification:Show('t', 'b', { Subtitle = 3 })"),
        testing::HasSubstr("Subtitle must be a string")
    );
    EXPECT_THAT(
        f.error("Notification:Show('t', 'b', { Silent = 'yes' })"),
        testing::HasSubstr("Silent must be a boolean")
    );
    EXPECT_THAT(f.error("Notification:Show('a\\0b')"), testing::HasSubstr("NUL"));
    EXPECT_THAT(
        f.error("Notification:Show(string.rep('x', 300))"),
        testing::HasSubstr("longer than 256")
    );
    EXPECT_TRUE(f.fake->shown.empty());
}

TEST(Notification, RateLimitIsScriptError) {
    notify::Limits limits;
    limits.burst = 2;
    limits.window = 10s;
    Fixture f(luau::kDefaultCapabilities, limits);

    std::string out = f.run(
        "Notification:Show('a') Notification:Show('b') "
        "local ok, err = pcall(function() Notification:Show('c') end) "
        "print('ok=' .. tostring(ok) .. ' ' .. tostring(err))"
    );

    EXPECT_THAT(out, testing::HasSubstr("ok=false"));
    EXPECT_THAT(out, testing::HasSubstr("too many notifications"));
    EXPECT_EQ(f.fake->shown.size(), 2u);
}

TEST(Notification, ShowNeedsNotificationCapability) {
    Fixture low(luau::Capability::eNone);

    EXPECT_THAT(
        low.run("print('s=' .. tostring(Notification.Supported))"),
        testing::HasSubstr("s=true")
    );
    EXPECT_THAT(low.error("Notification:Show('x')"), testing::HasSubstr("permission: \"notification\""));
    EXPECT_THAT(low.error("Notification:Close(1)"), testing::HasSubstr("permission: \"notification\""));
    EXPECT_TRUE(low.fake->shown.empty());
}

TEST(Notification, ClickedFiresOncePerNotice) {
    Fixture f;
    f.run(
        "Notification.Clicked:Connect(function(id) print('clicked=' .. id) end) "
        "Notification.Closed:Connect(function(id) print('closed=' .. id) end) "
        "Notification:Show('t')"
    );
    Fixture::pump();

    f.object.notifyEvent(7, notify::EventKind::Clicked);
    f.object.notifyEvent(7, notify::EventKind::Closed);
    f.object.notifyEvent(99, notify::EventKind::Clicked);
    std::string out = Fixture::pump();

    EXPECT_THAT(out, testing::HasSubstr("clicked=7"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("closed=")));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("clicked=99")));
}

TEST(Notification, CloseFiresClosedAndClosesBackend) {
    Fixture f;
    f.run(
        "Notification.Closed:Connect(function(id) print('closed=' .. id) end) "
        "local id = Notification:Show('t') Notification:Close(id) "
        "Notification:Close(id) Notification:Close(12345)"
    );
    std::string out = Fixture::pump();

    EXPECT_THAT(out, testing::HasSubstr("closed=7"));
    EXPECT_EQ(f.fake->closed, (std::vector<int>{7}));

    f.object.notifyEvent(7, notify::EventKind::Closed);
    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("closed=")));
}

TEST(Notification, BackendClosedEventReachesScript) {
    Fixture f;
    f.run(
        "Notification.Closed:Connect(function(id) print('closed=' .. id) end) "
        "Notification:Show('t') Notification:Show('u')"
    );
    Fixture::pump();

    f.object.notifyEvent(8, notify::EventKind::Closed);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("closed=8"));
}
