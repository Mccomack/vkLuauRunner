module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.proxy;
import :common;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.store;
import :object.instance.luauStore;

import std;

namespace luau::instance {
    Inst* toInst(lua_State* L, int idx);
    Inst& checkInst(lua_State* L, int idx);
    // 파괴된 Instance, 닫힌 Window면 스크립트 오류
    Inst& checkLive(lua_State* L, int idx);
    int currentLevel(lua_State* L);
    void pushClassMeta(lua_State* L, Class cls);
}

namespace luau::instance {
    namespace {
        constexpr int kInstanceTag = 99;
        constexpr const char* kProxiesKey = "__vkluau_instances";

        struct Proxy {
            std::shared_ptr<Binding> binding;
            Inst* inst;
        };

        // GC 중: Lua API 금지
        void destroyProxy(lua_State*, void* p) {
            auto* px = static_cast<Proxy*>(p);
            px->inst->refs--;
            requestSweep(px->binding->store);
            std::destroy_at(px);
        }
    }

    Inst* toInst(lua_State* L, int idx) {
        auto* px =
            static_cast<Proxy*>(lua_touserdatatagged(L, idx, kInstanceTag));
        return px ? px->inst : nullptr;
    }

    Inst& checkInst(lua_State* L, int idx) {
        Inst* i = toInst(L, idx);
        if (!i)
            luaL_typeerror(L, idx, "Instance");
        return *i;
    }

    Inst& checkLive(lua_State* L, int idx) {
        Inst& i = checkInst(L, idx);
        if (i.destroyed && i.cls == Class::Window)
            luaL_error(L, "window has been closed");
        if (i.destroyed)
            luaL_error(
                L, "%s '%s' has been destroyed", nameOf(i.cls), i.name.c_str()
            );
        return i;
    }

    int currentLevel(lua_State* L) {
        auto* env =
            static_cast<luau::environmentContext*>(lua_getthreaddata(L));
        return env ? static_cast<int>(env->secType) : 0;
    }

    void pushInst(lua_State* L, Inst& i) {
        luaL_checkstack(L, 4, "Instance");
        lua_getfield(L, LUA_REGISTRYINDEX, kProxiesKey);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
            lua_createtable(L, 0, 1);
            lua_pushstring(L, "v");
            lua_setfield(L, -2, "__mode");
            lua_setmetatable(L, -2);
            lua_pushvalue(L, -1);
            lua_setfield(L, LUA_REGISTRYINDEX, kProxiesKey);
        }

        lua_pushlightuserdata(L, &i);
        lua_rawget(L, -2);
        if (!lua_isnil(L, -1)) {
            lua_remove(L, -2);
            return;
        }
        lua_pop(L, 1);

        // 할당 전에 준비: 생성 전 throw면 dtor가 빈 메모리를 파괴
        std::shared_ptr<Binding> binding = bindingFor(L).shared_from_this();
        lua_setuserdatadtor(L, kInstanceTag, destroyProxy);
        void* mem = lua_newuserdatatagged(L, sizeof(Proxy), kInstanceTag);
        std::construct_at(
            static_cast<Proxy*>(mem), Proxy{std::move(binding), &i}
        );
        i.refs++;
        pushClassMeta(L, i.cls);
        lua_setmetatable(L, -2);

        lua_pushlightuserdata(L, &i);
        lua_pushvalue(L, -2);
        lua_rawset(L, -4);
        lua_remove(L, -2);
    }
}
