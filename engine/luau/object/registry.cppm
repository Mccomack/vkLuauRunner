module;
#include <lua.h>
#include <lualib.h>

export module luau:object.registry;
import :common;
import :object.event;
import :object.instance.luauValues;
import property;
import ui;

import std;

export namespace luau {
    void* checkObjectInstance(lua_State* L, int idx);
    void* checkObjectInstance(lua_State* L, int idx, const char* name);
    // 그 이름의 객체가 아니면 nullptr
    void* toObjectInstance(lua_State* L, int idx, const char* name);

    // 객체 핸들이 아닌 userdata를 위 두 함수가 풀 때. 못 풀면 nullptr
    using ObjectResolver = const objRegInfo* (*)(lua_State* L, int idx);
    void setObjectResolver(ObjectResolver resolver);
}

namespace {
    constexpr int kObjectTag = 91;

    struct ObjectHandle {
        const luau::objRegInfo* info;
        std::shared_ptr<void> keepAlive;
    };

    std::string metatableName(const luau::objRegInfo& info) {
        return std::format(
            "luau.object.{}@{}", info.name, static_cast<const void*>(&info)
        );
    }

    void destroyObjectHandle(lua_State*, void* p) {
        std::destroy_at(static_cast<ObjectHandle*>(p));
    }

    luau::ObjectResolver objectResolver = nullptr;

    const luau::objRegInfo* resolveInfo(lua_State* L, int idx) {
        auto* h = static_cast<ObjectHandle*>(
            lua_touserdatatagged(L, idx, kObjectTag)
        );
        if (h)
            return h->info;
        return objectResolver ? objectResolver(L, idx) : nullptr;
    }

    ObjectHandle& checkHandle(lua_State* L, int idx) {
        auto* h = static_cast<ObjectHandle*>(
            lua_touserdatatagged(L, idx, kObjectTag)
        );
        if (!h)
            luaL_typeerror(L, idx, "object");
        return *h;
    }

    int currentLevel(lua_State* L) {
        auto* env =
            static_cast<luau::environmentContext*>(lua_getthreaddata(L));
        return env ? static_cast<int>(env->secType) : 0;
    }

    void requireLevel(
        lua_State* L,
        luau::SecurityType required,
        const char* what,
        const char* key
    ) {
        int cur = currentLevel(L);
        if (cur < static_cast<int>(required))
            luaL_error(
                L,
                "Cannot %s '%s'. required level: %d, current level: %d. ",
                what,
                key,
                static_cast<int>(required),
                cur
            );
    }

    template <typename T>
    void pushValue(lua_State* L, const T& v) {
        if constexpr (std::is_same_v<T, std::string>)
            lua_pushlstring(L, v.data(), v.size());
        else if constexpr (std::is_same_v<T, luau::EnumItem>)
            luau::pushEnumItem(L, v);
        else if constexpr (std::is_same_v<T, ui::Vec2>)
            luau::object::pushVector2(L, v);
        else if constexpr (std::is_same_v<T, bool>)
            lua_pushboolean(L, v);
        else
            lua_pushnumber(L, static_cast<double>(v));
    }

    // [min, max + 1): 큰 정수형도 double 변환 뒤 경계가 2의 거듭제곱이라 정확
    template <typename T>
    constexpr bool integerInRange(double d) {
        return d >= static_cast<double>(std::numeric_limits<T>::min()) &&
               d < static_cast<double>(std::numeric_limits<T>::max()) + 1.0;
    }

    static_assert(integerInRange<unsigned>(0.0));
    static_assert(integerInRange<unsigned>(4294967295.0));
    static_assert(!integerInRange<unsigned>(-1.0));
    static_assert(!integerInRange<unsigned>(4294967296.0));
    static_assert(integerInRange<int>(-2147483648.0));
    static_assert(!integerInRange<int>(2147483648.0));
    static_assert(!integerInRange<long long>(9223372036854775808.0));

