module;
#include <SDL3/SDL.h>

export module luauGamepadImpl;
import luau;
import input;
import logger;

import std;

// 메인 스레드 전용. SDL_INIT_GAMEPAD 뒤에 만들고 SDL_QuitSubSystem 전에 파괴
export class LuauGamepadImpl : public luau::object::LuauGamepad {
   private:
    input::gamepads state;
    std::map<SDL_JoystickID, SDL_Gamepad*> opened;

    static input::gamepadButton button(const std::string& name) {
        auto b = input::gamepadButtonFromName(name);
        if (!b)
            throw std::invalid_argument(
                std::format("unknown gamepad button '{}'", name)
            );
        return *b;
    }

    static input::gamepadAxis axisOf(const std::string& name) {
        auto a = input::gamepadAxisFromName(name);
        if (!a)
            throw std::invalid_argument(
                std::format("unknown gamepad axis '{}'", name)
            );
        return *a;
    }

    void close(SDL_JoystickID id) {
        auto it = opened.find(id);
        if (it == opened.end())
            return;
        SDL_CloseGamepad(it->second);
        opened.erase(it);
    }

   public:
    LuauGamepadImpl() = default;
    ~LuauGamepadImpl() {
        for (auto& [id, pad] : opened)
            SDL_CloseGamepad(pad);
    }

    LuauGamepadImpl(const LuauGamepadImpl&) = delete;
    LuauGamepadImpl& operator=(const LuauGamepadImpl&) = delete;

    // 열지 않은 기기는 SDL이 버튼, 축 이벤트를 보내지 않아서 ADDED에서 엶
    void process(const SDL_Event& e, luau::object::GamepadObject& sink) {
        if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
            SDL_JoystickID id = e.gdevice.which;
            if (opened.contains(id))
                return;
            SDL_Gamepad* pad = SDL_OpenGamepad(id);
            if (!pad) {
                Logger::Log(
                    std::format("cannot open gamepad {}: {}", id, SDL_GetError()),
                    "Warn"
                );
                return;
            }
            opened[id] = pad;
            const char* name = SDL_GetGamepadName(pad);
            std::string n = name ? name : "";
            state.add(id, n, std::string(input::gamepadTypeName(SDL_GetGamepadType(pad))));
            sink.notifyConnected(static_cast<int>(id), n);
            return;
        }

        auto change = state.process(e);
        if (!change)
            return;

        int id = static_cast<int>(change->id);
        using Kind = input::gamepads::Change::Kind;
        switch (change->kind) {
            case Kind::Removed:
                close(change->id);
                sink.notifyDisconnected(id);
                break;
            case Kind::Button:
                sink.notifyButton(
                    id, input::gamepadButtonName(change->button), change->down
                );
                break;
            case Kind::Axis:
                sink.notifyAxisMoved(
                    id, input::gamepadAxisName(change->axis), change->value
                );
                break;
        }
    }

    std::vector<luau::object::GamepadInfo> connected() const override {
        std::vector<luau::object::GamepadInfo> out;
        for (const auto& g : state.list())
            out.push_back({static_cast<int>(g.id), g.name, g.type});
        return out;
    }

    bool buttonDown(int id, const std::string& name) const override {
        auto b = button(name);
        return id > 0 && state.isDown(static_cast<SDL_JoystickID>(id), b);
    }

    float axis(int id, const std::string& name) const override {
        auto a = axisOf(name);
        return id > 0 ? state.axis(static_cast<SDL_JoystickID>(id), a) : 0.0f;
    }

    bool rumble(int id, float low, float high, int ms) override {
        auto it = opened.find(static_cast<SDL_JoystickID>(id));
        if (id <= 0 || it == opened.end())
            return false;
        return SDL_RumbleGamepad(
            it->second,
            static_cast<Uint16>(std::lround(low * 0xFFFF)),
            static_cast<Uint16>(std::lround(high * 0xFFFF)),
            static_cast<Uint32>(ms)
        );
    }
};
