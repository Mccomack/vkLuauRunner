module;
#include <lua.h>
#include <lualib.h>

export module luau:service.luauPower;
import :common;
import :object.event;
import :object.registry;
import :service.power;
import property;
import signal_safe;

import std;

export namespace luau::object {
    class PowerObject : public Power {
       private:
        Property<EnumItem> state{toEnumItem(PowerState::Unknown)};
        Property<int> percent;
        Property<int> secondsLeft;
        Property<bool> onBattery;

        Event changedEvent;
        Event suspendEvent;
        Event resumeEvent;

        // Event보다 먼저 끊기도록 뒤에 선언
        SafeSignal<PowerState, int>::Connection changedLink =
            relay(changed, changedEvent);
        SafeSignal<>::Connection suspendLink = relay(suspend, suspendEvent);
        SafeSignal<>::Connection resumeLink = relay(resume, resumeEvent);

        objRegInfo regInfo;

        static PowerObject& self(lua_State* L) {
            return *static_cast<PowerObject*>(
                checkObjectInstance(L, 1, "Power")
            );
        }

        static int lGetInfo(lua_State* L);

       public:
        explicit PowerObject(PowerBackend& impl);

        const objRegInfo& info() const { return regInfo; }
    };
}

using luau::object::PowerObject;

PowerObject::PowerObject(PowerBackend& impl)
    : Power(impl) {
    state.bindGet([this](const EnumItem&) {
        return toEnumItem(power.info().state);
    });
    percent.bindGet([this](const int&) { return power.info().percent; });
    secondsLeft.bindGet([this](const int&) {
        return power.info().secondsLeft;
    });
    onBattery.bindGet([this](const bool&) {
        return power.info().state == PowerState::OnBattery;
    });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eEngineScript;

    regInfo.name = "Power";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"GetInfo", kRead, lGetInfo},
    };

    regInfo.properties = {
        prop<EnumItem>{"State", kRead, kWrite, &state, true},
        prop<int>{"Percent", kRead, kWrite, &percent, true},
        prop<int>{"SecondsLeft", kRead, kWrite, &secondsLeft, true},
        prop<bool>{"OnBattery", kRead, kWrite, &onBattery, true},
    };

    regInfo.events = {
        eventProp{"Changed", kRead, &changedEvent},
        eventProp{"Suspend", kRead, &suspendEvent},
        eventProp{"Resume", kRead, &resumeEvent},
    };
}

int PowerObject::lGetInfo(lua_State* L) {
    luau::object::PowerInfo i = self(L).power.info();

    lua_createtable(L, 0, 4);
    luau::pushEnum(L, i.state);
    lua_setfield(L, -2, "State");
    if (i.percent >= 0) {
        lua_pushinteger(L, i.percent);
        lua_setfield(L, -2, "Percent");
    }
    if (i.secondsLeft >= 0) {
        lua_pushinteger(L, i.secondsLeft);
        lua_setfield(L, -2, "SecondsLeft");
    }
    lua_pushboolean(L, i.state == luau::object::PowerState::OnBattery);
    lua_setfield(L, -2, "OnBattery");
    return 1;
}
