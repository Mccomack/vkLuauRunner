module;
#include <lua.h>

export module luau:library.wait;
import :common;
import :library.task;

import std;

export namespace luau::library {
    // yield 중인 Async 호출
    struct Waiting {
        lua_State* thread = nullptr;
        int ref = LUA_NOREF;
        // coroutine.resume 뒤 다른 yield 재개 방지
        const void* frame = nullptr;
    };

    // 호출자는 반환 직후 lua_yield. onCancel(ref): task.cancel 때.
    // 없으면 ref는 finishWait가 해제
    Waiting beginWait(
        lua_State* L,
        std::function<void(int ref)> onCancel = {}
    );

    // 아직 같은 yield를 기다리면 push(th)가 올린 결과로 재개하고 true
    // ref는 항상 해제. State의 스레드에서만
    template <class Push>
    bool finishWait(lua_State* main, const Waiting& w, Push push) {
        lua_State* th = w.thread;
        bool resumed = false;
        if (luau::takeWait(th, w.ref) && lua_status(th) == LUA_YIELD &&
            task_frameFunc(th) == w.frame && lua_checkstack(th, 8)) {
            luau::resumeThread(th, push(th));
            resumed = true;
        }
        lua_unref(main, w.ref);
        return resumed;
    }
}

luau::library::Waiting luau::library::beginWait(
    lua_State* L,
    std::function<void(int ref)> onCancel
) {
    Waiting w;
    w.thread = L;
    lua_pushthread(L);
    w.ref = lua_ref(L, -1);
    lua_pop(L, 1);
    if (onCancel)
        luau::markWait(L, w.ref, [ref = w.ref, f = std::move(onCancel)] {
            f(ref);
        });
    else
        luau::markWait(L, w.ref);
    w.frame = task_frameFunc(L);
    return w;
}
