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

    // 스레드는 L 맨 위에 남음
    lua_State* task_prepare(lua_State* L, int fnIdx, int& nargs) {
        int n = lua_gettop(L);
        luaL_checkany(L, fnIdx);

        lua_State* th = nullptr;

        if (lua_isfunction(L, fnIdx)) {
            th = lua_newthread(L);
            lua_pushvalue(L, fnIdx);
            lua_xmove(L, th, 1);
        } else if (lua_isthread(L, fnIdx)) {
            th = lua_tothread(L, fnIdx);
            if (lua_costatus(L, th) != LUA_COSUS)
                luaL_error(L, "cannot resume a thread that is not suspended");
            lua_pushvalue(L, fnIdx);
        } else {
            luaL_typeerror(L, fnIdx, "function or thread");
        }

        nargs = n - fnIdx;
        for (int i = fnIdx + 1; i <= n; i++)
            lua_pushvalue(L, i);
        lua_xmove(L, th, nargs);

        return th;
    }

    // 스레드는 L 맨 위에 있어야 함
    void task_schedule(lua_State* L, lua_State* th, int nargs, double sec) {
        if (!(sec > 0))  // 음수, NaN은 0
            sec = 0;

        int ref = lua_ref(L, -1);  // 예약 중 GC 방지

        TaskScheduler::getInstance().postDelayed(
            std::chrono::duration_cast<TaskScheduler::Clock::duration>(
                std::chrono::duration<double>(sec)
            ),
            [th, nargs, ref] {
                if (lua_costatus(lua_mainthread(th), th) == LUA_COSUS)
                    task_resume(th, nargs);

                lua_unref(th, ref);
            }
        );
    }

    int task_lspawn(lua_State* L) {
        int nargs;
        lua_State* th = task_prepare(L, 1, nargs);

        task_resume(th, nargs);

        return 1;
    }

    int task_ldefer(lua_State* L) {
        int nargs;
        lua_State* th = task_prepare(L, 1, nargs);

        task_schedule(L, th, nargs, 0);

        return 1;
    }

    int task_ldelay(lua_State* L) {
        double sec = luaL_checknumber(L, 1);

        int nargs;
        lua_State* th = task_prepare(L, 2, nargs);

        task_schedule(L, th, nargs, sec);

        return 1;
    }

    int task_lcancel(lua_State* L) {
        luaL_checktype(L, 1, LUA_TTHREAD);
        lua_State* th = lua_tothread(L, 1);

        int st = lua_costatus(L, th);
        if (st == LUA_COSUS) {
            lua_resetthread(th);
        } else if (st == LUA_CORUN || st == LUA_CONOR) {
            luaL_error(L, "cannot cancel a running thread");
        }

        return 0;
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
            .name = "defer",
            .reqLevel = luau::SecurityType::eNone,
            .func = task_ldefer
        },
        luau::funcRegInfo{
            .name = "delay",
            .reqLevel = luau::SecurityType::eNone,
            .func = task_ldelay
        },
        luau::funcRegInfo{
            .name = "cancel",
            .reqLevel = luau::SecurityType::eNone,
            .func = task_lcancel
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
