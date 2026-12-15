module;
#include <lua.h>
#include <lualib.h>
#include <nlohmann/json.hpp>

export module luau:global.require;
import :common;
import :runfile;
import vfs;

import std;

export namespace luau::global {
    struct ScriptLocation {
        // 찾을 때 기준이 된 VFS: 호출한 모듈 폴더, 없으면 스레드 기본
        VFS vfs;
        std::string path;
        // node_modules 아래 파일: 능력 상한 kPackageCapabilities
        bool package = false;
    };

    // 스크립트가 받을 능력. 패키지는 호출자 능력 중 상한 안쪽만
    luau::Capability capabilitiesFor(
        const ScriptLocation& location, luau::Capability caller
    ) {
        return location.package
                   ? luau::narrow(caller, luau::kPackageCapabilities)
                   : caller;
    }

    // name에 suffixes를 차례로 붙여 첫 파일. require와 Worker.new가 공유
    // "@author/pkg", "@pkg/*"는 위로 올라가며 찾은 node_modules 안의 패키지
    std::optional<ScriptLocation> resolveScript(
        lua_State* L,
        const VFS& base,
        const std::string& name,
        std::span<const std::string_view> suffixes
    );
}

namespace {
    constexpr const char* kModulesKey = "__vkluau_modules";
    constexpr const char* kContextsKey = "__vkluau_module_contexts";
    constexpr const char* kDirsKey = "__vkluau_module_dirs";
    constexpr int kContextTag = 90;

    char loadingMarker;

    std::optional<std::string> firstFile(
        const VFS& vfs,
        const std::string& path,
        std::span<const std::string_view> suffixes
    ) {
        for (std::string_view suffix : suffixes) {
            auto r = vfs.resolve(path + std::string(suffix));
            if (r && vfs.isFile(*r))
                return r;
        }
        return std::nullopt;
    }

    struct PackageName {
        std::string_view directory;  // node_modules 기준
        std::string_view subpath;    // 없으면 빈 값
    };

    // "@pkg/"는 node_modules 별칭 (npmluau). 그 뒤는 scope 없는 이름도 허용
    std::optional<PackageName> parsePackageName(std::string_view name) {
        constexpr std::string_view kAlias = "@pkg/";
        if (name.starts_with(kAlias))
            name.remove_prefix(kAlias.size());
        else if (!name.starts_with('@'))
            return std::nullopt;

        std::size_t scope = 0;
        if (name.starts_with('@')) {
            const auto slash = name.find('/');
            if (slash == std::string_view::npos || slash < 2)
                return std::nullopt;
            scope = slash + 1;
        }

        const auto end = std::min(name.find('/', scope), name.size());
        const std::string_view pkg = name.substr(scope, end - scope);
        if (pkg.empty() || pkg == "." || pkg == "..")
            return std::nullopt;

        return PackageName{
            name.substr(0, end),
            end < name.size() ? name.substr(end + 1) : std::string_view{}
        };
    }

    std::optional<std::string> packageMain(
        const VFS& vfs, const std::string& directory
    ) {
        auto text = vfs.readFile(directory + "/package.json");
        if (!text)
            return std::nullopt;

        auto json = nlohmann::json::parse(*text, nullptr, false);
        if (!json.is_object())
            return std::nullopt;

        auto main = json.find("main");
        if (main == json.end() || !main->is_string())
            return std::nullopt;
        return main->get<std::string>();
    }

    std::optional<std::string> packageFile(
        const VFS& vfs,
        const std::string& directory,
        std::string_view subpath,
        std::span<const std::string_view> suffixes
    ) {
        if (!subpath.empty())
            return firstFile(
                vfs, directory + "/" + std::string(subpath), suffixes
            );

        if (auto main = packageMain(vfs, directory)) {
            const std::string path = directory + "/" + *main;
            if (auto file = vfs.resolve(path); file && vfs.isFile(*file))
                return file;
            return firstFile(vfs, path, suffixes);
        }
        return firstFile(vfs, directory, suffixes);
    }

