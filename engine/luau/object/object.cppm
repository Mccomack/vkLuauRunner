module;
#include <lua.h>

export module luau:object;
export import :object.base;
export import :object.registry;
export import :object.window;
export import :object.app;
export import :object.gamepad;
export import :object.clipboard;
export import :object.globalShortcut;
export import :object.power;
export import :object.tray;
export import :object.notification;
export import :object.dialog;
export import :object.instance;
export import :object.instance.values;
import :common;

export namespace luau::object {
    void registerDefaultObjects(lua_State* L);
}

void luau::object::registerDefaultObjects(lua_State* L) {
    for (luau::objRegInfo* objInfo : luau::getDefaultObjects()) {
        luau::registerObject(L, *objInfo);
    }
}