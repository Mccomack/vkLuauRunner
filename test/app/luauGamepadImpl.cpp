#include <SDL3/SDL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;
import luauGamepadImpl;
import input;

using namespace std::chrono_literals;
using input::gamepadAxis;
using input::gamepadButton;

namespace {
    struct RumbleLog {
        std::vector<std::pair<Uint16, Uint16>> calls;
    };

    bool SDLCALL recordRumble(void* userdata, Uint16 low, Uint16 high) {
        static_cast<RumbleLog*>(userdata)->calls.emplace_back(low, high);
        return true;
    }

    // SDL 가상 조이스틱으로 실제 SDL 게임패드 경로를 시험. 실제 기기는 끔
    class LuauGamepadImplTest : public ::testing::Test {
       protected:
        RumbleLog rumbleLog;
        std::unique_ptr<LuauGamepadImpl> impl;
        std::unique_ptr<luau::State> state;
        std::unique_ptr<luau::object::GamepadObject> object;
        SDL_JoystickID virtualId = 0;

        void SetUp() override {
            SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
            SDL_SetHint(SDL_HINT_JOYSTICK_IOKIT, "0");
            SDL_SetHint(SDL_HINT_JOYSTICK_MFI, "0");
            ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_GAMEPAD)) << SDL_GetError();

            impl = std::make_unique<LuauGamepadImpl>();
            object = std::make_unique<luau::object::GamepadObject>(*impl);
            state = std::make_unique<luau::State>(luau::SecurityType::eDefault);
            luau::global::registerDefaultFunctions(**state);
            luau::registerEnum(**state);
            luau::object::addService(**state, object->info());
            luau::sandbox(*state);
        }

        void TearDown() override {
            state.reset();
            object.reset();
            impl.reset();
            if (virtualId)
                SDL_DetachVirtualJoystick(virtualId);
            SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        }

        void attach() { attach(object.get()); }
        void attach(luau::object::Gamepad* sink) {
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            desc.name = "Virtual Pad";
            desc.userdata = &rumbleLog;
            desc.Rumble = recordRumble;
            virtualId = SDL_AttachVirtualJoystick(&desc);
            ASSERT_NE(virtualId, 0u) << SDL_GetError();
            pumpSDL(sink);
        }

        void pumpSDL() { pumpSDL(object.get()); }
        void pumpSDL(luau::object::Gamepad* sink) {
            SDL_UpdateJoysticks();
            SDL_Event e;
            while (SDL_PollEvent(&e))
                impl->process(e, sink);
        }

        SDL_Joystick* joystick() { return SDL_GetJoystickFromID(virtualId); }

        std::string run(const std::string& src) {
            luau::Environment env(*state);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            luau::run::runLuau(
                *env, "local Gamepad = engine:GetService('Gamepad') " + src
            );
            return testing::internal::GetCapturedStdout();
        }

        static std::string pumpLuau() {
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

TEST_F(LuauGamepadImplTest, NoPadsMeansEmptyListFalseAndZero) {
    EXPECT_TRUE(impl->connected().empty());
    EXPECT_FALSE(impl->buttonDown(1, gamepadButton::South));
    EXPECT_FLOAT_EQ(impl->axis(1, gamepadAxis::LeftX), 0.0f);
    EXPECT_FALSE(impl->rumble(1, 1, 1, 100));
    EXPECT_FALSE(impl->buttonDown(-1, gamepadButton::South));
    EXPECT_FALSE(impl->rumble(0, 1, 1, 100));
}

TEST_F(LuauGamepadImplTest, VirtualPadConnectsAndIsListed) {
    run("Gamepad.Connected:Connect(function(id, name) print('con', id, name) end)");
    attach();

    auto list = impl->connected();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].id, static_cast<int>(virtualId));
    EXPECT_EQ(list[0].name, "Virtual Pad");
    EXPECT_EQ(
        list[0].type, input::gamepadTypeFromSDL(SDL_GetGamepadTypeForID(virtualId))
    );

    EXPECT_THAT(pumpLuau(), testing::HasSubstr(std::format("con\t{}\tVirtual Pad", virtualId)));
}

