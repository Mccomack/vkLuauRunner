module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.luauValues;
import :common;
import ui;

import std;

export namespace luau::object {
    // UDim, UDim2, Vector2, Color3 전역. 값은 불변 userdata
    void registerValueTypes(lua_State* L);

    void pushUDim(lua_State* L, const ui::UDim& v);
    void pushUDim2(lua_State* L, const ui::UDim2& v);
    void pushVector2(lua_State* L, const ui::Vec2& v);
    void pushColor3(lua_State* L, const ui::Color& v);

    ui::UDim checkUDim(lua_State* L, int idx);
    ui::UDim2 checkUDim2(lua_State* L, int idx);
    ui::Vec2 checkVector2(lua_State* L, int idx);
    ui::Color checkColor3(lua_State* L, int idx);
}

namespace {
    template <typename T>
    struct Traits;

    template <>
    struct Traits<ui::UDim> {
        static constexpr int kTag = 95;
        static constexpr const char* kName = "UDim";
    };
    template <>
    struct Traits<ui::UDim2> {
        static constexpr int kTag = 96;
        static constexpr const char* kName = "UDim2";
    };
    template <>
    struct Traits<ui::Vec2> {
        static constexpr int kTag = 97;
        static constexpr const char* kName = "Vector2";
    };
    template <>
    struct Traits<ui::Color> {
        static constexpr int kTag = 98;
        static constexpr const char* kName = "Color3";
    };

    template <typename T>
    const T* toValue(lua_State* L, int idx) {
        return static_cast<const T*>(
            lua_touserdatatagged(L, idx, Traits<T>::kTag)
        );
    }

    template <typename T>
    T checkValue(lua_State* L, int idx) {
        const T* v = toValue<T>(L, idx);
        if (!v)
            luaL_typeerror(L, idx, Traits<T>::kName);
        return *v;
    }

    float checkFloat(lua_State* L, int idx) {
        return static_cast<float>(luaL_checknumber(L, idx));
    }

    float optFloat(lua_State* L, int idx) {
        return static_cast<float>(luaL_optnumber(L, idx, 0.0));
    }

    std::string_view checkKey(lua_State* L, const char* type) {
        std::size_t len;
        const char* k = lua_tolstring(L, 2, &len);
        if (!k)
            luaL_error(L, "%s: member name must be a string", type);
        return {k, len};
    }

    [[noreturn]] void badMember(
        lua_State* L,
        std::string_view key,
        const char* type
    ) {
        std::string k(key);
        luaL_error(L, "'%s' is not a valid member of %s", k.c_str(), type);
        std::unreachable();
    }

    void pushString(lua_State* L, const std::string& s) {
        lua_pushlstring(L, s.data(), s.size());
    }

    template <typename T>
    void pushValue(lua_State* L, const T& v);

    template <typename T>
    int valueIndex(lua_State* L);

    template <>
    int valueIndex<ui::UDim>(lua_State* L) {
        ui::UDim v = checkValue<ui::UDim>(L, 1);
        std::string_view k = checkKey(L, "UDim");
        if (k == "Scale")
            lua_pushnumber(L, v.scale);
        else if (k == "Offset")
            lua_pushnumber(L, v.offset);
        else
            badMember(L, k, "UDim");
        return 1;
    }

    template <>
    int valueIndex<ui::UDim2>(lua_State* L) {
        ui::UDim2 v = checkValue<ui::UDim2>(L, 1);
        std::string_view k = checkKey(L, "UDim2");
        if (k == "X" || k == "Width")
            pushValue(L, v.x);
        else if (k == "Y" || k == "Height")
            pushValue(L, v.y);
        else
            badMember(L, k, "UDim2");
        return 1;
    }

    template <>
    int valueIndex<ui::Vec2>(lua_State* L) {
        ui::Vec2 v = checkValue<ui::Vec2>(L, 1);
        std::string_view k = checkKey(L, "Vector2");
        if (k == "X")
            lua_pushnumber(L, v.x);
        else if (k == "Y")
            lua_pushnumber(L, v.y);
        else if (k == "Magnitude")
            lua_pushnumber(L, std::hypot(v.x, v.y));
        else
            badMember(L, k, "Vector2");
        return 1;
    }

