export module luau:service.power;
import :object._enum;
import signal_safe;

import std;

export namespace luau::object {
    struct PowerInfo {
        PowerState state = PowerState::Unknown;
        // 모르면 -1
        int percent = -1;
        int secondsLeft = -1;

        bool operator==(const PowerInfo&) const = default;
    };

    constexpr std::chrono::seconds kPowerPollInterval{5};

    // 남은 시간은 계속 변해서 비교하지 않음
    bool powerChanged(const PowerInfo& before, const PowerInfo& after) {
        return before.state != after.state || before.percent != after.percent;
    }

    class PowerBackend {
       public:
        virtual ~PowerBackend() = default;

        virtual PowerInfo info() const = 0;
    };

    class Power {
       protected:
        PowerBackend& power;

       private:
        PowerInfo last;

       public:
        SafeSignal<PowerState, int> changed;
        SafeSignal<> suspend;
        SafeSignal<> resume;

        explicit Power(PowerBackend& backend)
            : power(backend),
              last(backend.info()) {}

        Power(const Power&) = delete;
        Power& operator=(const Power&) = delete;

        PowerInfo info() const { return power.info(); }

        // 직전 확인 때와 상태나 잔량이 다르면 changed
        void poll() {
            PowerInfo now = power.info();
            bool fire = powerChanged(last, now);
            last = now;
            if (fire)
                changed.fire(now.state, now.percent);
        }
        void notifySuspend() { suspend.fire(); }
        void notifyResume() { resume.fire(); }
    };
}