    template <typename T>
    T checkValue(lua_State* L, int idx) {
        if constexpr (std::is_same_v<T, std::string>) {
            std::size_t len;
            const char* s = luaL_checklstring(L, idx, &len);
            return std::string(s, len);
        } else if constexpr (std::is_same_v<T, ui::Vec2>) {
            return luau::object::checkVector2(L, idx);
        } else if constexpr (std::is_same_v<T, bool>) {
            luaL_checktype(L, idx, LUA_TBOOLEAN);
            return lua_toboolean(L, idx) != 0;
        } else {
            double d = luaL_checknumber(L, idx);

            if constexpr (std::is_integral_v<T>) {
                if (d != std::trunc(d))
                    luaL_error(L, "expected an integer, got %f", d);

                if (!integerInRange<T>(d))
                    luaL_error(L, "integer out of range: %f", d);
            }

            if constexpr (std::is_same_v<T, float>) {
                constexpr double kMax = std::numeric_limits<float>::max();
                // FLT_MAX + 반 ulp: IEEE 최근접 반올림의 오버플로 경계
                constexpr double kOverflow = kMax + 0x1p103;
                constexpr float kInf = std::numeric_limits<float>::infinity();
                double a = std::abs(d);
                if (a >= kOverflow)
                    return d < 0 ? -kInf : kInf;
                if (a > kMax)
                    return static_cast<float>(d < 0 ? -kMax : kMax);
            }

            return static_cast<T>(d);
        }
    }

    template <typename F>
    bool withProperty(
        const luau::objRegInfo& info,
        std::string_view key,
        F&& f
    ) {
        for (const luau::anyProp& any : info.properties) {
            bool found = std::visit(
                [&](const auto& p) {
                    if (p.name != key)
                        return false;
                    f(p);
                    return true;
                },
                any
            );
            if (found)
                return true;
        }
        return false;
    }

    // upvalue 1: 메서드 테이블
    int objectIndex(lua_State* L) {
        ObjectHandle& h = checkHandle(L, 1);

        std::size_t len;
        const char* k = lua_tolstring(L, 2, &len);
        if (!k)
            luaL_error(
                L, "%s: member name must be a string", h.info->name.c_str()
            );
        std::string_view key(k, len);

        bool isProp = withProperty(*h.info, key, [&](const auto& p) {
            requireLevel(L, p.readLevel, "read property", k);
            if (!p.value)
                luaL_error(L, "property '%s' is not bound", k);

            using T = std::remove_cvref_t<decltype(p.value->rawGet())>;
            pushValue<T>(L, static_cast<T>(*p.value));
        });
        if (isProp)
            return 1;

        lua_pushvalue(L, lua_upvalueindex(1));
        lua_pushlstring(L, k, len);
        lua_rawget(L, -2);
        if (lua_isnil(L, -1))
            luaL_error(
                L, "'%s' is not a valid member of %s", k, h.info->name.c_str()
            );

        return 1;
    }

    // 메서드 테이블은 이름 재조회로 구분
    int objectNewIndex(lua_State* L) {
        ObjectHandle& h = checkHandle(L, 1);

        std::size_t len;
        const char* k = lua_tolstring(L, 2, &len);
        if (!k)
            luaL_error(
                L, "%s: member name must be a string", h.info->name.c_str()
            );
        std::string_view key(k, len);

        bool isProp = withProperty(*h.info, key, [&](const auto& p) {
            if (p.readOnly)
                luaL_error(L, "property '%s' is read-only", k);
            requireLevel(L, p.writeLevel, "write property", k);
            if (!p.value)
                luaL_error(L, "property '%s' is not bound", k);

            using T = std::remove_cvref_t<decltype(p.value->rawGet())>;
            // 기대 타입은 초기값의 타입
            if constexpr (std::is_same_v<T, luau::EnumItem>)
                *p.value = luau::checkEnumItem(L, 3, p.value->rawGet().type);
            else
                *p.value = checkValue<T>(L, 3);
        });
        if (isProp)
            return 0;

        for (const luau::funcRegInfo& f : h.info->methods)
            if (f.name == key)
                luaL_error(L, "cannot assign to method '%s'", k);
        for (const luau::eventProp& ev : h.info->events)
            if (ev.name == key)
                luaL_error(L, "cannot assign to event '%s'", k);

        luaL_error(
            L, "'%s' is not a valid member of %s", k, h.info->name.c_str()
        );
        return 0;
    }