    int colorLerp(lua_State* L) {
        ui::Color a = checkValue<ui::Color>(L, 1);
        ui::Color b = checkValue<ui::Color>(L, 2);
        float t = checkFloat(L, 3);
        pushValue(
            L,
            ui::Color{
                a.r + (b.r - a.r) * t,
                a.g + (b.g - a.g) * t,
                a.b + (b.b - a.b) * t,
            }
        );
        return 1;
    }

    template <>
    int valueIndex<ui::Color>(lua_State* L) {
        ui::Color v = checkValue<ui::Color>(L, 1);
        std::string_view k = checkKey(L, "Color3");
        if (k == "R")
            lua_pushnumber(L, v.r);
        else if (k == "G")
            lua_pushnumber(L, v.g);
        else if (k == "B")
            lua_pushnumber(L, v.b);
        else if (k == "Lerp")
            lua_pushcfunction(L, colorLerp, "Lerp");
        else
            badMember(L, k, "Color3");
        return 1;
    }

    std::string describe(const ui::UDim& v) {
        return std::format("{}, {}", v.scale, v.offset);
    }
    std::string describe(const ui::UDim2& v) {
        return std::format("{{{}}}, {{{}}}", describe(v.x), describe(v.y));
    }
    std::string describe(const ui::Vec2& v) {
        return std::format("{}, {}", v.x, v.y);
    }
    std::string describe(const ui::Color& v) {
        return std::format("{}, {}, {}", v.r, v.g, v.b);
    }

    ui::UDim add(ui::UDim a, ui::UDim b, float sign) {
        return {a.scale + sign * b.scale, a.offset + sign * b.offset};
    }
    ui::UDim2 add(ui::UDim2 a, ui::UDim2 b, float sign) {
        return {add(a.x, b.x, sign), add(a.y, b.y, sign)};
    }
    ui::Vec2 add(ui::Vec2 a, ui::Vec2 b, float sign) {
        return {a.x + sign * b.x, a.y + sign * b.y};
    }

    template <typename T>
    int valueAdd(lua_State* L) {
        pushValue(L, add(checkValue<T>(L, 1), checkValue<T>(L, 2), 1.0f));
        return 1;
    }

    template <typename T>
    int valueSub(lua_State* L) {
        pushValue(L, add(checkValue<T>(L, 1), checkValue<T>(L, 2), -1.0f));
        return 1;
    }

    // 숫자는 양쪽 성분에 같이
    ui::Vec2 checkVecOrNumber(lua_State* L, int idx) {
        if (lua_isnumber(L, idx)) {
            float n = static_cast<float>(lua_tonumber(L, idx));
            return {n, n};
        }
        return checkValue<ui::Vec2>(L, idx);
    }

    int vecMul(lua_State* L) {
        ui::Vec2 a = checkVecOrNumber(L, 1);
        ui::Vec2 b = checkVecOrNumber(L, 2);
        pushValue(L, ui::Vec2{a.x * b.x, a.y * b.y});
        return 1;
    }

    int vecDiv(lua_State* L) {
        ui::Vec2 a = checkVecOrNumber(L, 1);
        ui::Vec2 b = checkVecOrNumber(L, 2);
        pushValue(L, ui::Vec2{a.x / b.x, a.y / b.y});
        return 1;
    }

    int vecUnm(lua_State* L) {
        ui::Vec2 a = checkValue<ui::Vec2>(L, 1);
        pushValue(L, ui::Vec2{-a.x, -a.y});
        return 1;
    }

    template <typename T>
    int valueEq(lua_State* L) {
        const T* a = toValue<T>(L, 1);
        const T* b = toValue<T>(L, 2);
        lua_pushboolean(L, a && b && *a == *b);
        return 1;
    }

    template <typename T>
    int valueToString(lua_State* L) {
        pushString(L, describe(checkValue<T>(L, 1)));
        return 1;
    }

