#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::object::GlobalShortcutObject;
using luau::object::GlobalShortcutBackend;

namespace {
    struct FakeShortcuts : GlobalShortcutBackend {
        bool isSupported = true;
        std::set<std::string> registered;
        std::set<std::string> taken;
        int clears = 0;

        static std::string check(std::string_view a) {
            if (a.empty() || a == "bad")
                throw std::invalid_argument(std::format("invalid accelerator '{}'", a));
            return std::string(a);
        }

        bool supported() const override { return isSupported; }
        bool add(std::string_view a) override {
            std::string key = check(a);
            if (registered.size() >= 2)
                throw std::length_error("too many global shortcuts (max 2)");
            if (taken.contains(key))
                return false;
            return registered.insert(key).second;
        }
        bool remove(std::string_view a) override {
            return registered.erase(check(a)) > 0;
        }
        bool contains(std::string_view a) const override {
            return registered.contains(check(a));
        }
        void clear() override {
            clears++;
            registered.clear();
        }
    };

    struct Fixture {
        FakeShortcuts fake;
        GlobalShortcutObject shortcuts{fake};
        std::unique_ptr<luau::State> main;

        explicit Fixture(
            luau::Capability caps =
                luau::kDefaultCapabilities | luau::Capability::eShortcut
        )
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::object::addService(**main, shortcuts.info());
            luau::sandbox(*main);
        }

        // 같은 줄에 붙여 줄 번호 유지
        std::string run(const std::string& src) {
            return exec(
                "local GlobalShortcut = engine:GetService('GlobalShortcut') " + src
            );
        }

        // GetService를 거치지 않고 핸들을 전역으로 넘김: 멤버별 검사 확인용
        std::string exec(const std::string& src, bool handOver = false) {
            luau::Environment env(*main);
            luau::sandbox(env);
            if (handOver) {
                luau::pushObject(*env, shortcuts.info());
                lua_setglobal(*env, "GlobalShortcut");
            }
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        std::string error(const std::string& src, bool handOver = false) {
            try {
                handOver ? exec(src, true) : run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 2000ms) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }
    };
}

TEST(GlobalShortcut, RegisterReturnsBackendResult) {
    Fixture f;
    f.fake.taken.insert("Ctrl+Alt+T");

    EXPECT_THAT(
        f.run(
            "print(GlobalShortcut:Register('Ctrl+Alt+K'), "
            "GlobalShortcut:Register('Ctrl+Alt+K'), "
            "GlobalShortcut:Register('Ctrl+Alt+T'))"
        ),
        testing::HasSubstr("true\tfalse\tfalse")
    );
    EXPECT_EQ(f.fake.registered, std::set<std::string>{"Ctrl+Alt+K"});
}

TEST(GlobalShortcut, IsRegisteredAndUnregister) {
    Fixture f;
    f.run("GlobalShortcut:Register('Ctrl+Alt+K')");
    EXPECT_THAT(
        f.run(
            "local before = GlobalShortcut:IsRegistered('Ctrl+Alt+K') "
            "GlobalShortcut:Unregister('Ctrl+Alt+K') "
            "print(before, GlobalShortcut:IsRegistered('Ctrl+Alt+K'))"
        ),
        testing::HasSubstr("true\tfalse")
    );
    EXPECT_TRUE(f.fake.registered.empty());
}

TEST(GlobalShortcut, UnregisterAllClears) {
    Fixture f;
    f.run("GlobalShortcut:Register('A1') GlobalShortcut:Register('A2') GlobalShortcut:UnregisterAll()");
    EXPECT_EQ(f.fake.clears, 1);
    EXPECT_TRUE(f.fake.registered.empty());
}

TEST(GlobalShortcut, ErrorsReachTheScript) {
    Fixture f;
    EXPECT_THAT(f.error("GlobalShortcut:Register('bad')"), testing::HasSubstr("invalid accelerator 'bad'"));
    EXPECT_THAT(f.error("GlobalShortcut:Unregister('bad')"), testing::HasSubstr("invalid accelerator"));
    EXPECT_THAT(f.error("GlobalShortcut:IsRegistered('bad')"), testing::HasSubstr("invalid accelerator"));
    EXPECT_THAT(f.error("GlobalShortcut:Register()"), testing::HasSubstr("string expected"));

    f.run("GlobalShortcut:Register('A1') GlobalShortcut:Register('A2')");
    EXPECT_THAT(f.error("GlobalShortcut:Register('A3')"), testing::HasSubstr("too many global shortcuts"));
}

TEST(GlobalShortcut, SupportedIsReadOnly) {
    Fixture f;
    EXPECT_THAT(f.run("print(GlobalShortcut.Supported)"), testing::HasSubstr("true"));
    f.fake.isSupported = false;
    EXPECT_THAT(f.run("print(GlobalShortcut.Supported)"), testing::HasSubstr("false"));

    EXPECT_THAT(f.error("GlobalShortcut.Supported = false"), testing::HasSubstr("read-only"));

    Fixture low(luau::Capability::eNone);
    EXPECT_THAT(
        low.error("GlobalShortcut.Supported = false", true),
        testing::HasSubstr("read-only")
    );
}

TEST(GlobalShortcut, ServiceNeedsShortcutPermission) {
    for (luau::Capability caps :
         {luau::Capability::eNone, luau::kDefaultCapabilities})
        EXPECT_THAT(
            Fixture(caps).error("print('unreached')"),
            testing::AllOf(
                testing::HasSubstr("Cannot get service 'GlobalShortcut'"),
                testing::HasSubstr("permission: \"shortcut\"")
            )
        ) << static_cast<std::uint32_t>(caps);
}

TEST(GlobalShortcut, MethodsNeedShortcutPermission) {
    Fixture normal(luau::kDefaultCapabilities);
    for (const char* call : {
             "GlobalShortcut:Register('Ctrl+Alt+K')",
             "GlobalShortcut:Unregister('Ctrl+Alt+K')",
             "GlobalShortcut:UnregisterAll()",
             "GlobalShortcut:IsRegistered('Ctrl+Alt+K')",
         })
        EXPECT_THAT(
            normal.error(call, true),
            testing::HasSubstr("Cannot access. permission: \"shortcut\"")
        ) << call;

    EXPECT_THAT(
        normal.error("GlobalShortcut.Triggered:Connect(function() end)", true),
        testing::HasSubstr("Cannot connect")
    );
    EXPECT_TRUE(normal.fake.registered.empty());
    EXPECT_EQ(normal.fake.clears, 0);
}

TEST(GlobalShortcut, TriggeredCarriesAccelerator) {
    Fixture f;
    f.run(
        "GlobalShortcut.Triggered:Connect(function(...) "
        "print('hit#' .. select('#', ...) .. '=' .. (...)) end)"
    );
    f.shortcuts.notifyTriggered("CmdOrCtrl+Shift+K");
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("hit#1=CmdOrCtrl+Shift+K"));
}
