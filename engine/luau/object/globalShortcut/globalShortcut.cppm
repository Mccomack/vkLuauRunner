module;
#include <lua.h>
#include <lualib.h>

export module luau:object.globalShortcut;
import :common;
import :object.event;
import :object.registry;
import property;

import std;

export namespace luau::object {
    class LuauGlobalShortcut {
       public:
        virtual ~LuauGlobalShortcut() = default;

        virtual bool supported() const = 0;

        // 형식 오류, 개수 초과는 예외. 이미 등록됐거나 OS가 거부하면 false
        virtual bool add(std::string_view accelerator) = 0;
        // 형식 오류는 예외
        virtual bool remove(std::string_view accelerator) = 0;
        virtual bool contains(std::string_view accelerator) const = 0;
        virtual void clear() = 0;
    };

    class GlobalShortcutObject {
       private:
        LuauGlobalShortcut& shortcuts;

        Property<bool> supported;

        Event triggered;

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
        explicit GlobalShortcutObject(LuauGlobalShortcut& impl);

        GlobalShortcutObject(const GlobalShortcutObject&) = delete;
        GlobalShortcutObject& operator=(const GlobalShortcutObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        void notifyTriggered(std::string_view accelerator) {
            triggered.fire(accelerator);
        }
    };
}

using luau::object::GlobalShortcutObject;

GlobalShortcutObject::GlobalShortcutObject(LuauGlobalShortcut& impl)
    : shortcuts(impl) {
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
        eventProp{"Triggered", kUse, &triggered, kCap},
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
