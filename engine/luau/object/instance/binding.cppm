module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.binding;
import :common;
import :object.event;
import :object.instance.core;
import :object.instance.proxy;
import :object.instance.clone;
import :object.instance.pointer;
import :object.instance.window;
import ui;

import std;

namespace {
    using namespace luau::instance;

    const NodeProp* findNodeProp(Class cls, std::string_view key) {
        for (std::span<const NodeProp> group : classOf(cls).nodeProps)
            for (const NodeProp& p : group)
                if (key == p.name)
                    return &p;
        return nullptr;
    }

    const ModProp* findModProp(Class cls, std::string_view key) {
        for (const ModProp& p : classOf(cls).modProps)
            if (key == p.name)
                return &p;
        return nullptr;
    }

    luau::Event* findEvent(Inst& i, std::string_view key) {
        if (key == "ChildAdded")
            return &i.childAdded;
        if (key == "ChildRemoved")
            return &i.childRemoved;
        if (key == "Destroying")
            return &i.destroying;
        if (key == "Changed")
            return &i.changed;
        std::span<const char* const> names = classOf(i.cls).events;
        for (std::size_t k = 0; k < names.size(); k++)
            if (key == names[k])
                return i.events[k].get();
        return nullptr;
    }

    std::string_view checkKey(lua_State* L) {
        std::size_t len;
        const char* k = lua_tolstring(L, 2, &len);
        if (!k)
            luaL_error(L, "Instance: member name must be a string");
        return {k, len};
    }

    [[noreturn]] void badMember(lua_State* L, Inst& i, std::string_view key) {
        std::string k(key);
        luaL_error(
            L, "'%s' is not a valid member of %s", k.c_str(), nameOf(i.cls)
        );
        std::unreachable();
    }

    void pushParent(lua_State* L, Inst& i) {
        if (i.parent)
            pushInst(L, *i.parent);
        else
            lua_pushnil(L);
    }

    void checkWindowParent(lua_State* L, Inst& i, Inst& w) {
        if (i.cls != Class::ScreenGui)
            luaL_error(L, "only a ScreenGui can be parented to a Window");
        if (w.destroyed || !w.window || w.window->guiClosed())
            luaL_error(L, "the Window is closed");
        if (w.ctx != i.ctx)
            luaL_error(L, "cannot parent to an Instance of another State");
    }

    void checkParent(lua_State* L, Inst& i, Inst* np) {
        if (!np)
            return;
        if (np->cls == Class::Window) {
            checkWindowParent(L, i, *np);
            return;
        }
        if (np->destroyed)
            luaL_error(L, "cannot parent to a destroyed Instance");
        if (np->ctx != i.ctx)
            luaL_error(L, "cannot parent to an Instance of another State");
        for (Inst* p = np; p; p = p->parent)
            if (p == &i)
                luaL_error(
                    L,
                    "Attempt to set parent of %s to %s would result in "
                    "circular reference",
                    i.name.c_str(),
                    np->name.c_str()
                );
        if (i.cls == Class::ScreenGui)
            luaL_error(
                L, "%s can only be parented to a Window or nil", nameOf(i.cls)
            );
        if (isModifier(np->cls))
            luaL_error(L, "%s cannot have children", nameOf(np->cls));
    }

    void setParentFromLua(lua_State* L, Inst& i, int idx) {
        Inst* np = nullptr;
        if (!lua_isnil(L, idx)) {
            np = toInst(L, idx);
            if (!np)
                luaL_error(L, "Parent must be an Instance or nil");
        }
        if (i.cls == Class::Window && np)
            luaL_error(L, "Window can only be parented to nil");
        checkParent(L, i, np);
        if (i.cls != Class::Window)
            setParent(i, np);
    }

