module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.luauInstance;
import :common;
import :object.event;
import :object.registry;
import :object.window;
import :object.instance.luauValues;
import :object.instance.classes;
import :object.instance.instance;
import :object.instance.store;
import :object.instance.luauStore;
import :object.instance.luauProps;
import :object.instance.luauClasses;
import :object.instance.proxy;
import :object.instance.luauWindowInstance;
export import :object.instance.pointer;
import ui;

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

    const NodeProp* findNodeProp(Class cls, std::string_view key) {
        for (std::span<const NodeProp> group : luauClassOf(cls).nodeProps)
            for (const NodeProp& p : group)
                if (key == p.name)
                    return &p;
        return nullptr;
    }

    const ModProp* findModProp(Class cls, std::string_view key) {
        for (const ModProp& p : luauClassOf(cls).modProps)
            if (key == p.name)
                return &p;
        return nullptr;
    }

    bool isEvent(Class cls, std::string_view key) {
        return key == "ChildAdded" || key == "ChildRemoved" ||
               key == "Destroying" || key == "Changed" ||
               std::ranges::contains(classOf(cls).events, key, [](auto n) {
                   return std::string_view(n);
               });
    }

    // 이벤트 이름이 아니면 null. 처음이면 이벤트를 만듦
    luau::Event* findEvent(lua_State* L, Inst& i, std::string_view key) {
        if (!isEvent(i.cls, key))
            return nullptr;
        Binding& b = bindingFor(L);
        constexpr std::pair<const char*, EventSlot> kCommon[] = {
            {"ChildAdded", EventSlot::ChildAdded},
            {"ChildRemoved", EventSlot::ChildRemoved},
            {"Destroying", EventSlot::Destroying},
            {"Changed", EventSlot::Changed},
        };
        for (auto [name, slot] : kCommon)
            if (key == name)
                return &eventOf(b, i, std::to_underlying(slot));
        std::span<const char* const> names = classOf(i.cls).events;
        for (std::size_t k = 0; k < names.size(); k++)
            if (key == names[k])
                return &eventOf(b, i, std::to_underlying(EventSlot::Class) + k);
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

    // 실패하면 luaL_error처럼 위치를 붙인 메시지를 쌓고 false
    template <typename F>
    bool tryRule(lua_State* L, F&& f) {
        try {
            f();
            return true;
        } catch (const std::invalid_argument& e) {
            luaL_where(L, 1);
            lua_pushstring(L, e.what());
            lua_concat(L, 2);
            return false;
        }
    }

    void setParentFromLua(lua_State* L, Inst& i, int idx) {
        Inst* np = nullptr;
        if (!lua_isnil(L, idx)) {
            np = toInst(L, idx);
            if (!np)
                luaL_error(L, "Parent must be an Instance or nil");
        }
        if (!tryRule(L, [&] { checkParent(i, np); }))
            lua_error(L);
        if (i.cls != Class::Window)
            setParent(i, np);
    }

    // 닫힌 Window에서 찾을 수 있는 멤버. 나머지는 연결, 핸들러 누수 방지로 거부
    bool closedWindowMember(std::string_view key) {
        return key == "IsClosed" || key == "Close" || key == "Destroy";
    }

    // upvalue 1: 메서드 테이블. Name과 ClassName은 파괴 뒤에도 읽힘
    int instIndex(lua_State* L) {
        Inst& i = checkInst(L, 1);
        std::string_view key = checkKey(L);

        if (key == "Name") {
            pushString(L, i.name);
            return 1;
        }
        if (key == "ClassName") {
            pushString(L, i.className());
            return 1;
        }
        bool window = i.cls == Class::Window;
        if (!window || !closedWindowMember(key))
            checkLive(L, 1);

        if (key == "Parent") {
            checkLive(L, 1);
            pushParent(L, i);
            return 1;
        }
        if (luau::Event* e = findEvent(L, i, key)) {
            checkLive(L, 1);
            e->pushLuau(L, key);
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

        constexpr luau::Capability kWrite = luau::Capability::eInstance;
        if (!luau::canAccess(L, kWrite))
            luau::accessDenied(L, kWrite, "write property", key);
        bool window = i.cls == Class::Window;
        checkLive(L, 1);

        if (key == "Name") {
            std::size_t len;
            const char* s = luaL_checklstring(L, 3, &len);
            if (assign(i.name, std::string(s, len)))
                propertyChanged(i, "Name");
            return 0;
        }
        if (key == "Parent") {
            setParentFromLua(L, i, 3);
            return 0;
        }
        if (const NodeProp* p = findNodeProp(i.cls, key)) {
            if (!p->set)
                luaL_error(L, "property '%s' is read-only", p->name);
            bool changed =
                withNode(i, [&](ui::Node& n) { return p->set(L, n, 3); });
            if (changed)
                propertyChanged(i, p->name);
            return 0;
        }
        if (const ModProp* p = findModProp(i.cls, key)) {
            if (!p->set)
                luaL_error(L, "property '%s' is read-only", p->name);
            if (p->set(L, i, 3))
                propertyChanged(i, p->name);
            return 0;
        }
        if (key == "ClassName")
            luaL_error(L, "property 'ClassName' is read-only");
        if (isEvent(i.cls, key))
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

    // 창 클래스는 Instance 능력 위에 창 능력도 필요
    void requireWindowCapability(lua_State* L) {
        constexpr luau::Capability kWindow = luau::Capability::eWindow;
        if (!luau::canAccess(L, kWindow))
            luau::accessDenied(L, kWindow);
    }

    int lDestroy(lua_State* L) {
        Inst& i = checkInst(L, 1);
        if (i.cls == Class::Window) {
            requireWindowCapability(L);
            destroyWindow(i);
        }
        else
            destroyInst(checkLive(L, 1));
        return 0;
    }

    int lClone(lua_State* L) {
        Inst& src = checkLive(L, 1);
        if (src.cls == Class::Window) {
            requireWindowCapability(L);
            return cloneWindow(L, src);
        }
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

    int lIsA(lua_State* L) {
        Inst& i = checkLive(L, 1);
        lua_pushboolean(L, i.isA(luaL_checkstring(L, 2)));
        return 1;
    }

    int lGetFullName(lua_State* L) {
        pushString(L, fullName(checkLive(L, 1)));
        return 1;
    }

    int lIsDescendantOf(lua_State* L) {
        Inst& i = checkLive(L, 1);
        Inst* other = toInst(L, 2);
        if (!other)
            luaL_typeerror(L, 2, "Instance");
        lua_pushboolean(L, isDescendantOf(i, *other));
        return 1;
    }

    constexpr luau::funcRegInfo kMethods[] = {
        {"Destroy", luau::Capability::eInstance, lDestroy},
        {"Clone", luau::Capability::eInstance, lClone},
        {"GetChildren", luau::Capability::eNone, lGetChildren},
        {"FindFirstChild", luau::Capability::eNone, lFindFirstChild},
        {"IsA", luau::Capability::eNone, lIsA},
        {"GetFullName", luau::Capability::eNone, lGetFullName},
        {"IsDescendantOf", luau::Capability::eNone, lIsDescendantOf},
    };
}

void luau::instance::pushClassMeta(lua_State* L, Class cls) {
    const std::string mtName = std::string("luau.Instance.") + nameOf(cls);
    if (!luaL_newmetatable(L, mtName.c_str()))
        return;

    lua_newtable(L);
    auto add = [L](const luau::funcRegInfo& f) {
        lua_pushinteger(L, luau::encodeRequirement(f.cap));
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

namespace {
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
            requireWindowCapability(L);
            i = &createWindow(L, hasProperties ? 2 : 0);
        } else {
            i = &newInst(bindingFor(L).store, *cls);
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
        {"new", Capability::eInstance, lNew},
    };
    luau::registerLibrary(L, libRegInfo{"Instance", kLib});
}

void luau::object::pushWindowInstance(lua_State* L, WindowObject& window) {
    pushInst(L, adoptWindow(bindingFor(L).store, window));
}

std::size_t luau::object::instanceCountForTest(lua_State* L) {
    auto it = contexts().find(lua_mainthread(L));
    return it == contexts().end() ? 0 : it->second->store.insts.size();
}
