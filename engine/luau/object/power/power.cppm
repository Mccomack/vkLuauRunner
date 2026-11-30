module;
#include <lua.h>
#include <lualib.h>

export module luau:object.power;
import :common;
import :object.event;
import :object.registry;
import property;

import std;

export namespace luau::object {
    struct PowerInfo {
        // "OnBattery", "NoBattery", "Charging", "Charged", "Unknown"
        std::string state = "Unknown";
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

    class LuauPower {
       public:
        virtual ~LuauPower() = default;

        virtual PowerInfo info() const = 0;
    };

    class PowerObject {
       private:
        LuauPower& power;
        PowerInfo last;

        Property<std::string> state;
        Property<int> percent;
        Property<int> secondsLeft;
        Property<bool> onBattery;

        Event changed;
        Event suspend;
        Event resume;

        objRegInfo regInfo;

        static PowerObject& self(lua_State* L) {
            return *static_cast<PowerObject*>(checkObjectInstance(L, 1, "Power"));
        }

        static int lGetInfo(lua_State* L);

       public:
        explicit PowerObject(LuauPower& impl);

        PowerObject(const PowerObject&) = delete;
        PowerObject& operator=(const PowerObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        // 직전 확인 때와 상태나 잔량이 다르면 Changed
        void poll();
        void notifySuspend() { suspend.fire(); }
        void notifyResume() { resume.fire(); }
    };
}

using luau::object::PowerObject;

PowerObject::PowerObject(LuauPower& impl)
    : power(impl),
      last(impl.info()) {
    state.bindGet([this](const std::string&) { return power.info().state; });
    percent.bindGet([this](const int&) { return power.info().percent; });
    secondsLeft.bindGet([this](const int&) { return power.info().secondsLeft; });
    onBattery.bindGet([this](const bool&) {
        return power.info().state == "OnBattery";
    });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eEngineScript;

    regInfo.name = "Power";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"GetInfo", kRead, lGetInfo},
    };

    regInfo.properties = {
        prop<std::string>{"State", kRead, kWrite, &state, true},
        prop<int>{"Percent", kRead, kWrite, &percent, true},
        prop<int>{"SecondsLeft", kRead, kWrite, &secondsLeft, true},
        prop<bool>{"OnBattery", kRead, kWrite, &onBattery, true},
    };

    regInfo.events = {
        eventProp{"Changed", kRead, &changed},
        eventProp{"Suspend", kRead, &suspend},
        eventProp{"Resume", kRead, &resume},
    };
}

void PowerObject::poll() {
    PowerInfo now = power.info();
    bool fire = luau::object::powerChanged(last, now);
    last = now;
    if (fire)
        changed.fire(now.state, now.percent);
}

int PowerObject::lGetInfo(lua_State* L) {
    luau::object::PowerInfo i = self(L).power.info();

    lua_createtable(L, 0, 4);
    lua_pushlstring(L, i.state.data(), i.state.size());
    lua_setfield(L, -2, "State");
    if (i.percent >= 0) {
        lua_pushinteger(L, i.percent);
        lua_setfield(L, -2, "Percent");
    }
    if (i.secondsLeft >= 0) {
        lua_pushinteger(L, i.secondsLeft);
        lua_setfield(L, -2, "SecondsLeft");
    }
    lua_pushboolean(L, i.state == "OnBattery");
    lua_setfield(L, -2, "OnBattery");
    return 1;
}
