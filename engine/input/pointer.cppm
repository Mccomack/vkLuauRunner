module;
#include <SDL3/SDL.h>

export module input:pointer;

import std;

export namespace input {
    // 좌표와 압력은 SDL 정규화 값(0..1)
    struct touchPoint {
        SDL_TouchID device = 0;
        SDL_FingerID finger = 0;
        float x = 0;
        float y = 0;
        float pressure = 0;
    };

    // 기울기는 도(-90..90)
    struct penState {
        SDL_WindowID window = 0;
        float x = 0;
        float y = 0;
        float pressure = 0;
        float tiltX = 0;
        float tiltY = 0;
        bool down = false;
    };

    // 창 없는 터치(macOS 트랙패드), 펜과 마우스가 합성한 터치는 제외
    constexpr bool isWindowTouch(const SDL_TouchFingerEvent& e) {
        return e.windowID != 0 && e.touchID != SDL_PEN_TOUCHID &&
               e.touchID != SDL_MOUSE_TOUCHID;
    }
}
