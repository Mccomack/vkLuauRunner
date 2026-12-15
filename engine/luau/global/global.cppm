module;
#include <lua.h>

export module luau:global;
export import :global.testadd;
export import :global.print;
export import :global.testsecurity;
export import :global.permission;
export import :global.require;
import :common;

export namespace luau::global {
    constexpr luau::funcRegInfo kDefaultFunctions[] = {
        {.name = "print", .func = luau::global::lprint},
        {.name = "warn", .func = luau::global::lwarn},
        {.name = "printError", .func = luau::global::lprintError},
        {.name = "hasPermission", .func = luau::global::lhasPermission},
        {.name = "add", .func = luau::global::laddTest},
        {.name = "security",
        .cap = luau::kDefaultCapabilities,
        .func = luau::global::lsecurity},
        {.name = "require",
        .cap = luau::Capability::eRequire,
        .func = luau::global::lrequire}
    };

    constexpr void registerDefaultFunctions(lua_State* L);
}

constexpr void luau::global::registerDefaultFunctions(lua_State* L) {
    for (luau::funcRegInfo funcRegInfo : kDefaultFunctions)
        luau::registerFunction(L, funcRegInfo.name, funcRegInfo.func, funcRegInfo.cap);
}