    int objectToString(lua_State* L) {
        ObjectHandle& h = checkHandle(L, 1);
        lua_pushlstring(L, h.info->name.data(), h.info->name.size());
        return 1;
    }
}

void* luau::checkObjectInstance(lua_State* L, int idx) {
    const luau::objRegInfo* info = resolveInfo(L, idx);
    if (!info)
        luaL_typeerror(L, idx, "object");
    return info->instance;
}

void* luau::checkObjectInstance(lua_State* L, int idx, const char* name) {
    const luau::objRegInfo* info = resolveInfo(L, idx);
    if (!info)
        luaL_typeerror(L, idx, "object");
    if (info->name != name)
        luaL_typeerror(L, idx, name);
    return info->instance;
}

void* luau::toObjectInstance(lua_State* L, int idx, const char* name) {
    const luau::objRegInfo* info = resolveInfo(L, idx);
    if (!info || info->name != name)
        return nullptr;
    return info->instance;
}

void luau::setObjectResolver(ObjectResolver resolver) {
    objectResolver = resolver;
}

void luau::pushObject(
    lua_State* L,
    const luau::objRegInfo& info,
    std::shared_ptr<void> keepAlive
) {
    const std::string mtName = metatableName(info);

    if (luaL_newmetatable(L, mtName.c_str())) {
        lua_newtable(L);
        for (const luau::funcRegInfo& f : info.methods) {
            lua_pushinteger(L, luau::encodeRequirement(f.reqLevel, f.cap));
            lua_pushcfunction(L, f.func, f.name.data());
            lua_pushcclosure(L, &luau::securityWrapper, f.name.data(), 2);
            lua_setfield(L, -2, f.name.data());
        }
        for (const luau::eventProp& ev : info.events) {
            if (!ev.event)
                continue;
            ev.event->pushLuau(L, ev.name, ev.connectLevel, ev.connectCap);
            lua_setfield(L, -2, ev.name.c_str());
        }
        lua_setreadonly(L, -1, true);
        lua_pushcclosure(L, objectIndex, "__index", 1);
        lua_setfield(L, -2, "__index");

        lua_pushcfunction(L, objectNewIndex, "__newindex");
        lua_setfield(L, -2, "__newindex");

        lua_pushcfunction(L, objectToString, "__tostring");
        lua_setfield(L, -2, "__tostring");

        // pushObject마다 새 userdata: 같은 객체끼리 같게
        lua_pushcfunction(
            L,
            [](lua_State* L) -> int {
                lua_pushboolean(
                    L, checkHandle(L, 1).info == checkHandle(L, 2).info
                );
                return 1;
            },
            "__eq"
        );
        lua_setfield(L, -2, "__eq");

        lua_pushlstring(L, info.name.data(), info.name.size());
        lua_setfield(L, -2, "__type");

        lua_pushstring(L, "The metatable is locked");
        lua_setfield(L, -2, "__metatable");

        lua_setreadonly(L, -1, true);
    }

    lua_setuserdatadtor(L, kObjectTag, destroyObjectHandle);
    std::construct_at(
        static_cast<ObjectHandle*>(
            lua_newuserdatatagged(L, sizeof(ObjectHandle), kObjectTag)
        ),
        ObjectHandle{&info, std::move(keepAlive)}
    );

    lua_pushvalue(L, -2);
    lua_setmetatable(L, -2);
    lua_remove(L, -2);
}

void luau::forgetObject(lua_State* L, const luau::objRegInfo& info) {
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, metatableName(info).c_str());
}

void luau::registerObject(lua_State* L, const luau::objRegInfo& info) {
    luau::markMutableGlobal(info.name);

    luau::pushObject(L, info);
    lua_setglobal(L, info.name.c_str());
}
