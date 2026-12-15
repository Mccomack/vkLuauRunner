#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import input;

using namespace std::chrono_literals;
using luau::object::GamepadInfo;
using luau::object::GamepadObject;
using luau::object::GamepadBackend;
using input::gamepadAxis;
using input::gamepadButton;
using input::gamepadType;

namespace {
    struct FakeGamepad : GamepadBackend {
        std::vector<GamepadInfo> pads;
        std::set<std::pair<int, gamepadButton>> down;
        std::map<std::pair<int, gamepadAxis>, float> axes;
        std::vector<std::string> rumbles;
        bool rumbleResult = true;

        std::vector<GamepadInfo> connected() const override { return pads; }
        bool buttonDown(int id, gamepadButton b) const override {
            return down.contains({id, b});
        }
        float axis(int id, gamepadAxis a) const override {
            auto it = axes.find({id, a});
            return it == axes.end() ? 0.0f : it->second;
        }
        bool rumble(int id, float low, float high, int ms) override {
            rumbles.push_back(std::format("{}:{}:{}:{}", id, low, high, ms));
            return rumbleResult;
        }
    };

    struct Fixture {
        FakeGamepad fake;
        GamepadObject pad{fake};
        std::unique_ptr<luau::State> main;

        explicit Fixture(luau::Capability caps = luau::kDefaultCapabilities)
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::registerEnum(**main);
            luau::object::addService(**main, pad.info());
            luau::sandbox(*main);
        }

