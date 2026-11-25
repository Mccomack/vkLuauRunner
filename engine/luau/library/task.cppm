module;
#include <lua.h>
#include <lualib.h>

export module luau:library.task;
import :common;
import :taskScheduler;
import logger;

import std;

namespace luau::library {
    // 스레드를 이어서 실행한다. 오류는 앱을 죽이지 않고 로그로 남긴다
    void task_resume(lua_State* th, int nargs) {
        int status = lua_resume(th, nullptr, nargs);
        if (status == LUA_OK || status == LUA_YIELD || status == LUA_BREAK)
            return;

        const char* msg = lua_tostring(th, -1);
        std::string err = msg ? msg : "unknown error";
        const char* trace = lua_debugtrace(th);

        Logger::Log(err + "\n" + (trace ? trace : ""), "Error");
    }

    int task_lspawn(lua_State* L) {
        int n = lua_gettop(L);
        luaL_checkany(L, 1);

        lua_State* th = nullptr;

        if (lua_isfunction(L, 1)) {
            th = lua_newthread(L);  // 스택 맨 위에 올라간다
            lua_pushvalue(L, 1);
            lua_xmove(L, th, 1);
        } else if (lua_isthread(L, 1)) {
            th = lua_tothread(L, 1);
            if (lua_costatus(L, th) != LUA_COSUS)
                luaL_error(L, "cannot resume a thread that is not suspended");
            lua_pushvalue(L, 1);
        } else {
            luaL_typeerror(L, 1, "function or thread");
        }

        // 인자를 새 스레드로 옮긴 뒤 실행한다. 반환할 스레드는 L의 맨 위에 남는다
        for (int i = 2; i <= n; i++)
            lua_pushvalue(L, i);
        lua_xmove(L, th, n - 1);

        task_resume(th, n - 1);

        return 1;
    }

    int task_lwait(lua_State* L) {
        double sec = luaL_optnumber(L, 1, 0.0);
        if (!(sec > 0))  // 음수, NaN은 0
            sec = 0;

        if (!lua_isyieldable(L))
            luaL_error(L, "task.wait: cannot yield from here");

        lua_pushthread(L);
        int ref = lua_ref(L, -1);
        lua_pop(L, 1);

        auto start = TaskScheduler::Clock::now();

        TaskScheduler::getInstance().postDelayed(
            std::chrono::duration_cast<TaskScheduler::Clock::duration>(
                std::chrono::duration<double>(sec)
            ),
            [L, ref, start] {
                if (lua_status(L) == LUA_YIELD) {
                    double elapsed = std::chrono::duration<double>(
                                         TaskScheduler::Clock::now() - start
                    )
                                         .count();

                    lua_pushnumber(L, elapsed);
                    task_resume(L, 1);
                }

                lua_unref(L, ref);
            }
        );

        return lua_yield(L, 0);
    }

    constexpr std::array kTaskMethods{
        luau::funcRegInfo{
            .name = "spawn",
            .reqLevel = luau::SecurityType::eNone,
            .func = task_lspawn
        },
        luau::funcRegInfo{
            .name = "wait",
            .reqLevel = luau::SecurityType::eNone,
            .func = task_lwait
        }
    };

    constexpr luau::libRegInfo kTaskLibrary{
        .name = "task",

        .methods = kTaskMethods
    };
}