    template <typename T>
    void pushMeta(lua_State* L) {
        const std::string name = std::string("luau.") + Traits<T>::kName;
        if (!luaL_newmetatable(L, name.c_str()))
            return;

        lua_pushcfunction(L, valueIndex<T>, "__index");
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(
            L,
            [](lua_State* L) -> int {
                luaL_error(L, "%s is read-only", Traits<T>::kName);
                return 0;
            },
            "__newindex"
        );
        lua_setfield(L, -2, "__newindex");
        lua_pushcfunction(L, valueEq<T>, "__eq");
        lua_setfield(L, -2, "__eq");
        lua_pushcfunction(L, valueToString<T>, "__tostring");
        lua_setfield(L, -2, "__tostring");

        if constexpr (!std::is_same_v<T, ui::Color>) {
            lua_pushcfunction(L, valueAdd<T>, "__add");
            lua_setfield(L, -2, "__add");
            lua_pushcfunction(L, valueSub<T>, "__sub");
            lua_setfield(L, -2, "__sub");
        }
        if constexpr (std::is_same_v<T, ui::Vec2>) {
            lua_pushcfunction(L, vecMul, "__mul");
            lua_setfield(L, -2, "__mul");
            lua_pushcfunction(L, vecDiv, "__div");
            lua_setfield(L, -2, "__div");
            lua_pushcfunction(L, vecUnm, "__unm");
            lua_setfield(L, -2, "__unm");
        }

        lua_pushstring(L, Traits<T>::kName);
        lua_setfield(L, -2, "__type");
        lua_pushstring(L, "The metatable is locked");
        lua_setfield(L, -2, "__metatable");
        lua_setreadonly(L, -1, true);
    }

    template <typename T>
    void pushValue(lua_State* L, const T& v) {
        std::construct_at(
            static_cast<T*>(
                lua_newuserdatatagged(L, sizeof(T), Traits<T>::kTag)
            ),
            v
        );
        pushMeta<T>(L);
        lua_setmetatable(L, -2);
    }

    int udimNew(lua_State* L) {
        pushValue(L, ui::UDim{optFloat(L, 1), optFloat(L, 2)});
        return 1;
    }

    int udim2New(lua_State* L) {
        if (toValue<ui::UDim>(L, 1)) {
            pushValue(
                L,
                ui::UDim2{
                    checkValue<ui::UDim>(L, 1), checkValue<ui::UDim>(L, 2)
                }
            );
            return 1;
        }
        pushValue(
            L,
            ui::UDim2{
                {optFloat(L, 1), optFloat(L, 2)},
                {optFloat(L, 3), optFloat(L, 4)},
            }
        );
        return 1;
    }

    int udim2FromScale(lua_State* L) {
        pushValue(L, ui::UDim2{{optFloat(L, 1), 0.0f}, {optFloat(L, 2), 0.0f}});
        return 1;
    }

    int udim2FromOffset(lua_State* L) {
        pushValue(L, ui::UDim2{{0.0f, optFloat(L, 1)}, {0.0f, optFloat(L, 2)}});
        return 1;
    }

    int vector2New(lua_State* L) {
        pushValue(L, ui::Vec2{optFloat(L, 1), optFloat(L, 2)});
        return 1;
    }

    int color3New(lua_State* L) {
        pushValue(L, ui::Color{optFloat(L, 1), optFloat(L, 2), optFloat(L, 3)});
        return 1;
    }

    int color3FromRGB(lua_State* L) {
        pushValue(
            L,
            ui::Color{
                optFloat(L, 1) / 255.0f,
                optFloat(L, 2) / 255.0f,
                optFloat(L, 3) / 255.0f,
            }
        );
        return 1;
    }

