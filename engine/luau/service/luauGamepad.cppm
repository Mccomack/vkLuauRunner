module;
#include <lua.h>
#include <lualib.h>

export module luau:service.luauGamepad;
import :common;
import :object.event;
import :object.registry;
import :service.gamepad;
import property;
import input;
import signal_safe;

import std;

export namespace luau::object {
    class GamepadObject : public Gamepad {
       private:
        Property<float> deadzoneProp;

        Event connectedEvent;
        Event disconnectedEvent;
        Event buttonDownEvent;
        Event buttonUpEvent;
        Event axisMovedEvent;

        // Event보다 먼저 끊기도록 뒤에 선언
        SafeSignal<int, std::string_view>::Connection connectedLink =
            relay(connected, connectedEvent);
        SafeSignal<int>::Connection disconnectedLink =
            relay(disconnected, disconnectedEvent);
        SafeSignal<int, input::gamepadButton>::Connection buttonDownLink =
            relay(buttonDown, buttonDownEvent);
        SafeSignal<int, input::gamepadButton>::Connection buttonUpLink =
            relay(buttonUp, buttonUpEvent);
        SafeSignal<int, input::gamepadAxis, float>::Connection axisMovedLink =
            relay(axisMoved, axisMovedEvent);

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
        explicit GamepadObject(GamepadBackend& impl);

        const objRegInfo& info() const { return regInfo; }
    };
}

using luau::object::GamepadObject;

GamepadObject::GamepadObject(GamepadBackend& impl)
    : Gamepad(impl) {
    deadzoneProp.bindGet([this](const float&) { return deadzone(); });
    deadzoneProp.bindSet([this](const float&, const float& req) {
        setDeadzone(req);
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
        prop<float>{"Deadzone", kRead, kWrite, &deadzoneProp},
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
    lua_pushnumber(L, g.axis(id, luau::checkEnum<input::gamepadAxis>(L, 3)));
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
        luaL_error(
            L, "Rumble duration must be between 0 and %d ms", kMaxRumbleMs
        );

    lua_pushboolean(
        L,
        g.pads.rumble(
            id,
            static_cast<float>(low),
            static_cast<float>(high),
            static_cast<int>(ms)
        )
    );
    return 1;
}
