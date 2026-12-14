module;
#include <lua.h>
#include <lualib.h>

export module luau:library.task;
import :common;
import :taskScheduler;
import logger;

import std;

namespace luau::library {
    void task_resume(lua_State* th, int nargs, lua_State* from = nullptr) {
        luau::resumeThread(th, nargs, from);
    }

    // 상한: duration 변환과 now() 더하기의 오버플로 방지 (약 31년)
    constexpr double kMaxDelaySec = 1e9;

    TaskScheduler::Clock::duration task_delay(double sec) {
        if (!(sec > 0))  // 음수, NaN은 0
            sec = 0;
        return std::chrono::duration_cast<TaskScheduler::Clock::duration>(
            std::chrono::duration<double>(std::min(sec, kMaxDelaySec))
        );
    }

    // 스레드는 L 맨 위에 남음
    lua_State* task_prepare(lua_State* L, int fnIdx) {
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

        return th;
    }

    // 스레드는 L 맨 위에 있어야 함. 인자는 타이머까지 표에 보관
    void task_schedule(
        lua_State* L,
        lua_State* th,
        int argIdx,
        int nargs,
        double sec
    ) {
        int ref = lua_ref(L, -1);  // 예약 중 GC 방지

        lua_createtable(L, nargs, 0);
        for (int i = 0; i < nargs; i++) {
            lua_pushvalue(L, argIdx + i);
            lua_rawseti(L, -2, i + 1);
        }
        int args = lua_ref(L, -1);
        lua_pop(L, 1);

        schedulerOf(L).postDelayed(
            task_delay(sec),
            [th, ref, args, nargs] {
                if (lua_costatus(lua_mainthread(th), th) == LUA_COSUS &&
                    lua_checkstack(th, nargs + 1)) {
                    lua_getref(th, args);
                    for (int i = 1; i <= nargs; i++)
                        lua_rawgeti(th, -i, i);
                    lua_remove(th, -(nargs + 1));
                    task_resume(th, nargs);
                }

                lua_unref(th, args);
                lua_unref(th, ref);
            },
            lua_mainthread(L)
        );
    }

    int task_lspawn(lua_State* L) {
        int nargs = lua_gettop(L) - 1;
        lua_State* th = task_prepare(L, 1);

        for (int i = 2; i <= nargs + 1; i++)
            lua_pushvalue(L, i);
        lua_xmove(L, th, nargs);

        task_resume(th, nargs, L);

        return 1;
    }

    int task_ldefer(lua_State* L) {
        int nargs = lua_gettop(L) - 1;
        lua_State* th = task_prepare(L, 1);

        task_schedule(L, th, 2, nargs, 0);

        return 1;
    }

    int task_ldelay(lua_State* L) {
        double sec = luaL_checknumber(L, 1);

        int nargs = lua_gettop(L) - 2;
        lua_State* th = task_prepare(L, 2);

        task_schedule(L, th, 3, nargs, sec);

        return 1;
    }

    int task_lcancel(lua_State* L) {
        luaL_checktype(L, 1, LUA_TTHREAD);
        lua_State* th = lua_tothread(L, 1);

        int st = lua_costatus(L, th);
        if (st == LUA_COSUS) {
            lua_resetthread(th);
            luau::cancelWait(th);
        } else if (st == LUA_CORUN || st == LUA_CONOR) {
            luaL_error(L, "cannot cancel a running thread");
        }

        return 0;
    }

    const void* task_frameFunc(lua_State* th) {
        lua_Debug ar;
        if (!lua_checkstack(th, 1) || !lua_getinfo(th, 0, "f", &ar))
            return nullptr;
        const void* fn = lua_topointer(th, -1);
        lua_pop(th, 1);
        return fn;
    }

    int task_lwait(lua_State* L) {
        double sec = luaL_optnumber(L, 1, 0.0);

        if (!lua_isyieldable(L))
            luaL_error(L, "task.wait: cannot yield from here");

        lua_pushthread(L);
        int ref = lua_ref(L, -1);
        lua_pop(L, 1);
        // ref는 타이머까지 살아 있어 대기마다 고유
        luau::markWait(L, ref);
        // coroutine.resume 뒤 다른 yield 재개 방지
        const void* fn = task_frameFunc(L);

        auto start = TaskScheduler::Clock::now();

        schedulerOf(L).postDelayed(
            task_delay(sec),
            [L, ref, start, fn] {
                if (luau::takeWait(L, ref) && lua_status(L) == LUA_YIELD &&
                    task_frameFunc(L) == fn) {
                    double elapsed = std::chrono::duration<double>(
                                         TaskScheduler::Clock::now() - start
                    )
                                         .count();

                    lua_pushnumber(L, elapsed);
                    task_resume(L, 1);
                }

                lua_unref(L, ref);
            },
            lua_mainthread(L)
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
