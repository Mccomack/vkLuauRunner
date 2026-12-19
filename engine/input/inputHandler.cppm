module;
#include <SDL3/SDL.h>

export module input;
export import :common;
export import :keyboard;
export import :mouse;
export import :gamepad;
export import :pointer;

import std;

export namespace input {
    class handler;

    bool isContinuousInput(const SDL_Event& e) {
        switch (e.type) {
            case SDL_EVENT_MOUSE_MOTION:
            case SDL_EVENT_MOUSE_WHEEL:
            case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_PEN_MOTION:
                return true;
            default:
                return false;
        }
    }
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
    // 누른 순서 유지
    std::unordered_map<SDL_WindowID, std::vector<touchPoint>> fingers;
    std::unordered_map<SDL_PenID, penState> pens;

    void onKey(const SDL_KeyboardEvent& e);
    void onMouseButton(const SDL_MouseButtonEvent& e);
    void onFinger(const SDL_Event& e);
    void onPen(const SDL_Event& e);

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
    // 같은 프레임에 눌렀다 떼면 둘 다 true
    bool wasPressed(keyboard key) const;
    bool wasReleased(keyboard key) const;

    // 포커스 창이 없으면 0
    SDL_WindowID focusedWindow() const { return keyboardFocus; }

    bool isMouseDown(SDL_WindowID window, mouseButton button) const;
    std::pair<float, float> mousePosition(SDL_WindowID window) const;
    bool isMouseInside(SDL_WindowID window) const;

    // 창에 닿아 있는 손가락. isWindowTouch를 통과한 이벤트만 추적
    std::vector<touchPoint> touches(SDL_WindowID window) const;
    // 모르는 펜은 기본값
    penState pen(SDL_PenID pen) const;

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

void handler::onFinger(const SDL_Event& e) {
    const SDL_TouchFingerEvent& f = e.tfinger;
    if (!isWindowTouch(f))
        return;

    auto same = [&](const touchPoint& t) {
        return t.device == f.touchID && t.finger == f.fingerID;
    };

    // 터치 중 포커스가 바뀌면 같은 손가락이 다른 창 id로 옴
    for (auto w = fingers.begin(); w != fingers.end();) {
        if (w->first != f.windowID && std::erase_if(w->second, same) &&
            w->second.empty())
            w = fingers.erase(w);
        else
            ++w;
    }

    std::vector<touchPoint>& list = fingers[f.windowID];
    auto it = std::ranges::find_if(list, same);

    if (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
        if (it != list.end())
            list.erase(it);
        if (list.empty())
            fingers.erase(f.windowID);
        return;
    }

    // 놓친 DOWN 뒤의 MOTION도 새 손가락으로 받음
    if (it == list.end())
        it = list.insert(list.end(), touchPoint{f.touchID, f.fingerID});
    it->x = f.x;
    it->y = f.y;
    it->pressure = f.pressure;
}

void handler::onPen(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_PEN_PROXIMITY_OUT:
            pens.erase(e.pproximity.which);
            break;
        case SDL_EVENT_PEN_DOWN:
        case SDL_EVENT_PEN_UP: {
            penState& p = pens[e.ptouch.which];
            p.window = e.ptouch.windowID;
            p.x = e.ptouch.x;
            p.y = e.ptouch.y;
            p.down = e.ptouch.down;
            break;
        }
        case SDL_EVENT_PEN_MOTION: {
            penState& p = pens[e.pmotion.which];
            p.window = e.pmotion.windowID;
            p.x = e.pmotion.x;
            p.y = e.pmotion.y;
            break;
        }
        case SDL_EVENT_PEN_AXIS: {
            penState& p = pens[e.paxis.which];
            p.window = e.paxis.windowID;
            p.x = e.paxis.x;
            p.y = e.paxis.y;
            if (e.paxis.axis == SDL_PEN_AXIS_PRESSURE)
                p.pressure = e.paxis.value;
            else if (e.paxis.axis == SDL_PEN_AXIS_XTILT)
                p.tiltX = e.paxis.value;
            else if (e.paxis.axis == SDL_PEN_AXIS_YTILT)
                p.tiltY = e.paxis.value;
            break;
        }
        default:
            break;
    }
}

void handler::process(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            onFinger(e);
            break;
        case SDL_EVENT_PEN_PROXIMITY_OUT:
        case SDL_EVENT_PEN_DOWN:
        case SDL_EVENT_PEN_UP:
        case SDL_EVENT_PEN_MOTION:
        case SDL_EVENT_PEN_AXIS:
            onPen(e);
            break;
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

bool handler::wasPressed(keyboard key) const {
    return pressedNow[static_cast<size_t>(key)];
}

bool handler::wasReleased(keyboard key) const {
    return releasedNow[static_cast<size_t>(key)];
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

std::vector<input::touchPoint> handler::touches(SDL_WindowID window) const {
    auto it = fingers.find(window);
    return it == fingers.end() ? std::vector<touchPoint>{} : it->second;
}

input::penState handler::pen(SDL_PenID id) const {
    auto it = pens.find(id);
    return it == pens.end() ? penState{} : it->second;
}

void handler::forgetWindow(SDL_WindowID window) {
    mice.erase(window);
    fingers.erase(window);
    std::erase_if(pens, [&](const auto& kv) { return kv.second.window == window; });
}
