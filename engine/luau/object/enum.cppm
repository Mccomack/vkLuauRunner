module;
#include <cassert>
#include <lua.h>
#include <lualib.h>

#define WINDOW_MODES X(Windowed) X(Fullscreen) X(Borderless)
#define MENU_BAR_KINDS X(Native) X(Virtual) X(None)
#define THEMES X(Light) X(Dark) X(Unknown)
#define POWER_STATES X(OnBattery) X(NoBattery) X(Charging) X(Charged) X(Unknown)
#define MESSAGE_KINDS X(Info) X(Warning) X(Error)

// 순서는 C++ 열거자 값 순서. 이름 표가 Enum 항목의 단일 출처
#define ENUM_TYPES                                                      \
    X(Key, input::keyboard, input::keyNames)                            \
    X(MouseButton, input::mouseButton, input::mouseButtonNames)         \
    X(WindowMode, luau::object::WindowMode, kWindowModeNames)           \
    X(MenuBarKind, luau::object::MenuBarKind, kMenuBarKindNames)        \
    X(Theme, luau::object::Theme, kThemeNames)                          \
    X(OS, os::OS, os::OSname)                                           \
    X(PowerState, luau::object::PowerState, kPowerStateNames)           \
    X(GamepadButton, input::gamepadButton, input::gamepadButtonNames)   \
    X(GamepadAxis, input::gamepadAxis, input::gamepadAxisNames)         \
    X(GamepadType, input::gamepadType, input::gamepadTypeNames)         \
    X(TextXAlignment, ui::AlignX, kAlignXNames)                         \
    X(TextYAlignment, ui::AlignY, kAlignYNames)                         \
    X(FillDirection, ui::FillDirection, kFillDirectionNames)            \
    X(SortOrder, ui::SortOrder, kSortOrderNames)                        \
    X(MessageKind, luau::object::MessageDialogKind, kMessageKindNames)  \
    X(FsError, fsio::Error, fsio::kErrorNames)                          \
    X(FsKind, fsio::Kind, fsio::kKindNames)

export module luau:object._enum;
import fsio;
import input;
import osinfo;
import ui;

import std;

export namespace luau::object {
#define X(name) name,
    enum class WindowMode { WINDOW_MODES };
    enum class MenuBarKind { MENU_BAR_KINDS };
    enum class Theme { THEMES };
    enum class PowerState { POWER_STATES };
    enum class MessageDialogKind { MESSAGE_KINDS };
#undef X
}

namespace {
#define X(name) #name,
    constexpr std::string_view kWindowModeNames[] = {WINDOW_MODES};
    constexpr std::string_view kMenuBarKindNames[] = {MENU_BAR_KINDS};
    constexpr std::string_view kThemeNames[] = {THEMES};
    constexpr std::string_view kPowerStateNames[] = {POWER_STATES};
    constexpr std::string_view kMessageKindNames[] = {MESSAGE_KINDS};
#undef X

    // ui 열거자 순서와 같아야 함
    constexpr std::string_view kAlignXNames[] = {"Left", "Center", "Right"};
    constexpr std::string_view kAlignYNames[] = {"Top", "Center", "Bottom"};
    constexpr std::string_view kFillDirectionNames[] = {"Horizontal", "Vertical"};
    constexpr std::string_view kSortOrderNames[] = {"LayoutOrder", "Custom"};

    static_assert(static_cast<int>(ui::AlignX::Right) == 2);
    static_assert(static_cast<int>(ui::AlignY::Bottom) == 2);
    static_assert(static_cast<int>(ui::FillDirection::Vertical) == 1);
    static_assert(static_cast<int>(ui::SortOrder::Custom) == 1);
}

export namespace luau {
#define X(name, cpp, names) name,
    enum class EnumType : std::uint8_t { ENUM_TYPES Count };
#undef X

    struct EnumItem {
        EnumType type = EnumType::Count;
        int value = 0;

        bool operator==(const EnumItem&) const = default;
    };

    template <typename E>
    struct EnumTraits;
}

namespace luau {
#define X(name, cpp, names)                                \
    template <>                                            \
    struct EnumTraits<cpp> {                               \
        static constexpr EnumType type = EnumType::name;   \
    };
    ENUM_TYPES
#undef X
}

export namespace luau {
    template <typename E>
    concept MappedEnum = requires { EnumTraits<E>::type; };