    // upvalue 1: 메서드 테이블. Name과 ClassName은 파괴 뒤에도 읽힘
    // Window의 메서드와 창 멤버는 닫힌 뒤에도 찾음(창 쪽 규칙을 따름)
    int instIndex(lua_State* L) {
        Inst& i = checkInst(L, 1);
        std::string_view key = checkKey(L);

        if (key == "Name") {
            pushString(L, i.name);
            return 1;
        }
        if (key == "ClassName") {
            lua_pushstring(L, nameOf(i.cls));
            return 1;
        }
        bool window = i.cls == Class::Window;
        if (!window)
            checkLive(L, 1);

        if (key == "Parent") {
            checkLive(L, 1);
            pushParent(L, i);
            return 1;
        }
        if (luau::Event* e = findEvent(i, key)) {
            checkLive(L, 1);
            e->pushLuau(L, key, luau::SecurityType::eNone);
            return 1;
        }
        if (const NodeProp* p = findNodeProp(i.cls, key)) {
            withNode(i, [&](const ui::Node& n) { p->get(L, n); });
            return 1;
        }
        if (const ModProp* p = findModProp(i.cls, key)) {
            p->get(L, i);
            return 1;
        }

        lua_pushlstring(L, key.data(), key.size());
        lua_rawget(L, lua_upvalueindex(1));
        if (!lua_isnil(L, -1))
            return 1;
        if (window)
            return indexWindow(L, i);
        badMember(L, i, key);
    }

    int instNewIndex(lua_State* L) {
        Inst& i = checkInst(L, 1);
        std::string_view key = checkKey(L);

        int cur = currentLevel(L);
        constexpr int required = static_cast<int>(luau::SecurityType::eDefault);
        if (cur < required) {
            std::string k(key);
            luaL_error(
                L,
                "Cannot write property '%s'. required level: %d, current "
                "level: %d. ",
                k.c_str(),
                required,
                cur
            );
        }
        bool window = i.cls == Class::Window;
        if (!window)
            checkLive(L, 1);

        if (key == "Name") {
            checkLive(L, 1);
            std::size_t len;
            const char* s = luaL_checklstring(L, 3, &len);
            if (assign(i.name, std::string(s, len)))
                i.changed.fire("Name");
            return 0;
        }
        if (key == "Parent") {
            checkLive(L, 1);
            setParentFromLua(L, i, 3);
            return 0;
        }
        if (const NodeProp* p = findNodeProp(i.cls, key)) {
            if (!p->set)
                luaL_error(L, "property '%s' is read-only", p->name);
            bool changed =
                withNode(i, [&](ui::Node& n) { return p->set(L, n, 3); });
            if (changed && key == "Interactable")
                interactableChanged(i);
            if (changed)
                i.changed.fire(p->name);
            return 0;
        }
        if (const ModProp* p = findModProp(i.cls, key)) {
            if (!p->set)
                luaL_error(L, "property '%s' is read-only", p->name);
            if (p->set(L, i, 3)) {
                if (i.parent)
                    applyModifiers(*i.parent);
                i.changed.fire(p->name);
            }
            return 0;
        }
        if (key == "ClassName")
            luaL_error(L, "property 'ClassName' is read-only");
        if (findEvent(i, key))
            luaL_error(
                L, "cannot assign to event '%s'", std::string(key).c_str()
            );

        lua_pushlstring(L, key.data(), key.size());
        lua_rawget(L, lua_upvalueindex(1));
        if (!lua_isnil(L, -1))
            luaL_error(
                L, "cannot assign to method '%s'", std::string(key).c_str()
            );
        lua_pop(L, 1);
        if (window)
            return setWindowMember(L, i, key);
        badMember(L, i, key);
    }

    int instToString(lua_State* L) {
        pushString(L, checkInst(L, 1).name);
        return 1;
    }

    int lDestroy(lua_State* L) {
        Inst& i = checkInst(L, 1);
        if (i.cls == Class::Window)
            destroyWindow(i);
        else
            destroyInst(checkLive(L, 1));
        return 0;
    }

    int lClone(lua_State* L) {
        Inst& src = checkLive(L, 1);
        if (src.cls == Class::Window)
            return cloneWindow(L, src);
        Inst& copy = cloneInto(src, nullptr);
        pushInst(L, copy);
        return 1;
    }

