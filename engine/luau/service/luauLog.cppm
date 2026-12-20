module;
#include <lua.h>

export module luau:service.luauLog;
import :common;
import :object.registry;
import :global.print;
import logger;

import std;

export namespace luau::service {
    const objRegInfo& logInfo();
}

namespace {
    std::string message(lua_State* L) {
        luau::checkObjectInstance(L, 1, "Log");
        return luau::global::joinArgs(L, 2);
    }

    int lDebug(lua_State* L) {
        Logger::Debug(message(L));
        return 0;
    }

    int lInfo(lua_State* L) {
        Logger::Log(message(L));
        return 0;
    }

    int lWarn(lua_State* L) {
        Logger::Log(message(L), "Warn");
        return 0;
    }

    int lError(lua_State* L) {
        Logger::Log(message(L), "Error");
        return 0;
    }
}

const luau::objRegInfo& luau::service::logInfo() {
    static const objRegInfo info{
        .name = "Log",
        .methods = {
            funcRegInfo{"Debug", lDebug},
            funcRegInfo{"Info", lInfo},
            funcRegInfo{"Warn", lWarn},
            funcRegInfo{"Error", lError},
        },
    };
    return info;
}