    std::string_view enumTypeName(EnumType type);
    std::span<const std::string_view> enumItemNames(EnumType type);
    std::string_view enumItemName(EnumItem item);

    template <MappedEnum E>
    constexpr EnumItem toEnumItem(E e) {
        if !consteval {
            assert(
                static_cast<std::size_t>(e) <
                enumItemNames(EnumTraits<E>::type).size()
            );
        }
        return {EnumTraits<E>::type, static_cast<int>(e)};
    }

    template <MappedEnum E>
    constexpr E fromEnumItem(EnumItem item) {
        return static_cast<E>(item.value);
    }

    // State마다 항목 하나씩 캐시: 같은 항목은 같은 userdata
    void pushEnumItem(lua_State* L, EnumItem item);

    template <MappedEnum E>
    void pushEnum(lua_State* L, E e) {
        pushEnumItem(L, toEnumItem(e));
    }

    // 다른 타입의 항목, 문자열이면 인자 오류
    EnumItem checkEnumItem(lua_State* L, int idx, EnumType expected);

    template <MappedEnum E>
    E checkEnum(lua_State* L, int idx) {
        return fromEnumItem<E>(checkEnumItem(L, idx, EnumTraits<E>::type));
    }

    // 전역 Enum. 읽기 전용 userdata
    void registerEnum(lua_State* L);
}

namespace {
    constexpr int kEnumItemTag = 100;
    constexpr int kEnumTypeTag = 101;
    constexpr int kEnumsTag = 102;

    constexpr const char* kItemsKey = "__vkluau_enum_items";
    constexpr const char* kTypesKey = "__vkluau_enum_types";

    constexpr std::size_t kTypeCount =
        static_cast<std::size_t>(luau::EnumType::Count);

    struct EnumInfo {
        std::string_view name;
        std::span<const std::string_view> items;
    };

    const std::array<EnumInfo, kTypeCount>& enumInfos() {
#define X(name, cpp, names) EnumInfo{#name, names},
        static const std::array<EnumInfo, kTypeCount> infos{ENUM_TYPES};
#undef X
        return infos;
    }

    const EnumInfo& infoOf(luau::EnumType type) {
        return enumInfos()[static_cast<std::size_t>(type)];
    }

    int fmtLen(std::string_view s) {
        return static_cast<int>(s.size());
    }

    // 스택 맨 위에 레지스트리 표 key. 없으면 만듦
    void pushRegistryTable(lua_State* L, const char* key) {
        lua_getfield(L, LUA_REGISTRYINDEX, key);
        if (lua_istable(L, -1))
            return;
        lua_pop(L, 1);
        lua_createtable(L, static_cast<int>(kTypeCount), 0);
        lua_pushvalue(L, -1);
        lua_setfield(L, LUA_REGISTRYINDEX, key);
    }

    void pushItemMetatable(lua_State* L);

    // [값 + 1]과 [이름] 모두 항목
    void pushTypeItems(lua_State* L, luau::EnumType type) {
        luaL_checkstack(L, 6, "Enum");
        pushRegistryTable(L, kItemsKey);
        const int slot = static_cast<int>(type) + 1;
        lua_rawgeti(L, -1, slot);
        if (lua_istable(L, -1)) {
            lua_remove(L, -2);
            return;
        }
        lua_pop(L, 1);

        const EnumInfo& info = infoOf(type);
        const int n = static_cast<int>(info.items.size());
        lua_createtable(L, n, n);
        for (int v = 0; v < n; ++v) {
            auto* item = static_cast<luau::EnumItem*>(lua_newuserdatatagged(
                L, sizeof(luau::EnumItem), kEnumItemTag
            ));
            *item = luau::EnumItem{type, v};
            pushItemMetatable(L);
            lua_setmetatable(L, -2);

            std::string_view name = info.items[v];
            lua_pushlstring(L, name.data(), name.size());
            lua_pushvalue(L, -2);
            lua_rawset(L, -4);
            lua_rawseti(L, -2, v + 1);
        }
        lua_pushvalue(L, -1);
        lua_rawseti(L, -3, slot);
        lua_remove(L, -2);
    }

    luau::EnumType checkType(lua_State* L, int idx) {
        auto* t = static_cast<luau::EnumType*>(
            lua_touserdatatagged(L, idx, kEnumTypeTag)
        );
        if (!t)
            luaL_typeerror(L, idx, "Enum");
        return *t;
    }

