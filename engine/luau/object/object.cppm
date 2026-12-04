module;
#include <lua.h>

export module luau:object;
export import :object._enum;
export import :object.base;
export import :object.registry;
export import :object.window;
export import :object.instance;
export import :object.instance.values;
export import :object.engine;
import :common;

export namespace luau::object {
    void registerDefaultObjects(lua_State* L);
}

void luau::object::registerDefaultObjects(lua_State* L) {
    registerEngine(L);
}