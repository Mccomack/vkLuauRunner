#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::object::PowerBackend;
using luau::object::PowerInfo;
using luau::object::PowerObject;
using luau::object::PowerState;

namespace {
    struct FakePower : PowerBackend {
        PowerInfo now{PowerState::OnBattery, 80, 3600};
        mutable int queries = 0;

        PowerInfo info() const override {
            queries++;
            return now;
        }
    };

    struct Fixture {
        FakePower fake;
        PowerObject power{fake};
        std::unique_ptr<luau::State> main;

        explicit Fixture(luau::Capability caps = luau::kDefaultCapabilities)
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::registerEnum(**main);
            luau::object::addService(**main, power.info());
            luau::sandbox(*main);
        }

        std::string run(const std::string& src) {
            luau::Environment env(*main);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(
                    *env, "local Power = engine:GetService('Power') " + src
                );
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        std::string error(const std::string& src) {
            try {
                run(src);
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

TEST(PowerChanged, ComparesStateAndPercentOnly) {
    PowerInfo a{PowerState::OnBattery, 80, 3600};
    EXPECT_FALSE(luau::object::powerChanged(a, a));
    EXPECT_FALSE(luau::object::powerChanged(a, PowerInfo{PowerState::OnBattery, 80, 10}));
    EXPECT_TRUE(luau::object::powerChanged(a, PowerInfo{PowerState::Charging, 80, 3600}));
    EXPECT_TRUE(luau::object::powerChanged(a, PowerInfo{PowerState::OnBattery, 79, 3600}));
    EXPECT_TRUE(luau::object::powerChanged(a, PowerInfo{PowerState::OnBattery, -1, 3600}));
}

TEST(Power, PropertiesReadBackend) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(Power.State, Power.Percent, Power.SecondsLeft, Power.OnBattery)"),
        testing::HasSubstr("OnBattery\t80\t3600\ttrue")
    );

    f.fake.now = PowerInfo{PowerState::Charging, 81, -1};
    EXPECT_THAT(
        f.run("print(Power.State, Power.Percent, Power.SecondsLeft, Power.OnBattery)"),
        testing::HasSubstr("Charging\t81\t-1\tfalse")
    );
}

TEST(Power, GetInfoLeavesUnknownValuesNil) {
    Fixture f;
    f.fake.now = PowerInfo{PowerState::NoBattery, -1, -1};
    EXPECT_THAT(
        f.run("local i = Power:GetInfo() print(i.State, i.Percent, i.SecondsLeft, i.OnBattery)"),
        testing::HasSubstr("NoBattery\tnil\tnil\tfalse")
    );

    f.fake.now = PowerInfo{PowerState::OnBattery, 50, 120};
    EXPECT_THAT(
        f.run("local i = Power:GetInfo() print(i.State, i.Percent, i.SecondsLeft, i.OnBattery)"),
        testing::HasSubstr("OnBattery\t50\t120\ttrue")
    );
}

TEST(Power, StateIsAnEnumItem) {
    Fixture f;
    EXPECT_THAT(
        f.run(
            "print(Power.State == Enum.PowerState.OnBattery, "
            "Power:GetInfo().State == Enum.PowerState.OnBattery, "
            "typeof(Power.State))"
        ),
        testing::HasSubstr("true\ttrue\tEnumItem")
    );
}

TEST(Power, PropertiesAreReadOnly) {
    Fixture f;
    for (const char* name : {"State", "Percent", "SecondsLeft", "OnBattery"})
        EXPECT_THAT(
            f.error(std::string("Power.") + name + " = 1"),
            testing::HasSubstr("read-only")
        ) << name;
}

TEST(Power, ReadableWithoutPermissions) {
    Fixture low(luau::Capability::eNone);
    EXPECT_THAT(
        low.run(
            "print(Power.State, Power:GetInfo().Percent) "
            "Power.Changed:Connect(function() end) "
            "Power.Suspend:Connect(function() end) "
            "Power.Resume:Connect(function() end) print('ok')"
        ),
        testing::AllOf(testing::HasSubstr("OnBattery\t80"), testing::HasSubstr(": ok"))
    );
}

TEST(Power, PollFiresOnlyWhenStateOrPercentChanges) {
    Fixture f;
    f.run(
        "Power.Changed:Connect(function(...) "
        "print('changed#' .. select('#', ...), ...) end)"
    );

    f.power.poll();
    f.fake.now.secondsLeft = 3000;
    f.power.poll();
    EXPECT_THAT(Fixture::pump(), testing::Not(testing::HasSubstr("changed")));

    f.fake.now.percent = 79;
    f.power.poll();
    f.power.poll();
    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("changed#2\tEnum.PowerState.OnBattery\t79"));
    EXPECT_EQ(out.find("changed", out.find("changed") + 1), std::string::npos);

    f.fake.now = PowerInfo{PowerState::Charging, -1, -1};
    f.power.poll();
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("changed#2\tEnum.PowerState.Charging\t-1"));
}

TEST(Power, SuspendAndResumeEvents) {
    Fixture f;
    f.run(
        "Power.Suspend:Connect(function(...) print('suspend#' .. select('#', ...)) end) "
        "Power.Resume:Connect(function(...) print('resume#' .. select('#', ...)) end)"
    );
    f.power.notifySuspend();
    f.power.notifyResume();

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("suspend#0"));
    EXPECT_THAT(out, testing::HasSubstr("resume#0"));
    EXPECT_LT(out.find("suspend"), out.find("resume"));
}
