module;
#include <SDL3/SDL.h>

export module input;
export import :common;
export import :keyboard;
export import :mouse;

import std;

export namespace input {
    class handler;
}

// 메인 스레드 전용. SDL 이벤트를 받아 키와 마우스 상태를 추적
class input::handler {
   private:
    handler(const handler&) = delete;
    handler& operator=(const handler&) = delete;

    handler(handler&&) = delete;
    handler& operator=(handler&&) = delete;

    struct Mouse {
        float x = 0;
        float y = 0;
        bool inside = false;
        std::bitset<static_cast<size_t>(mouseButton::Count)> buttons;
    };

    static constexpr size_t kKeys = static_cast<size_t>(keyboard::Count);

    std::bitset<kKeys> down;
    std::bitset<kKeys> pressedNow;
    std::bitset<kKeys> releasedNow;
    SDL_WindowID keyboardFocus = 0;

    std::unordered_map<SDL_WindowID, Mouse> mice;

    void onKey(const SDL_KeyboardEvent& e);
    void onMouseButton(const SDL_MouseButtonEvent& e);

   public:
    handler() = default;
    ~handler() = default;

    // 한 프레임의 첫 처리 전에 호출: 이번 프레임에만 true인 상태를 지움
    void beginFrame();

    // 관련 없는 이벤트는 무시
    void process(const SDL_Event& e);

    // ePress: 이번 프레임에 눌림, eRepeat: 눌린 채 유지, eRelease: 이번
    // 프레임에 뗌, eNone: 떼어 있음
    Status getKeyStatus(keyboard key) const;
    bool isKeyDown(keyboard key) const;

    // 포커스 창이 없으면 0
    SDL_WindowID focusedWindow() const { return keyboardFocus; }

    bool isMouseDown(SDL_WindowID window, mouseButton button) const;
    std::pair<float, float> mousePosition(SDL_WindowID window) const;
    bool isMouseInside(SDL_WindowID window) const;

    // 닫힌 창의 상태를 버림
    void forgetWindow(SDL_WindowID window);
};

using handler = input::handler;

void handler::beginFrame() {
    pressedNow.reset();
    releasedNow.reset();
}

void handler::onKey(const SDL_KeyboardEvent& e) {
    size_t key = static_cast<size_t>(fromScancode(e.scancode));
    if (key == static_cast<size_t>(keyboard::Unknown))
        return;

    if (e.down) {
        if (!down[key])
            pressedNow[key] = true;
        down[key] = true;
    } else {
        if (down[key])
            releasedNow[key] = true;
        down[key] = false;
    }
}

void handler::onMouseButton(const SDL_MouseButtonEvent& e) {
    auto button = mouseButtonFromSDL(e.button);
    if (!button)
        return;

    Mouse& m = mice[e.windowID];
    m.x = e.x;
    m.y = e.y;
    m.buttons[static_cast<size_t>(*button)] = e.down;
}

void handler::process(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            onKey(e.key);
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            keyboardFocus = e.window.windowID;
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            if (keyboardFocus == e.window.windowID)
                keyboardFocus = 0;
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            Mouse& m = mice[e.motion.windowID];
            m.x = e.motion.x;
            m.y = e.motion.y;
            m.inside = true;
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            onMouseButton(e.button);
            break;
        case SDL_EVENT_WINDOW_MOUSE_ENTER:
            mice[e.window.windowID].inside = true;
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            mice[e.window.windowID].inside = false;
            break;
        default:
            break;
    }
}

input::Status handler::getKeyStatus(keyboard key) const {
    size_t i = static_cast<size_t>(key);
    if (down[i])
        return pressedNow[i] ? Status::ePress : Status::eRepeat;
    return releasedNow[i] ? Status::eRelease : Status::eNone;
}

bool handler::isKeyDown(keyboard key) const {
    return down[static_cast<size_t>(key)];
}

bool handler::isMouseDown(SDL_WindowID window, mouseButton button) const {
    auto it = mice.find(window);
    return it != mice.end() && it->second.buttons[static_cast<size_t>(button)];
}

std::pair<float, float> handler::mousePosition(SDL_WindowID window) const {
    auto it = mice.find(window);
    if (it == mice.end())
        return {0, 0};
    return {it->second.x, it->second.y};
}

bool handler::isMouseInside(SDL_WindowID window) const {
    auto it = mice.find(window);
    return it != mice.end() && it->second.inside;
}

void handler::forgetWindow(SDL_WindowID window) {
    mice.erase(window);
}
