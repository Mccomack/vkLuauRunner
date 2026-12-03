module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance;
import :common;
import :object.registry;
import :object.window;
import :object.instance.values;
export import :object.instance.core;
export import :object.instance.proxy;
export import :object.instance.guiObject;
export import :object.instance.text;
export import :object.instance.image;
export import :object.instance.button;
export import :object.instance.screenGui;
export import :object.instance.frame;
export import :object.instance.textLabel;
export import :object.instance.textButton;
export import :object.instance.imageLabel;
export import :object.instance.imageButton;
export import :object.instance.uiCorner;
export import :object.instance.uiListLayout;
export import :object.instance.uiPadding;
export import :object.instance.uiStroke;
export import :object.instance.clone;
export import :object.instance.pointer;
export import :object.instance.window;
export import :object.instance.classes;
export import :object.instance.binding;

import std;

export namespace luau::object {
    // Instance와 값 타입 전역
    void registerInstanceLibrary(lua_State* L);

    // window의 Window Instance를 쌓음. 처음이면 만듦
    void pushWindowInstance(lua_State* L, WindowObject& window);

    // 수거 전 Instance 수(파괴된 것 포함). 없으면 0
    std::size_t instanceCountForTest(lua_State* L);
}

namespace {
    using namespace luau::instance;

    // 인자: Instance, properties
    int applyProperties(lua_State* L) {
        bool window = toInst(L, 1)->cls == Class::Window;
        lua_pushnil(L);
        while (lua_next(L, 2)) {
            if (lua_type(L, -2) == LUA_TSTRING) {
                std::string_view key = lua_tostring(L, -2);
                if (key == "Parent" ||
                    (window && std::ranges::contains(kCreationProps, key))) {
                    lua_pop(L, 1);
                    continue;
                }
            }
            lua_pushvalue(L, -2);
            lua_insert(L, -2);
            lua_settable(L, 1);
        }

        // 다른 속성이 모두 적용된 뒤에 트리에 붙임
        lua_pushstring(L, "Parent");
        lua_pushvalue(L, -1);
        lua_rawget(L, 2);
        if (!lua_isnil(L, -1))
            lua_settable(L, 1);
        return 0;
    }

    int lNew(lua_State* L) {
        std::string_view name = luaL_checkstring(L, 1);
        std::optional<Class> cls = findClass(name);
        if (!cls)
            luaL_error(
                L,
                "Unable to create an Instance of type \"%s\"",
                std::string(name).c_str()
            );

        lua_settop(L, 2);
        bool hasProperties = !lua_isnil(L, 2);
        if (hasProperties && !lua_istable(L, 2))
            luaL_typeerror(L, 2, "table");

        Inst* i = nullptr;
        if (*cls == Class::Window) {
            i = &createWindow(L, hasProperties ? 2 : 0);
        } else {
            i = &newInst(contextFor(L), *cls);
            pushInst(L, *i);
        }
        if (!hasProperties)
            return 1;

        int created = lua_gettop(L);
        lua_pushcfunction(L, applyProperties, "Instance.new");
        lua_pushvalue(L, created);
        lua_pushvalue(L, 2);
        if (lua_pcall(L, 2, 0, 0) != LUA_OK) {
            if (i->cls == Class::Window)
                destroyWindow(*i);
            else
                destroyInst(*i);
            lua_error(L);
        }
        return 1;
    }
}

void luau::object::registerInstanceLibrary(lua_State* L) {
    registerValueTypes(L);
    luau::setObjectResolver(resolveWindow);

    static constexpr funcRegInfo kLib[] = {
        {"new", SecurityType::eDefault, lNew},
    };
    luau::registerLibrary(L, libRegInfo{"Instance", kLib});
}

void luau::object::pushWindowInstance(lua_State* L, WindowObject& window) {
    pushInst(L, adoptWindow(contextFor(L), window));
}

std::size_t luau::object::instanceCountForTest(lua_State* L) {
    auto it = contexts().find(lua_mainthread(L));
    return it == contexts().end() ? 0 : it->second->insts.size();
}