TEST_F(LuauGamepadImplTest, ButtonsAndAxesFlowFromSDL) {
    attach();
    run(
        "Gamepad.ButtonDown:Connect(function(id, b) print('bd', b) end) "
        "Gamepad.AxisMoved:Connect(function(id, a, v) print('ax', a, v) end)"
    );

    int id = static_cast<int>(virtualId);
    ASSERT_TRUE(SDL_SetJoystickVirtualButton(joystick(), SDL_GAMEPAD_BUTTON_EAST, true));
    ASSERT_TRUE(SDL_SetJoystickVirtualAxis(joystick(), SDL_GAMEPAD_AXIS_LEFTX, 32767));
    pumpSDL();

    EXPECT_TRUE(impl->buttonDown(id, gamepadButton::East));
    EXPECT_FALSE(impl->buttonDown(id, gamepadButton::South));
    EXPECT_FLOAT_EQ(impl->axis(id, gamepadAxis::LeftX), 1.0f);

    std::string out = pumpLuau();
    EXPECT_THAT(out, testing::HasSubstr("bd\tEnum.GamepadButton.East"));
    EXPECT_THAT(out, testing::HasSubstr("ax\tEnum.GamepadAxis.LeftX\t1"));

    ASSERT_TRUE(SDL_SetJoystickVirtualButton(joystick(), SDL_GAMEPAD_BUTTON_EAST, false));
    pumpSDL();
    EXPECT_FALSE(impl->buttonDown(id, gamepadButton::East));
}

TEST_F(LuauGamepadImplTest, RumbleReachesTheDevice) {
    attach();
    EXPECT_TRUE(impl->rumble(static_cast<int>(virtualId), 1.0f, 0.5f, 200));
    ASSERT_FALSE(rumbleLog.calls.empty());
    EXPECT_EQ(rumbleLog.calls.front().first, 0xFFFF);
    EXPECT_EQ(rumbleLog.calls.front().second, 0x8000);
}

TEST_F(LuauGamepadImplTest, DetachDisconnectsAndClearsState) {
    attach();
    int id = static_cast<int>(virtualId);
    ASSERT_TRUE(SDL_SetJoystickVirtualButton(joystick(), SDL_GAMEPAD_BUTTON_SOUTH, true));
    pumpSDL();
    ASSERT_TRUE(impl->buttonDown(id, gamepadButton::South));

    run("Gamepad.Disconnected:Connect(function(id) print('dis', id) end)");
    ASSERT_TRUE(SDL_DetachVirtualJoystick(virtualId));
    virtualId = 0;
    pumpSDL();

    EXPECT_TRUE(impl->connected().empty());
    EXPECT_FALSE(impl->buttonDown(id, gamepadButton::South));
    EXPECT_FALSE(impl->rumble(id, 1, 1, 100));
    EXPECT_THAT(pumpLuau(), testing::HasSubstr(std::format("dis\t{}", id)));
}

// 앱은 Gamepad 서비스를 처음 GetService할 때 만듦: 그 전 이벤트도 추적해야 함
TEST_F(LuauGamepadImplTest, PadsAreTrackedBeforeTheServiceExists) {
    attach(nullptr);
    int id = static_cast<int>(virtualId);
    ASSERT_TRUE(SDL_SetJoystickVirtualButton(joystick(), SDL_GAMEPAD_BUTTON_SOUTH, true));
    pumpSDL(nullptr);

    std::string out = run(std::format(
        "print(#Gamepad:GetConnected(), "
        "Gamepad:IsButtonDown({}, Enum.GamepadButton.South))",
        id
    ));
    EXPECT_THAT(out, testing::HasSubstr("1\ttrue"));
}