    // 가장 가까운 node_modules의 패키지가 우선
    std::optional<std::string> findPackageFile(
        VFS vfs,
        std::string_view name,
        std::span<const std::string_view> suffixes
    ) {
        auto package = parsePackageName(name);
        if (!package)
            return std::nullopt;

        const std::string relative =
            "node_modules/" + std::string(package->directory);
        do {
            auto directory = vfs.resolve(relative);
            if (directory && vfs.isDirectory(*directory))
                return packageFile(
                    vfs, *directory, package->subpath, suffixes
                );
        } while (vfs.moveToParent());
        return std::nullopt;
    }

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

    // 모듈 안에서 정의된 함수가 부르면 그 모듈의 폴더
    std::optional<VFS> callerModuleVfs(lua_State* L, const VFS& vfs) {
        lua_Debug ar{};
        const char* source = nullptr;
        for (int level = 1; lua_getinfo(L, level, "s", &ar); level++) {
            if (std::strcmp(ar.what, "C") != 0) {
                source = ar.source;
                break;
            }
        }
        if (!source)
            return std::nullopt;

        const std::string dirKey =
            std::format("{}|{}", vfs.backendId(), source);
        std::optional<VFS> out;
        lua_getfield(L, LUA_REGISTRYINDEX, kDirsKey);
        if (lua_istable(L, -1)) {
            lua_pushlstring(L, dirKey.data(), dirKey.size());
            lua_rawget(L, -2);
            if (const char* dir = lua_tostring(L, -1)) {
                out.emplace(vfs);
                if (!out->moveTo(dir))
                    out.reset();
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        return out;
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

        static constexpr std::string_view kSuffixes[] = {
            ".luau", ".lua", "/init.luau", "/init.lua"
        };
        auto location =
            luau::global::resolveScript(L, *ctx->vfs, name, kSuffixes);
        if (!location) {
            err = "module '" + name + "' not found";
            return false;
        }
        const VFS& vfs = location->vfs;
        const std::string* found = &location->path;
        const luau::Capability capabilities =
            luau::global::capabilitiesFor(*location, ctx->capabilities);

        // 능력, backend가 다르면 따로 실행
        const std::string key = std::format(
            "{}|{}|{}",
            std::to_underlying(capabilities),
            vfs.backendId(),
            *found
        );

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
            "{}|{}|{}",
            std::to_underlying(capabilities),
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
            mctx->capabilities = capabilities;
            mctx->vfs = std::make_shared<VFS>(vfs);
            mctx->vfs->moveTo(dir);
            lua_pushlstring(L, poolKey.data(), poolKey.size());
            lua_pushvalue(L, -2);
            lua_rawset(L, ctxs);
            lua_pop(L, 1);
        }
        lua_setthreaddata(th, mctx);

        const std::string chunkName = "@" + found->substr(1);
        pushRegistryTable(L, kDirsKey);
        const std::string dirKey =
            std::format("{}|{}", vfs.backendId(), chunkName);
        lua_pushlstring(L, dirKey.data(), dirKey.size());
        lua_pushlstring(L, dir.data(), dir.size());
        lua_rawset(L, -3);
        lua_pop(L, 1);

        auto source = vfs.readFile(*found);
        if (!source)
            return fail("cannot read module '" + name + "'");

        std::string loadErr;
        if (!luau::run::loadLuau(th, *source, chunkName, loadErr))
            return fail("cannot load module '" + name + "': " + loadErr);

        luau::ResumeSpan span(th, 0);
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

std::optional<luau::global::ScriptLocation> luau::global::resolveScript(
    lua_State* L,
    const VFS& base,
    const std::string& name,
    std::span<const std::string_view> suffixes
) {
    if (name.empty())
        return std::nullopt;

    std::optional<VFS> moduleVfs = callerModuleVfs(L, base);
    const VFS& vfs = moduleVfs ? *moduleVfs : base;
    auto path = name.starts_with('@') ? findPackageFile(vfs, name, suffixes)
                                      : firstFile(vfs, name, suffixes);
    if (!path)
        return std::nullopt;
    const bool package = path->contains("/node_modules/");
    return ScriptLocation{vfs, std::move(*path), package};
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
