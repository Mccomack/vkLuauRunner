module;
#include <lua.h>

export module luau:library;
export import :library.test;
export import :library.test.luau;
export import :library.task;
export import :library.platform;
export import :library.process;
export import :library.ipc;
export import :library.net;
export import :library.fs;
export import :library.path;
export import :library.wait;
export import :library.value;
export import :library.worker;
import :common;

import std;

export namespace luau::library {
    constexpr std::array kDefaultLibraries{
        &luau::library::kTestLibrary,
        &luau::library::kTaskLibrary
    };

    void registerDefaultLibraries(lua_State* L);
}

void luau::library::registerDefaultLibraries(lua_State* L) {
    for (const luau::libRegInfo* libInfo : kDefaultLibraries)
        luau::registerLibrary(L, *libInfo);

    luau::registerEnum(L);
    luau::library::registerPlatform(L, ::os::os);
    luau::library::registerProcess(L);
    luau::ipc::registerIpc(L);
    luau::library::registerNet(L);
    luau::library::registerFs(L);
    luau::library::registerPath(L);
    luau::worker::registerWorker(L);
}
