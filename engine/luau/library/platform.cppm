module;
#include <lua.h>

export module luau:library.platform;
import :object._enum;
import osinfo;

import std;

export namespace luau::library {
    // 전역 읽기 전용 테이블 Platform. 값이 바뀔 일이 없는 상수라 import 최적화와 무관
    void registerPlatform(lua_State* L, os::OS os);
}

void luau::library::registerPlatform(lua_State* L, os::OS os) {
    lua_newtable(L);

    luau::pushEnum(L, os);
    lua_setfield(L, -2, "OS");

    lua_setreadonly(L, -1, true);
    lua_setglobal(L, "Platform");
}
