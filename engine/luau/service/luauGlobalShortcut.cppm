module;
#include <lua.h>
#include <lualib.h>

export module luau:service.luauGlobalShortcut;
import :common;
import :object.event;
import :object.registry;
import :service.globalShortcut;
import property;
import signal_safe;

import std;

export namespace luau::object {
    class GlobalShortcutObject : public GlobalShortcut {
       private:
        Property<bool> supported;

        Event triggeredEvent;
        // Event보다 먼저 끊기도록 뒤에 선언
        SafeSignal<std::string_view>::Connection triggeredLink =
            relay(triggered, triggeredEvent);

        objRegInfo regInfo;

        static GlobalShortcutObject& self(lua_State* L) {
            return *static_cast<GlobalShortcutObject*>(
                checkObjectInstance(L, 1, "GlobalShortcut")
            );
        }

        static int lRegister(lua_State* L);
        static int lUnregister(lua_State* L);
        static int lUnregisterAll(lua_State* L);
        static int lIsRegistered(lua_State* L);

       public:
        explicit GlobalShortcutObject(GlobalShortcutBackend& impl);

        const objRegInfo& info() const { return regInfo; }
    };
}

using luau::object::GlobalShortcutObject;

GlobalShortcutObject::GlobalShortcutObject(GlobalShortcutBackend& impl)
    : GlobalShortcut(impl) {
    supported.bindGet([this](const bool&) { return shortcuts.supported(); });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kUse = SecurityType::ePlugin;
    constexpr Capability kCap = Capability::eShortcut;

    regInfo.name = "GlobalShortcut";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"Register", kUse, lRegister, kCap},
        funcRegInfo{"Unregister", kUse, lUnregister, kCap},
        funcRegInfo{"UnregisterAll", kUse, lUnregisterAll, kCap},
        funcRegInfo{"IsRegistered", kUse, lIsRegistered, kCap},
    };

    regInfo.properties = {
        prop<bool>{"Supported", kRead, kUse, &supported, true},
    };

    regInfo.events = {
        eventProp{"Triggered", kUse, &triggeredEvent, kCap},
    };
}

namespace {
    std::string_view checkAccelerator(lua_State* L) {
        std::size_t len = 0;
        const char* s = luaL_checklstring(L, 2, &len);
        return {s, len};
    }
}

int GlobalShortcutObject::lRegister(lua_State* L) {
    GlobalShortcutObject& obj = self(L);
    lua_pushboolean(L, obj.shortcuts.add(checkAccelerator(L)));
    return 1;
}

int GlobalShortcutObject::lUnregister(lua_State* L) {
    GlobalShortcutObject& obj = self(L);
    obj.shortcuts.remove(checkAccelerator(L));
    return 0;
}

int GlobalShortcutObject::lUnregisterAll(lua_State* L) {
    self(L).shortcuts.clear();
    return 0;
}

int GlobalShortcutObject::lIsRegistered(lua_State* L) {
    GlobalShortcutObject& obj = self(L);
    lua_pushboolean(L, obj.shortcuts.contains(checkAccelerator(L)));
    return 1;
}
