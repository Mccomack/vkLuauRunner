module;
#include <lua.h>
#include <lualib.h>

export module luau:global.require;
import :common;
import :runfile;
import vfs;

import std;

namespace {
    constexpr const char* kModulesKey = "__vkluau_modules";
    constexpr const char* kContextsKey = "__vkluau_module_contexts";
    constexpr int kContextTag = 90;

    char loadingMarker;

    void pushRegistryTable(lua_State* L, const char* key) {
        lua_getfield(L, LUA_REGISTRYINDEX, key);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
            lua_pushvalue(L, -1);
            lua_setfield(L, LUA_REGISTRYINDEX, key);
        }
    }

    void destroyContext(lua_State*, void* p) {
        static_cast<luau::environmentContext*>(p)->~environmentContext();
    }

    // 성공: true + 결과 L 맨 위, 실패: false + err
    // luaL_error 금지 (std::string 소멸자 건너뜀)
    bool requireImpl(lua_State* L, const std::string& name, std::string& err) {
        auto* ctx =
            static_cast<luau::environmentContext*>(lua_getthreaddata(L));
        if (!ctx || !ctx->vfs) {
            err = "require is not available in this environment";
            return false;
        }

        VFS& vfs = *ctx->vfs;

        std::optional<std::string> found;
        if (!name.empty()) {
            for (const char* suffix :
                 {".luau", ".lua", "/init.luau", "/init.lua"}) {
                auto r = vfs.resolve(name + suffix);
                if (r && vfs.isFile(*r)) {
                    found = std::move(r);
                    break;
                }
            }
        }
        if (!found) {
            err = "module '" + name + "' not found";
            return false;
        }

        const std::string key = *found;

        pushRegistryTable(L, kModulesKey);
        const int mods = lua_gettop(L);

        lua_pushlstring(L, key.data(), key.size());
        lua_rawget(L, mods);
        if (lua_islightuserdata(L, -1) &&
            lua_touserdata(L, -1) == &loadingMarker) {
            err = "cyclic require of '" + name + "'";
            return false;
        }
        if (!lua_isnil(L, -1))
            return true;
        lua_pop(L, 1);

        pushRegistryTable(L, kContextsKey);
        const int ctxs = lua_gettop(L);

        lua_pushlstring(L, key.data(), key.size());
        lua_pushlightuserdata(L, &loadingMarker);
        lua_rawset(L, mods);

        lua_State* th = nullptr;

        auto fail = [&](std::string message) {
            lua_pushlstring(L, key.data(), key.size());
            lua_pushnil(L);
            lua_rawset(L, mods);
            lua_setthreaddata(th, nullptr);
            lua_resetthread(th);
            err = std::move(message);
            return false;
        };

        // 읽기는 호출한 쪽 전역, 쓰기는 자기 전역 테이블
        th = lua_newthread(L);
        luaL_sandboxthread(th);

        // 풀에서 제거 금지: 실패한 모듈의 자식 스레드도 날 포인터로 참조
        const std::string dir =
            std::filesystem::path(*found).parent_path().generic_string();
        const std::string poolKey = std::format(
            "{}|{}|{}|{}",
            static_cast<int>(ctx->secType),
            ctx->capabilities,
            vfs.backendId(),
            dir
        );
        lua_pushlstring(L, poolKey.data(), poolKey.size());
        lua_rawget(L, ctxs);
        auto* mctx = static_cast<luau::environmentContext*>(
            lua_touserdatatagged(L, -1, kContextTag)
        );
        lua_pop(L, 1);
        if (!mctx) {
            lua_setuserdatadtor(L, kContextTag, destroyContext);
            void* mem = lua_newuserdatatagged(
                L, sizeof(luau::environmentContext), kContextTag
            );
            mctx =
                std::construct_at(static_cast<luau::environmentContext*>(mem));
            mctx->secType = ctx->secType;
            mctx->capabilities = ctx->capabilities;
            mctx->vfs = std::make_shared<VFS>(vfs);
            mctx->vfs->moveTo(dir);
            lua_pushlstring(L, poolKey.data(), poolKey.size());
            lua_pushvalue(L, -2);
            lua_rawset(L, ctxs);
            lua_pop(L, 1);
        }
        lua_setthreaddata(th, mctx);

        auto source = vfs.readFile(*found);
        if (!source)
            return fail("cannot read module '" + name + "'");

        std::string loadErr;
        if (!luau::run::loadLuau(
                th, *source, "@" + found->substr(1), loadErr
            ))
            return fail("cannot load module '" + name + "': " + loadErr);

        int status = lua_resume(th, L, 0);

        if (status == LUA_YIELD)
            return fail(
                "module '" + name +
                "' yielded; yielding while loading a module is not supported"
            );

        if (status != LUA_OK) {
            const char* msg = lua_tostring(th, -1);
            return fail(
                "error loading module '" + name +
                "': " + (msg ? msg : "unknown error")
            );
        }

        int nresults = lua_gettop(th);
        if (nresults != 1)
            return fail(
                "module '" + name + "' must return exactly one value (returned " +
                std::to_string(nresults) + ")"
            );
        if (lua_isnil(th, 1))
            return fail("module '" + name + "' returned nil");

        lua_xmove(th, L, 1);

        lua_pushlstring(L, key.data(), key.size());
        lua_pushvalue(L, -2);
        lua_rawset(L, mods);

        return true;
    }
}

export namespace luau::global {
    int lrequire(lua_State* L);
}

int luau::global::lrequire(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);

    bool ok;
    {
        std::string err;
        ok = requireImpl(L, name, err);
        if (!ok)
            lua_pushlstring(L, err.data(), err.size());
    }

    if (!ok)
        lua_error(L);

    return 1;
}
