export module luau:service.gamepad;
import input;
import signal_safe;

import std;

export namespace luau::object {
    struct GamepadInfo {
        int id = 0;
        std::string name;
        input::gamepadType type = input::gamepadType::Unknown;
    };

    class GamepadBackend {
       public:
        virtual ~GamepadBackend() = default;

        virtual std::vector<GamepadInfo> connected() const = 0;

        // 없는 기기는 false, 0
        virtual bool buttonDown(int id, input::gamepadButton button) const = 0;
        // 데드존 전 값. 스틱 -1..1, 트리거 0..1
        virtual float axis(int id, input::gamepadAxis axis) const = 0;

        // 인자는 검증된 값. 기기가 없거나 진동 미지원이면 false
        virtual bool rumble(int id, float low, float high, int ms) = 0;
    };

    class Gamepad {
       public:
        static constexpr int kMaxRumbleMs = 5000;
        static constexpr float kDefaultDeadzone = 0.1f;

        // |v| < dz는 0, 나머지는 dz..1을 0..1로 다시 늘림
        static float applyDeadzone(float v, float dz) {
            float mag = std::abs(v);
            if (mag < dz || dz >= 1.0f)
                return 0.0f;
            return std::copysign((mag - dz) / (1.0f - dz), v) + 0.0f;
        }

       protected:
        GamepadBackend& pads;

       private:
        float deadzoneValue = kDefaultDeadzone;

       public:
        SafeSignal<int, std::string_view> connected;
        SafeSignal<int> disconnected;
        SafeSignal<int, input::gamepadButton> buttonDown;
        SafeSignal<int, input::gamepadButton> buttonUp;
        // 데드존 전 값
        SafeSignal<int, input::gamepadAxis, float> axisMoved;

        explicit Gamepad(GamepadBackend& backend)
            : pads(backend) {}

        Gamepad(const Gamepad&) = delete;
        Gamepad& operator=(const Gamepad&) = delete;

        float deadzone() const { return deadzoneValue; }
        // 0 이상 1 미만이 아니면 std::invalid_argument
        void setDeadzone(float dz) {
            if (!(dz >= 0.0f && dz < 1.0f))
                throw std::invalid_argument(
                    "Deadzone must be at least 0 and below 1"
                );
            deadzoneValue = dz;
        }

        float axis(int id, input::gamepadAxis a) const {
            return applyDeadzone(pads.axis(id, a), deadzoneValue);
        }

        void notifyConnected(int id, std::string_view name) {
            connected.fire(id, name);
        }
        void notifyDisconnected(int id) { disconnected.fire(id); }
        void notifyButton(int id, input::gamepadButton button, bool down) {
            if (down)
                buttonDown.fire(id, button);
            else
                buttonUp.fire(id, button);
        }
        // 데드존 전 값
        void notifyAxisMoved(int id, input::gamepadAxis axis, float value) {
            axisMoved.fire(id, axis, value + 0.0f);
        }
    };
}