        std::string run(const std::string& src) {
            luau::Environment env(*main);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(
                    *env, "local Gamepad = engine:GetService('Gamepad') " + src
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

TEST(Gamepad, GetConnectedBuildsTables) {
    Fixture f;
    EXPECT_THAT(f.run("print('n=' .. #Gamepad:GetConnected())"), testing::HasSubstr("n=0"));

    f.fake.pads = {
        {3, "Xbox Controller", gamepadType::XboxOne}, {8, "DualSense", gamepadType::PS5}
    };
    EXPECT_THAT(
        f.run(R"(
            local list = Gamepad:GetConnected()
            print(#list, list[1].Id, list[1].Name, list[1].Type, list[2].Id,
                list[2].Type == Enum.GamepadType.PS5)
        )"),
        testing::HasSubstr("2\t3\tXbox Controller\tEnum.GamepadType.XboxOne\t8\ttrue")
    );
}

TEST(Gamepad, IsButtonDownReadsBackend) {
    Fixture f;
    f.fake.down = {{3, gamepadButton::South}};
    EXPECT_THAT(
        f.run(
            "local B = Enum.GamepadButton "
            "print(Gamepad:IsButtonDown(3, B.South), Gamepad:IsButtonDown(3, B.East), "
            "Gamepad:IsButtonDown(4, B.South))"
        ),
        testing::HasSubstr("true\tfalse\tfalse")
    );
}

TEST(Gamepad, WrongArgumentsAreScriptErrors) {
    Fixture f;
    EXPECT_THAT(
        f.error("Gamepad:IsButtonDown(1, 'South')"),
        testing::HasSubstr("Enum.GamepadButton expected, got string")
    );
    EXPECT_THAT(
        f.error("Gamepad:GetAxis(1, Enum.GamepadButton.South)"),
        testing::HasSubstr("Enum.GamepadAxis expected, got Enum.GamepadButton.South")
    );
    EXPECT_THAT(
        f.error("Gamepad:GetRawAxis(1, 'RightX')"),
        testing::HasSubstr("Enum.GamepadAxis expected, got string")
    );
    EXPECT_THAT(
        f.error("Gamepad:GetAxis(1, Enum.GamepadAxis.Z)"),
        testing::HasSubstr("not a valid member of Enum.GamepadAxis")
    );
    EXPECT_THAT(
        f.run("print(pcall(function() return Gamepad:IsButtonDown(1, 'A') end))"),
        testing::HasSubstr("false")
    );
    EXPECT_NE(f.error("Gamepad:IsButtonDown('x', Enum.GamepadButton.South)"), "");
    EXPECT_NE(f.error("Gamepad:GetAxis(1)"), "");
    EXPECT_NE(f.error("Gamepad:Rumble(1, 0.5)"), "");
}

TEST(Gamepad, GetAxisAppliesDeadzoneAndRawDoesNot) {
    Fixture f;
    f.fake.axes[{1, gamepadAxis::LeftX}] = 0.05f;
    f.fake.axes[{1, gamepadAxis::RightTrigger}] = 0.55f;
    EXPECT_THAT(
        f.run("print(Gamepad:GetAxis(1, Enum.GamepadAxis.LeftX), Gamepad:GetRawAxis(1, Enum.GamepadAxis.LeftX))"),
        testing::HasSubstr("0\t0.05")
    );
    EXPECT_THAT(
        f.run("print(string.format('%.3f', Gamepad:GetAxis(1, Enum.GamepadAxis.RightTrigger)))"),
        testing::HasSubstr("0.500")
    );
}

TEST(Gamepad, DeadzoneDefaultsAndCanBeChanged) {
    Fixture f;
    f.fake.axes[{1, gamepadAxis::LeftX}] = -0.15f;
    EXPECT_THAT(f.run("print(string.format('%.2f', Gamepad.Deadzone))"), testing::HasSubstr("0.10"));
    EXPECT_THAT(f.run("Gamepad.Deadzone = 0.2 print(Gamepad:GetAxis(1, Enum.GamepadAxis.LeftX))"), testing::HasSubstr("0"));
    EXPECT_THAT(
        f.run("Gamepad.Deadzone = 0 print(string.format('%.2f', Gamepad:GetAxis(1, Enum.GamepadAxis.LeftX)))"),
        testing::HasSubstr("-0.15")
    );
}

TEST(Gamepad, DeadzoneRejectsOutOfRange) {
    Fixture f;
    EXPECT_THAT(f.error("Gamepad.Deadzone = 1"), testing::HasSubstr("Deadzone"));
    EXPECT_THAT(f.error("Gamepad.Deadzone = -0.1"), testing::HasSubstr("Deadzone"));
    EXPECT_THAT(f.error("Gamepad.Deadzone = 0/0"), testing::HasSubstr("Deadzone"));
    EXPECT_THAT(f.run("print(string.format('%.2f', Gamepad.Deadzone))"), testing::HasSubstr("0.10"));
}

TEST(Gamepad, ApplyDeadzoneRescalesTheRemainingRange) {
    EXPECT_FLOAT_EQ(GamepadObject::applyDeadzone(0.09f, 0.1f), 0.0f);
    EXPECT_FLOAT_EQ(GamepadObject::applyDeadzone(-0.09f, 0.1f), 0.0f);
    EXPECT_FLOAT_EQ(GamepadObject::applyDeadzone(1.0f, 0.1f), 1.0f);
    EXPECT_FLOAT_EQ(GamepadObject::applyDeadzone(-1.0f, 0.1f), -1.0f);
    EXPECT_NEAR(GamepadObject::applyDeadzone(0.55f, 0.1f), 0.5f, 1e-6f);
    EXPECT_FLOAT_EQ(GamepadObject::applyDeadzone(0.3f, 0.0f), 0.3f);
    EXPECT_FALSE(std::signbit(GamepadObject::applyDeadzone(-0.05f, 0.1f)));
}

TEST(Gamepad, RumblePassesValidatedValues) {
    Fixture f;
    EXPECT_THAT(f.run("print(Gamepad:Rumble(3, 0.25, 1, 500))"), testing::HasSubstr("true"));
    ASSERT_EQ(f.fake.rumbles.size(), 1u);
    EXPECT_EQ(f.fake.rumbles[0], "3:0.25:1:500");

    f.fake.rumbleResult = false;
    EXPECT_THAT(f.run("print(Gamepad:Rumble(9, 0, 0, 0))"), testing::HasSubstr("false"));
}

TEST(Gamepad, RumbleRejectsOutOfRangeWithoutCallingBackend) {
    Fixture f;
    EXPECT_THAT(f.error("Gamepad:Rumble(1, 1.5, 0, 100)"), testing::HasSubstr("strength"));
    EXPECT_THAT(f.error("Gamepad:Rumble(1, 0, -0.1, 100)"), testing::HasSubstr("strength"));
    EXPECT_THAT(f.error("Gamepad:Rumble(1, 0/0, 0, 100)"), testing::HasSubstr("strength"));
    EXPECT_THAT(f.error("Gamepad:Rumble(1, 0, 0, 5001)"), testing::HasSubstr("duration"));
    EXPECT_THAT(f.error("Gamepad:Rumble(1, 0, 0, -1)"), testing::HasSubstr("duration"));
    EXPECT_TRUE(f.fake.rumbles.empty());

    f.run("Gamepad:Rumble(1, 0, 0, 5000)");
    EXPECT_EQ(f.fake.rumbles.size(), 1u);
}

TEST(Gamepad, EverythingNeedsInput) {
    Fixture low(luau::Capability::eNone);
    low.fake.pads = {{1, "Pad", gamepadType::Standard}};
    for (const char* script : {
             "Gamepad:Rumble(1, 1, 1, 100)",
             "Gamepad:GetConnected()",
             "Gamepad:IsButtonDown(1, Enum.GamepadButton.South)",
             "print(Gamepad.Deadzone)",
             "Gamepad.Deadzone = 0.3",
         })
        EXPECT_THAT(
            low.error(script),
            testing::HasSubstr("Cannot get service 'Gamepad'. permission: \"input\"")
        ) << script;
    EXPECT_TRUE(low.fake.rumbles.empty());

    Fixture input(luau::Capability::eInput);
    input.fake.pads = {{1, "Pad", gamepadType::Standard}};
    EXPECT_THAT(
        input.run(
            "print(#Gamepad:GetConnected(), Gamepad:IsButtonDown(1, Enum.GamepadButton.South), "
            "Gamepad:GetAxis(1, Enum.GamepadAxis.LeftX), Gamepad:GetRawAxis(1, Enum.GamepadAxis.LeftX), "
            "string.format('%.1f', Gamepad.Deadzone))"
        ),
        testing::HasSubstr("1\tfalse\t0\t0\t0.1")
    );
}

TEST(Gamepad, MethodsAndEventsCannotBeReplaced) {
    Fixture f;
    EXPECT_THAT(f.error("Gamepad.Rumble = nil"), testing::HasSubstr("cannot assign"));
    EXPECT_THAT(f.error("Gamepad.ButtonDown = nil"), testing::HasSubstr("cannot assign"));
}

TEST(GamepadEvents, CarryIdsNamesAndValues) {
    Fixture f;
    f.run(R"(
        Gamepad.Connected:Connect(function(...) print('con', select('#', ...), ...) end)
        Gamepad.Disconnected:Connect(function(...) print('dis', select('#', ...), ...) end)
        Gamepad.ButtonDown:Connect(function(...) print('bd', select('#', ...), ...) end)
        Gamepad.ButtonUp:Connect(function(...) print('bu', select('#', ...), ...) end)
        Gamepad.AxisMoved:Connect(function(...) print('ax', select('#', ...), ...) end)
    )");

    f.pad.notifyConnected(3, "DualSense");
    f.pad.notifyButton(3, gamepadButton::South, true);
    f.pad.notifyButton(3, gamepadButton::South, false);
    f.pad.notifyAxisMoved(3, gamepadAxis::LeftY, -0.5f);
    f.pad.notifyDisconnected(3);

    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("con\t2\t3\tDualSense"));
    EXPECT_THAT(out, testing::HasSubstr("bd\t2\t3\tEnum.GamepadButton.South"));
    EXPECT_THAT(out, testing::HasSubstr("bu\t2\t3\tEnum.GamepadButton.South"));
    EXPECT_THAT(out, testing::HasSubstr("ax\t3\t3\tEnum.GamepadAxis.LeftY\t-0.5"));
    EXPECT_THAT(out, testing::HasSubstr("dis\t1\t3"));
}

TEST(GamepadEvents, ListeningNeedsInput) {
    Fixture none(luau::Capability::eNone);
    EXPECT_THAT(
        none.error("Gamepad.ButtonDown:Connect(function() end)"),
        testing::HasSubstr("permission: \"input\"")
    );

    Fixture input(luau::Capability::eInput);
    input.run("Gamepad.ButtonDown:Connect(function(id, b) print('got', id, b) end)");
    input.pad.notifyButton(2, gamepadButton::North, true);
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("got\t2\tEnum.GamepadButton.North"));
}
