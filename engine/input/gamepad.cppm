module;
#include <SDL3/SDL.h>

// SDL_GamepadButton 순서와 같아야 함
#define GAMEPAD_BUTTONS                                    \
    X(South, SDL_GAMEPAD_BUTTON_SOUTH)                     \
    X(East, SDL_GAMEPAD_BUTTON_EAST)                       \
    X(West, SDL_GAMEPAD_BUTTON_WEST)                       \
    X(North, SDL_GAMEPAD_BUTTON_NORTH)                     \
    X(Back, SDL_GAMEPAD_BUTTON_BACK)                       \
    X(Guide, SDL_GAMEPAD_BUTTON_GUIDE)                     \
    X(Start, SDL_GAMEPAD_BUTTON_START)                     \
    X(LeftStick, SDL_GAMEPAD_BUTTON_LEFT_STICK)            \
    X(RightStick, SDL_GAMEPAD_BUTTON_RIGHT_STICK)          \
    X(LeftShoulder, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)      \
    X(RightShoulder, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)    \
    X(DPadUp, SDL_GAMEPAD_BUTTON_DPAD_UP)                  \
    X(DPadDown, SDL_GAMEPAD_BUTTON_DPAD_DOWN)              \
    X(DPadLeft, SDL_GAMEPAD_BUTTON_DPAD_LEFT)              \
    X(DPadRight, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)            \
    X(Misc1, SDL_GAMEPAD_BUTTON_MISC1)                     \
    X(RightPaddle1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1)      \
    X(LeftPaddle1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1)        \
    X(RightPaddle2, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2)      \
    X(LeftPaddle2, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2)        \
    X(Touchpad, SDL_GAMEPAD_BUTTON_TOUCHPAD)               \
    X(Misc2, SDL_GAMEPAD_BUTTON_MISC2)                     \
    X(Misc3, SDL_GAMEPAD_BUTTON_MISC3)                     \
    X(Misc4, SDL_GAMEPAD_BUTTON_MISC4)                     \
    X(Misc5, SDL_GAMEPAD_BUTTON_MISC5)                     \
    X(Misc6, SDL_GAMEPAD_BUTTON_MISC6)

#define GAMEPAD_AXES                                   \
    X(LeftX, SDL_GAMEPAD_AXIS_LEFTX)                   \
    X(LeftY, SDL_GAMEPAD_AXIS_LEFTY)                   \
    X(RightX, SDL_GAMEPAD_AXIS_RIGHTX)                 \
    X(RightY, SDL_GAMEPAD_AXIS_RIGHTY)                 \
    X(LeftTrigger, SDL_GAMEPAD_AXIS_LEFT_TRIGGER)      \
    X(RightTrigger, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)

#define GAMEPAD_TYPES                                                  \
    X(Standard, SDL_GAMEPAD_TYPE_STANDARD)                             \
    X(Xbox360, SDL_GAMEPAD_TYPE_XBOX360)                               \
    X(XboxOne, SDL_GAMEPAD_TYPE_XBOXONE)                               \
    X(PS3, SDL_GAMEPAD_TYPE_PS3)                                       \
    X(PS4, SDL_GAMEPAD_TYPE_PS4)                                       \
    X(PS5, SDL_GAMEPAD_TYPE_PS5)                                       \
    X(SwitchPro, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO)                 \
    X(JoyConLeft, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT)        \
    X(JoyConRight, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT)      \
    X(JoyConPair, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR)        \
    X(GameCube, SDL_GAMEPAD_TYPE_GAMECUBE)                             \
    X(Steam, SDL_GAMEPAD_TYPE_STEAM)

export module input:gamepad;

import std;

export namespace input {
#define X(name, sdl) name,
    enum class gamepadButton { GAMEPAD_BUTTONS Count };
    enum class gamepadAxis { GAMEPAD_AXES Count };
    enum class gamepadType { GAMEPAD_TYPES Unknown };
#undef X

    inline constexpr size_t kGamepadButtons =
        static_cast<size_t>(gamepadButton::Count);
    inline constexpr size_t kGamepadAxes = static_cast<size_t>(gamepadAxis::Count);

#define X(name, sdl) static_assert(static_cast<int>(gamepadButton::name) == sdl);
    GAMEPAD_BUTTONS
#undef X
#define X(name, sdl) static_assert(static_cast<int>(gamepadAxis::name) == sdl);
    GAMEPAD_AXES
#undef X

    inline constexpr std::array<std::string_view, kGamepadButtons>
        gamepadButtonNames = {
#define X(name, sdl) #name,
            GAMEPAD_BUTTONS
#undef X
    };

    inline constexpr std::array<std::string_view, kGamepadAxes> gamepadAxisNames = {
#define X(name, sdl) #name,
        GAMEPAD_AXES
#undef X
    };

    inline constexpr std::array gamepadTypeNames = {
#define X(name, sdl) std::string_view(#name),
        GAMEPAD_TYPES
#undef X
        std::string_view("Unknown"),
    };

    constexpr std::string_view gamepadButtonName(gamepadButton b) {
        return gamepadButtonNames[static_cast<size_t>(b)];
    }