    int color3FromHSV(lua_State* L) {
        float h = checkFloat(L, 1);
        float s = checkFloat(L, 2);
        float v = checkFloat(L, 3);

        h = std::fmod(h, 1.0f);
        if (h < 0.0f)
            h += 1.0f;
        float scaled = h * 6.0f;
        int sector = static_cast<int>(std::floor(scaled)) % 6;
        float f = scaled - std::floor(scaled);
        float p = v * (1.0f - s);
        float q = v * (1.0f - f * s);
        float t = v * (1.0f - (1.0f - f) * s);

        ui::Color c;
        switch (sector) {
            case 0:
                c = {v, t, p};
                break;
            case 1:
                c = {q, v, p};
                break;
            case 2:
                c = {p, v, t};
                break;
            case 3:
                c = {p, q, v};
                break;
            case 4:
                c = {t, p, v};
                break;
            default:
                c = {v, p, q};
                break;
        }
        pushValue(L, c);
        return 1;
    }

    int color3FromHex(lua_State* L) {
        std::size_t len;
        const char* raw = luaL_checklstring(L, 1, &len);
        std::string_view hex(raw, len);
        if (hex.starts_with('#'))
            hex.remove_prefix(1);

        auto digit = [](char ch) -> int {
            if (ch >= '0' && ch <= '9')
                return ch - '0';
            if (ch >= 'a' && ch <= 'f')
                return ch - 'a' + 10;
            if (ch >= 'A' && ch <= 'F')
                return ch - 'A' + 10;
            return -1;
        };

        std::array<int, 3> rgb{};
        bool ok = hex.size() == 6 || hex.size() == 3;
        for (std::size_t i = 0; ok && i < 3; i++) {
            int hi, lo;
            if (hex.size() == 6) {
                hi = digit(hex[i * 2]);
                lo = digit(hex[i * 2 + 1]);
            } else {
                hi = lo = digit(hex[i]);
            }
            ok = hi >= 0 && lo >= 0;
            rgb[i] = hi * 16 + lo;
        }
        if (!ok)
            luaL_error(L, "Color3.fromHex: invalid hex color");

        pushValue(
            L, ui::Color{rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f}
        );
        return 1;
    }

    constexpr luau::SecurityType kAny = luau::SecurityType::eNone;

    constexpr luau::funcRegInfo kUDim[] = {{"new", kAny, udimNew}};
    constexpr luau::funcRegInfo kUDim2[] = {
        {"new", kAny, udim2New},
        {"fromScale", kAny, udim2FromScale},
        {"fromOffset", kAny, udim2FromOffset},
    };
    constexpr luau::funcRegInfo kVector2[] = {{"new", kAny, vector2New}};
    constexpr luau::funcRegInfo kColor3[] = {
        {"new", kAny, color3New},
        {"fromRGB", kAny, color3FromRGB},
        {"fromHSV", kAny, color3FromHSV},
        {"fromHex", kAny, color3FromHex},
    };
}

void luau::object::registerValueTypes(lua_State* L) {
    luau::registerLibrary(L, libRegInfo{"UDim", kUDim});
    luau::registerLibrary(L, libRegInfo{"UDim2", kUDim2});
    luau::registerLibrary(L, libRegInfo{"Vector2", kVector2});
    luau::registerLibrary(L, libRegInfo{"Color3", kColor3});
}

void luau::object::pushUDim(lua_State* L, const ui::UDim& v) {
    pushValue(L, v);
}
void luau::object::pushUDim2(lua_State* L, const ui::UDim2& v) {
    pushValue(L, v);
}
void luau::object::pushVector2(lua_State* L, const ui::Vec2& v) {
    pushValue(L, v);
}
void luau::object::pushColor3(lua_State* L, const ui::Color& v) {
    pushValue(L, v);
}

ui::UDim luau::object::checkUDim(lua_State* L, int idx) {
    return checkValue<ui::UDim>(L, idx);
}
ui::UDim2 luau::object::checkUDim2(lua_State* L, int idx) {
    return checkValue<ui::UDim2>(L, idx);
}
ui::Vec2 luau::object::checkVector2(lua_State* L, int idx) {
    return checkValue<ui::Vec2>(L, idx);
}
ui::Color luau::object::checkColor3(lua_State* L, int idx) {
    return checkValue<ui::Color>(L, idx);
}
