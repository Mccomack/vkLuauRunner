module;
#include <lua.h>
#include <lualib.h>

export module luau:object.gamepad;
import :common;
import :object.event;
import :object.registry;
import property;
import input;

import std;

export namespace luau::object {
    struct GamepadInfo {
        int id = 0;
        std::string name;
        input::gamepadType type = input::gamepadType::Unknown;
    };

    class LuauGamepad {
       public:
        virtual ~LuauGamepad() = default;

        virtual std::vector<GamepadInfo> connected() const = 0;

        // 없는 기기는 false, 0
        virtual bool buttonDown(int id, input::gamepadButton button) const = 0;
        // 데드존 전 값. 스틱 -1..1, 트리거 0..1
        virtual float axis(int id, input::gamepadAxis axis) const = 0;

        // 인자는 검증된 값. 기기가 없거나 진동 미지원이면 false
        virtual bool rumble(int id, float low, float high, int ms) = 0;
    };

    class GamepadObject {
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

       private:
        LuauGamepad& pads;

        Property<float> deadzone;
        float deadzoneValue = kDefaultDeadzone;

        Event connectedEvent;
        Event disconnectedEvent;
        Event buttonDownEvent;
        Event buttonUpEvent;
        Event axisMovedEvent;

        objRegInfo regInfo;

        static GamepadObject& self(lua_State* L) {
            return *static_cast<GamepadObject*>(
                checkObjectInstance(L, 1, "Gamepad")
            );
        }

        static int lGetConnected(lua_State* L);
        static int lIsButtonDown(lua_State* L);
        static int lGetAxis(lua_State* L);
        static int lGetRawAxis(lua_State* L);
        static int lRumble(lua_State* L);

       public:
        explicit GamepadObject(LuauGamepad& impl);
        ~GamepadObject() = default;

        GamepadObject(const GamepadObject&) = delete;
        GamepadObject& operator=(const GamepadObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        void notifyConnected(int id, std::string_view name) {
            connectedEvent.fire(id, name);
        }
        void notifyDisconnected(int id) { disconnectedEvent.fire(id); }
        void notifyButton(int id, input::gamepadButton button, bool down) {
            if (down)
                buttonDownEvent.fire(id, button);
            else
                buttonUpEvent.fire(id, button);
        }
        // 데드존 전 값
        void notifyAxisMoved(int id, input::gamepadAxis axis, float value) {
            axisMovedEvent.fire(id, axis, value + 0.0f);
        }
    };
}

using luau::object::GamepadObject;

GamepadObject::GamepadObject(LuauGamepad& impl)
    : pads(impl) {
    deadzone.bindGet([this](const float&) { return deadzoneValue; });
    deadzone.bindSet([this](const float&, const float& req) {
        if (!(req >= 0.0f && req < 1.0f))
            throw std::invalid_argument("Deadzone must be at least 0 and below 1");
        deadzoneValue = req;
        return req;
    });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eDefault;

    regInfo.name = "Gamepad";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"GetConnected", kRead, lGetConnected},
        funcRegInfo{"IsButtonDown", kRead, lIsButtonDown},
        funcRegInfo{"GetAxis", kRead, lGetAxis},
        funcRegInfo{"GetRawAxis", kRead, lGetRawAxis},
        funcRegInfo{"Rumble", kWrite, lRumble},
    };

    regInfo.properties = {
        prop<float>{"Deadzone", kRead, kWrite, &deadzone},
    };

    regInfo.events = {
        eventProp{"Connected", kRead, &connectedEvent},
        eventProp{"Disconnected", kRead, &disconnectedEvent},
        eventProp{"ButtonDown", kRead, &buttonDownEvent},
        eventProp{"ButtonUp", kRead, &buttonUpEvent},
        eventProp{"AxisMoved", kRead, &axisMovedEvent},
    };
}

int GamepadObject::lGetConnected(lua_State* L) {
    std::vector<luau::object::GamepadInfo> list = self(L).pads.connected();

    lua_createtable(L, static_cast<int>(list.size()), 0);
    int i = 1;
    for (const auto& g : list) {
        lua_createtable(L, 0, 3);
        lua_pushinteger(L, g.id);
        lua_setfield(L, -2, "Id");
        lua_pushlstring(L, g.name.data(), g.name.size());
        lua_setfield(L, -2, "Name");
        luau::pushEnum(L, g.type);
        lua_setfield(L, -2, "Type");
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int GamepadObject::lIsButtonDown(lua_State* L) {
    GamepadObject& g = self(L);
    int id = luaL_checkinteger(L, 2);
    lua_pushboolean(
        L, g.pads.buttonDown(id, luau::checkEnum<input::gamepadButton>(L, 3))
    );
    return 1;
}

int GamepadObject::lGetAxis(lua_State* L) {
    GamepadObject& g = self(L);
    int id = luaL_checkinteger(L, 2);
    float raw = g.pads.axis(id, luau::checkEnum<input::gamepadAxis>(L, 3));
    lua_pushnumber(L, applyDeadzone(raw, g.deadzoneValue));
    return 1;
}

int GamepadObject::lGetRawAxis(lua_State* L) {
    GamepadObject& g = self(L);
    int id = luaL_checkinteger(L, 2);
    float raw = g.pads.axis(id, luau::checkEnum<input::gamepadAxis>(L, 3));
    lua_pushnumber(L, raw + 0.0f);
    return 1;
}

int GamepadObject::lRumble(lua_State* L) {
    GamepadObject& g = self(L);
    int id = luaL_checkinteger(L, 2);
    double low = luaL_checknumber(L, 3);
    double high = luaL_checknumber(L, 4);
    double ms = luaL_checknumber(L, 5);

    if (!(low >= 0 && low <= 1) || !(high >= 0 && high <= 1))
        luaL_error(L, "Rumble strength must be between 0 and 1");
    if (!(ms >= 0 && ms <= kMaxRumbleMs))
        luaL_error(L, "Rumble duration must be between 0 and %d ms", kMaxRumbleMs);

    lua_pushboolean(
        L,
        g.pads.rumble(
            id, static_cast<float>(low), static_cast<float>(high), static_cast<int>(ms)
        )
    );
    return 1;
}