    luau::EnumItem& checkItem(lua_State* L, int idx) {
        auto* item = static_cast<luau::EnumItem*>(
            lua_touserdatatagged(L, idx, kEnumItemTag)
        );
        if (!item)
            luaL_typeerror(L, idx, "EnumItem");
        return *item;
    }

    std::string_view checkKey(lua_State* L, const char* owner) {
        std::size_t len;
        const char* k = lua_tolstring(L, 2, &len);
        if (!k)
            luaL_error(L, "%s: member name must be a string", owner);
        return {k, len};
    }

    void lockMetatable(lua_State* L, const char* typeName) {
        lua_pushstring(L, typeName);
        lua_setfield(L, -2, "__type");
        lua_pushstring(L, "The metatable is locked");
        lua_setfield(L, -2, "__metatable");
        lua_setreadonly(L, -1, true);
    }

    void setReadOnlyNewIndex(lua_State* L, lua_CFunction f) {
        lua_pushcfunction(L, f, "__newindex");
        lua_setfield(L, -2, "__newindex");
    }

    void pushTypeObject(lua_State* L, luau::EnumType type);

    int itemIndex(lua_State* L) {
        luau::EnumItem item = checkItem(L, 1);
        std::string_view key = checkKey(L, "EnumItem");

        if (key == "Name") {
            std::string_view name = luau::enumItemName(item);
            lua_pushlstring(L, name.data(), name.size());
        } else if (key == "Value") {
            lua_pushinteger(L, item.value);
        } else if (key == "EnumType") {
            pushTypeObject(L, item.type);
        } else {
            luaL_error(
                L,
                "'%.*s' is not a valid member of EnumItem",
                fmtLen(key),
                key.data()
            );
        }
        return 1;
    }

    int itemToString(lua_State* L) {
        luau::EnumItem item = checkItem(L, 1);
        std::string_view type = luau::enumTypeName(item.type);
        std::string_view name = luau::enumItemName(item);
        lua_pushfstring(
            L,
            "Enum.%.*s.%.*s",
            fmtLen(type),
            type.data(),
            fmtLen(name),
            name.data()
        );
        return 1;
    }

    void pushItemMetatable(lua_State* L) {
        if (!luaL_newmetatable(L, "luau.EnumItem"))
            return;

        lua_pushcfunction(L, itemIndex, "__index");
        lua_setfield(L, -2, "__index");
        setReadOnlyNewIndex(L, [](lua_State* L) -> int {
            luaL_error(L, "EnumItem is read-only");
            return 0;
        });
        lua_pushcfunction(L, itemToString, "__tostring");
        lua_setfield(L, -2, "__tostring");
        lockMetatable(L, "EnumItem");
    }

    int typeGetEnumItems(lua_State* L) {
        luau::EnumType type = checkType(L, 1);
        const int n = static_cast<int>(infoOf(type).items.size());

        pushTypeItems(L, type);
        lua_createtable(L, n, 0);
        for (int v = 1; v <= n; ++v) {
            lua_rawgeti(L, -2, v);
            lua_rawseti(L, -2, v);
        }
        return 1;
    }

    int typeIndex(lua_State* L) {
        luau::EnumType type = checkType(L, 1);
        std::string_view key = checkKey(L, "Enum");

        if (key == "GetEnumItems") {
            lua_pushcfunction(L, typeGetEnumItems, "GetEnumItems");
            return 1;
        }

        pushTypeItems(L, type);
        lua_pushvalue(L, 2);
        lua_rawget(L, -2);
        if (!lua_isuserdata(L, -1)) {
            std::string_view name = luau::enumTypeName(type);
            luaL_error(
                L,
                "'%.*s' is not a valid member of Enum.%.*s",
                fmtLen(key),
                key.data(),
                fmtLen(name),
                name.data()
            );
        }
        return 1;
    }

    int typeToString(lua_State* L) {
        std::string_view name = luau::enumTypeName(checkType(L, 1));
        lua_pushlstring(L, name.data(), name.size());
        return 1;
    }

