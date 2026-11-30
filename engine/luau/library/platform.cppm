module;
#include <lua.h>

export module luau:library.platform;
import osinfo;

import std;

export namespace luau::library {
    // 전역 읽기 전용 테이블 Platform. OS는 "Windows", "macOS", "Linux",
    // "Unknown" 중 하나. 값이 바뀔 일이 없는 상수라 import 최적화와 무관
    void registerPlatform(lua_State* L, std::string_view osName);
}

void luau::library::registerPlatform(lua_State* L, std::string_view osName) {
    lua_newtable(L);

    lua_pushlstring(L, osName.data(), osName.size());
    lua_setfield(L, -2, "OS");

    lua_setreadonly(L, -1, true);
    lua_setglobal(L, "Platform");
}