    int lGetChildren(lua_State* L) {
        Inst& i = checkLive(L, 1);
        std::vector<Inst*> kids = i.children;
        lua_createtable(L, static_cast<int>(kids.size()), 0);
        int n = 1;
        for (Inst* k : kids) {
            pushInst(L, *k);
            lua_rawseti(L, -2, n++);
        }
        return 1;
    }

    Inst* findChild(Inst& i, std::string_view name, bool recursive) {
        for (Inst* k : i.children)
            if (k->name == name)
                return k;
        if (!recursive)
            return nullptr;
        for (Inst* k : i.children)
            if (Inst* found = findChild(*k, name, true))
                return found;
        return nullptr;
    }

    int lFindFirstChild(lua_State* L) {
        Inst& i = checkLive(L, 1);
        std::size_t len;
        const char* s = luaL_checklstring(L, 2, &len);
        bool recursive = lua_toboolean(L, 3) != 0;
        if (Inst* found = findChild(i, {s, len}, recursive))
            pushInst(L, *found);
        else
            lua_pushnil(L);
        return 1;
    }

    bool isA(Class cls, std::string_view name) {
        const ClassInfo& info = classOf(cls);
        return name == info.name || name == "Instance" ||
               std::ranges::contains(info.bases, name, [](const char* b) {
                   return std::string_view(b);
               });
    }

    int lIsA(lua_State* L) {
        Inst& i = checkLive(L, 1);
        lua_pushboolean(L, isA(i.cls, luaL_checkstring(L, 2)));
        return 1;
    }

    int lGetFullName(lua_State* L) {
        Inst& i = checkLive(L, 1);
        std::string full = i.name;
        for (Inst* p = i.parent; p; p = p->parent)
            full = p->name + "." + full;
        pushString(L, full);
        return 1;
    }

    int lIsDescendantOf(lua_State* L) {
        Inst& i = checkLive(L, 1);
        Inst* other = toInst(L, 2);
        if (!other)
            luaL_typeerror(L, 2, "Instance");
        bool found = false;
        for (Inst* p = i.parent; p && !found; p = p->parent)
            found = p == other;
        lua_pushboolean(L, found);
        return 1;
    }

    constexpr luau::funcRegInfo kMethods[] = {
        {"Destroy", luau::SecurityType::eDefault, lDestroy},
        {"Clone", luau::SecurityType::eDefault, lClone},
        {"GetChildren", luau::SecurityType::eNone, lGetChildren},
        {"FindFirstChild", luau::SecurityType::eNone, lFindFirstChild},
        {"IsA", luau::SecurityType::eNone, lIsA},
        {"GetFullName", luau::SecurityType::eNone, lGetFullName},
        {"IsDescendantOf", luau::SecurityType::eNone, lIsDescendantOf},
    };
}

void luau::instance::pushClassMeta(lua_State* L, Class cls) {
    const std::string mtName = std::string("luau.Instance.") + nameOf(cls);
    if (!luaL_newmetatable(L, mtName.c_str()))
        return;

    lua_newtable(L);
    auto add = [L](const luau::funcRegInfo& f) {
        lua_pushinteger(L, static_cast<int>(f.reqLevel));
        lua_pushcfunction(L, f.func, f.name.data());
        lua_pushcclosure(L, &luau::securityWrapper, f.name.data(), 2);
        lua_setfield(L, -2, f.name.data());
    };
    std::ranges::for_each(kMethods, add);
    lua_setreadonly(L, -1, true);
    lua_pushvalue(L, -1);
    lua_pushcclosure(L, instIndex, "__index", 1);
    lua_setfield(L, -3, "__index");
    lua_pushcclosure(L, instNewIndex, "__newindex", 1);
    lua_setfield(L, -2, "__newindex");

    lua_pushcfunction(L, instToString, "__tostring");
    lua_setfield(L, -2, "__tostring");
    lua_pushstring(L, "Instance");
    lua_setfield(L, -2, "__type");
    lua_pushstring(L, "The metatable is locked");
    lua_setfield(L, -2, "__metatable");
    lua_setreadonly(L, -1, true);
}