    void pushTypeObject(lua_State* L, luau::EnumType type) {
        luaL_checkstack(L, 4, "Enum");
        pushRegistryTable(L, kTypesKey);
        const int slot = static_cast<int>(type) + 1;
        lua_rawgeti(L, -1, slot);
        if (!lua_isnil(L, -1)) {
            lua_remove(L, -2);
            return;
        }
        lua_pop(L, 1);

        auto* t = static_cast<luau::EnumType*>(
            lua_newuserdatatagged(L, sizeof(luau::EnumType), kEnumTypeTag)
        );
        *t = type;

        if (luaL_newmetatable(L, "luau.EnumType")) {
            lua_pushcfunction(L, typeIndex, "__index");
            lua_setfield(L, -2, "__index");
            setReadOnlyNewIndex(L, [](lua_State* L) -> int {
                luaL_error(L, "Enum is read-only");
                return 0;
            });
            lua_pushcfunction(L, typeToString, "__tostring");
            lua_setfield(L, -2, "__tostring");
            lockMetatable(L, "Enum");
        }
        lua_setmetatable(L, -2);

        lua_pushvalue(L, -1);
        lua_rawseti(L, -3, slot);
        lua_remove(L, -2);
    }

    int enumsIndex(lua_State* L) {
        std::string_view key = checkKey(L, "Enum");
        for (std::size_t t = 0; t < kTypeCount; ++t) {
            if (enumInfos()[t].name == key) {
                pushTypeObject(L, static_cast<luau::EnumType>(t));
                return 1;
            }
        }
        luaL_error(
            L, "'%.*s' is not a valid member of Enum", fmtLen(key), key.data()
        );
        return 0;
    }
}

std::string_view luau::enumTypeName(EnumType type) {
    return infoOf(type).name;
}

std::span<const std::string_view> luau::enumItemNames(EnumType type) {
    return infoOf(type).items;
}

std::string_view luau::enumItemName(EnumItem item) {
    return infoOf(item.type).items[static_cast<std::size_t>(item.value)];
}

void luau::pushEnumItem(lua_State* L, EnumItem item) {
    const EnumInfo& info = infoOf(item.type);
    const int n = static_cast<int>(info.items.size());
    if (item.value < 0 || item.value >= n) {
        auto unknown = std::ranges::find(info.items, "Unknown");
        if (unknown != info.items.end())
            item.value = static_cast<int>(unknown - info.items.begin());
    }
    if (item.value < 0 || item.value >= n)
        luaL_error(
            L,
            "invalid Enum.%.*s value %d",
            fmtLen(info.name),
            info.name.data(),
            item.value
        );

    pushTypeItems(L, item.type);
    lua_rawgeti(L, -1, item.value + 1);
    lua_remove(L, -2);
}

luau::EnumItem luau::checkEnumItem(lua_State* L, int idx, EnumType expected) {
    auto* item = static_cast<EnumItem*>(
        lua_touserdatatagged(L, idx, kEnumItemTag)
    );
    if (item && item->type == expected)
        return *item;

    std::string_view want = enumTypeName(expected);
    if (item) {
        std::string_view type = enumTypeName(item->type);
        std::string_view name = enumItemName(*item);
        lua_pushfstring(
            L,
            "Enum.%.*s expected, got Enum.%.*s.%.*s",
            fmtLen(want),
            want.data(),
            fmtLen(type),
            type.data(),
            fmtLen(name),
            name.data()
        );
    } else {
        lua_pushfstring(
            L,
            "Enum.%.*s expected, got %s",
            fmtLen(want),
            want.data(),
            luaL_typename(L, idx)
        );
    }
    luaL_argerror(L, idx, lua_tostring(L, -1));
    std::unreachable();
}

void luau::registerEnum(lua_State* L) {
    lua_newuserdatatagged(L, 0, kEnumsTag);

    if (luaL_newmetatable(L, "luau.Enums")) {
        lua_pushcfunction(L, enumsIndex, "__index");
        lua_setfield(L, -2, "__index");
        setReadOnlyNewIndex(L, [](lua_State* L) -> int {
            luaL_error(L, "Enum is read-only");
            return 0;
        });
        lua_pushcfunction(
            L,
            [](lua_State* L) -> int {
                lua_pushstring(L, "Enum");
                return 1;
            },
            "__tostring"
        );
        lua_setfield(L, -2, "__tostring");
        lockMetatable(L, "Enums");
    }
    lua_setmetatable(L, -2);

    lua_setglobal(L, "Enum");
}