    constexpr std::optional<gamepadButton> gamepadButtonFromName(
        std::string_view name
    ) {
        for (size_t i = 0; i < gamepadButtonNames.size(); i++)
            if (gamepadButtonNames[i] == name)
                return static_cast<gamepadButton>(i);
        return std::nullopt;
    }

    constexpr std::string_view gamepadAxisName(gamepadAxis a) {
        return gamepadAxisNames[static_cast<size_t>(a)];
    }

    constexpr std::optional<gamepadAxis> gamepadAxisFromName(std::string_view name) {
        for (size_t i = 0; i < gamepadAxisNames.size(); i++)
            if (gamepadAxisNames[i] == name)
                return static_cast<gamepadAxis>(i);
        return std::nullopt;
    }

    // 이 SDL 버전보다 새로 생긴 버튼과 축은 nullopt
    constexpr std::optional<gamepadButton> gamepadButtonFromSDL(int b) {
        if (b < 0 || b >= static_cast<int>(kGamepadButtons))
            return std::nullopt;
        return static_cast<gamepadButton>(b);
    }

    constexpr std::optional<gamepadAxis> gamepadAxisFromSDL(int a) {
        if (a < 0 || a >= static_cast<int>(kGamepadAxes))
            return std::nullopt;
        return static_cast<gamepadAxis>(a);
    }

    // 스틱 -1..1, 트리거 0..1. -32768은 -1로 자름
    constexpr float normalizeAxis(Sint16 v) {
        return std::max(-1.0f, static_cast<float>(v) / 32767.0f);
    }

    constexpr std::string_view gamepadTypeName(gamepadType t) {
        return gamepadTypeNames[static_cast<size_t>(t)];
    }

    // 모르는 SDL 종류는 Unknown
    constexpr gamepadType gamepadTypeFromSDL(SDL_GamepadType t) {
        switch (t) {
#define X(name, sdl) \
    case sdl:        \
        return gamepadType::name;
            GAMEPAD_TYPES
#undef X
            default:
                return gamepadType::Unknown;
        }
    }

    class gamepads;
}

// 메인 스레드 전용. 기기 열기는 호출자 몫
class input::gamepads {
   public:
    struct Info {
        SDL_JoystickID id = 0;
        std::string name;
        gamepadType type = gamepadType::Unknown;
    };

    struct Change {
        enum class Kind { Removed, Button, Axis } kind;
        SDL_JoystickID id = 0;
        gamepadButton button = gamepadButton::South;
        bool down = false;
        gamepadAxis axis = gamepadAxis::LeftX;
        float value = 0;
    };

   private:
    struct Pad {
        Info info;
        std::bitset<kGamepadButtons> buttons;
        std::array<float, kGamepadAxes> axes{};
    };

    // id 순서가 연결 목록 순서
    std::map<SDL_JoystickID, Pad> pads;

   public:
    // 이미 있으면 정보만 바꾸고 상태는 유지
    void add(SDL_JoystickID id, std::string name, gamepadType type) {
        Pad& p = pads[id];
        p.info = Info{id, std::move(name), type};
    }

    bool remove(SDL_JoystickID id) { return pads.erase(id) > 0; }

    bool connected(SDL_JoystickID id) const { return pads.contains(id); }

    // 모르는 기기, 같은 값 반복, ADDED는 nullopt. ADDED는 add로
    std::optional<Change> process(const SDL_Event& e) {
        switch (e.type) {
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (!remove(e.gdevice.which))
                    return std::nullopt;
                return Change{.kind = Change::Kind::Removed, .id = e.gdevice.which};
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP: {
                auto it = pads.find(e.gbutton.which);
                auto b = gamepadButtonFromSDL(e.gbutton.button);
                if (it == pads.end() || !b)
                    return std::nullopt;
                size_t i = static_cast<size_t>(*b);
                if (it->second.buttons[i] == e.gbutton.down)
                    return std::nullopt;
                it->second.buttons[i] = e.gbutton.down;
                return Change{
                    .kind = Change::Kind::Button,
                    .id = e.gbutton.which,
                    .button = *b,
                    .down = e.gbutton.down,
                };
            }
            case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
                auto it = pads.find(e.gaxis.which);
                auto a = gamepadAxisFromSDL(e.gaxis.axis);
                if (it == pads.end() || !a)
                    return std::nullopt;
                float v = normalizeAxis(e.gaxis.value);
                float& slot = it->second.axes[static_cast<size_t>(*a)];
                if (slot == v)
                    return std::nullopt;
                slot = v;
                return Change{
                    .kind = Change::Kind::Axis,
                    .id = e.gaxis.which,
                    .axis = *a,
                    .value = v,
                };
            }
            default:
                return std::nullopt;
        }
    }

    bool isDown(SDL_JoystickID id, gamepadButton b) const {
        auto it = pads.find(id);
        return it != pads.end() && it->second.buttons[static_cast<size_t>(b)];
    }

    float axis(SDL_JoystickID id, gamepadAxis a) const {
        auto it = pads.find(id);
        return it == pads.end() ? 0.0f : it->second.axes[static_cast<size_t>(a)];
    }

    std::vector<Info> list() const {
        std::vector<Info> out;
        out.reserve(pads.size());
        for (const auto& [id, p] : pads)
            out.push_back(p.info);
        return out;
    }
};
