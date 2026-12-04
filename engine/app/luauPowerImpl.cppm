module;
#include <SDL3/SDL.h>

export module luauPowerImpl;
import luau;

import std;

export namespace power {
    enum Signal : Sint32 { kSuspend = 1, kResume = 2 };

    // 절전과 복귀를 SDL 이벤트 루프로 보내는 사용자 이벤트. user.code는 Signal
    Uint32 eventType() {
        static const Uint32 type = SDL_RegisterEvents(1);
        return type;
    }

    // 어느 스레드에서든 호출 가능
    void post(Signal signal) {
        SDL_Event e{};
        e.type = eventType();
        e.user.code = signal;
        SDL_PushEvent(&e);
    }

    luau::object::PowerState stateOf(SDL_PowerState state) {
        using luau::object::PowerState;
        switch (state) {
            case SDL_POWERSTATE_ON_BATTERY:
                return PowerState::OnBattery;
            case SDL_POWERSTATE_NO_BATTERY:
                return PowerState::NoBattery;
            case SDL_POWERSTATE_CHARGING:
                return PowerState::Charging;
            case SDL_POWERSTATE_CHARGED:
                return PowerState::Charged;
            default:
                return PowerState::Unknown;
        }
    }

    // SDL은 모르는 값을 -1로 줌
    luau::object::PowerInfo makeInfo(SDL_PowerState state, int seconds, int percent) {
        luau::object::PowerInfo info;
        info.state = stateOf(state);
        info.percent = percent >= 0 ? std::min(percent, 100) : -1;
        info.secondsLeft = seconds >= 0 ? seconds : -1;
        return info;
    }
}

export class LuauPowerImpl : public luau::object::PowerBackend {
   public:
    luau::object::PowerInfo info() const override {
        int seconds = -1;
        int percent = -1;
        SDL_PowerState state = SDL_GetPowerInfo(&seconds, &percent);
        return power::makeInfo(state, seconds, percent);
    }
};
