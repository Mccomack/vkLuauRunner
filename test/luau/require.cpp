#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;
import vfs;

namespace fs = std::filesystem;

namespace {
    // base/root/scripts/...가 루트, base/outside.luau는 밖
    struct Fixture {
        fs::path base;
        luau::State main{luau::kDefaultCapabilities};
        std::optional<luau::Environment> holder;

        static void write(const fs::path& p, const std::string& s) {
            fs::create_directories(p.parent_path());
            std::ofstream(p) << s;
        }

        Fixture() {
            static std::atomic<int> counter = 0;
            base = fs::temp_directory_path() /
                   std::format(
                       "require_test_{}_{}",
                       std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count(),
                       counter++
                   );

            fs::path s = base / "root" / "scripts";
            write(s / "math.luau", "return { add = function(a, b) return a + b end }");
            write(s / "counter.luau", "print('loadingcounter') return {}");
            write(s / "lib" / "init.luau", "return 'libinit'");
            write(
                s / "lib" / "util.luau",
                "return 'util:' .. require('../math').add(1, 2)"
            );
            write(s / "a.luau", "require('b') return {}");
            write(s / "b.luau", "require('a') return {}");
            write(s / "bad.luau", "error('badmodule')");
            write(s / "none.luau", "local x = 1");
            write(s / "nilmod.luau", "return nil");
            write(
                s / "yielding.luau",
                "print('start') task.wait(0.01) print('after wait') return 1"
            );
            write(s / "leak.luau", "leakedglobal = 5 return 1");
            write(s / "syntax.luau", "return +++");
            write(s / "plain.lua", "return 'plainlua'");
            write(base / "root" / "top.luau", "return 'toplevel'");
            write(base / "outside.luau", "return 'outside'");

            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            main.registerFunction(
                "envOnly",
                [](lua_State*) { return 0; },
                luau::Capability::eEnv
            );
            luau::sandbox(main);

            vfs = std::make_shared<VFS>(base / "root");
            vfs->moveTo("scripts");
            freshEnv();
        }

        std::shared_ptr<VFS> vfs;

        // 오류로 끝난 스레드는 재사용 불가: 매번 새 환경
        // 모듈 캐시는 State에 있어 유지
        void freshEnv() {
            holder.emplace(main);
            luau::sandbox(*holder);
            holder->envData->vfs = vfs;
        }

        ~Fixture() {
            holder.reset();
            std::error_code ec;
            fs::remove_all(base, ec);
        }

        auto L() { return **holder; }

        void writeScript(const std::string& rel, const std::string& s) {
            write(base / "root" / "scripts" / rel, s);
        }

        std::string pump(std::chrono::milliseconds limit) {
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            testing::internal::CaptureStdout();
            while (std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return testing::internal::GetCapturedStdout();
        }

        std::string run(const std::string& src) {
            freshEnv();
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(L(), src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        std::string error(const std::string& src) {
            try {
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }
    };

    std::size_t count(const std::string& s, const std::string& sub) {
        std::size_t n = 0;
        for (auto p = s.find(sub); p != std::string::npos;
             p = s.find(sub, p + 1))
            n++;
        return n;
    }

    void collectGarbage(lua_State* L) {
        lua_gc(L, LUA_GCCOLLECT, 0);
        lua_gc(L, LUA_GCCOLLECT, 0);
    }
}

TEST(Require, LoadsModule) {
    Fixture f;

    EXPECT_THAT(
        f.run("print('sum=' .. require('math').add(2, 3))"),
        testing::HasSubstr("sum=5")
    );
}

TEST(Require, CacheIsSharedAcrossCoroutinesAndPaths) {
    Fixture f;

    std::string out = f.run(
        "local a = require('counter') "
        "task.spawn(function() require('counter') end) "
        "local b = require('./counter') "
        "local c = require('lib/../counter') "
        "print('same=' .. tostring(a == b and b == c))"
    );

    EXPECT_EQ(count(out, "loadingcounter"), 1u);
    EXPECT_THAT(out, testing::HasSubstr("same=true"));
}

TEST(Require, CacheIsPerState) {
    Fixture f1;
    Fixture f2;

    EXPECT_EQ(count(f1.run("require('counter')"), "loadingcounter"), 1u);
    EXPECT_EQ(count(f2.run("require('counter')"), "loadingcounter"), 1u);
}

TEST(Require, FailedModuleIsNotCachedAndRetries) {
    Fixture f;

    std::string out = f.run(
        "print('first=' .. tostring(select(2, pcall(require, 'bad')))) "
        "print('second=' .. tostring(select(2, pcall(require, 'bad'))))"
    );

    EXPECT_THAT(out, testing::HasSubstr("first="));
    EXPECT_THAT(out, testing::HasSubstr("badmodule"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("cyclic")));
    EXPECT_EQ(count(out, "badmodule"), 2u);
}

TEST(Require, ThrowingReadDoesNotLeaveModuleLoading) {
    struct FlakyBackend final : VFSBackend {
        mutable bool failed = false;
        bool contains(const std::string&) const override { return true; }
        bool exists(const std::string& v) const override {
            return v == "/" || isFile(v);
        }
        bool isFile(const std::string& v) const override {
            return v == "/m.luau";
        }
        bool isDirectory(const std::string& v) const override {
            return v == "/";
        }
        std::optional<std::string> readFile(const std::string& v
        ) const override {
            if (!isFile(v))
                return std::nullopt;
            if (!std::exchange(failed, true))
                throw std::runtime_error("flaky read");
            return "return 'loaded'";
        }
    };
    Fixture f;
    f.vfs = std::make_shared<VFS>(std::make_shared<FlakyBackend>());

    std::string out = f.run(
        "print('first=' .. tostring(select(2, pcall(require, 'm')))) "
        "print('second=' .. tostring(select(2, pcall(require, 'm'))))"
    );

    EXPECT_THAT(out, testing::HasSubstr("first="));
    EXPECT_THAT(out, testing::HasSubstr("flaky read"));
    EXPECT_THAT(out, testing::HasSubstr("second=loaded"));
}

TEST(Require, DirectoryInit) {
    Fixture f;

    EXPECT_THAT(f.run("print(require('lib'))"), testing::HasSubstr("libinit"));
}

TEST(Require, LuaExtensionFallback) {
    Fixture f;

    EXPECT_THAT(f.run("print(require('plain'))"), testing::HasSubstr("plainlua"));
}

TEST(Require, ModuleRelativeRequireUsesItsOwnFolder) {
    Fixture f;

    EXPECT_THAT(
        f.run("print(require('lib/util'))"), testing::HasSubstr("util:3")
    );
}

TEST(Require, AbsolutePathIsFromVfsRoot) {
    Fixture f;

    EXPECT_THAT(f.run("print(require('/top'))"), testing::HasSubstr("toplevel"));
    EXPECT_THAT(
        f.run("print(require('../top'))"), testing::HasSubstr("toplevel")
    );
}

TEST(Require, CannotEscapeRoot) {
    Fixture f;

    EXPECT_THAT(f.error("require('../../outside')"), testing::HasSubstr("not found"));
    EXPECT_THAT(f.error("require('/../outside')"), testing::HasSubstr("not found"));
    EXPECT_THAT(
        f.error("require('../../../../../../etc/passwd')"),
        testing::HasSubstr("not found")
    );
}

TEST(Require, RealAbsolutePathIsNotHonored) {
    Fixture f;

    std::string real = (f.base / "outside").generic_string();

    EXPECT_THAT(
        f.error("require('" + real + "')"), testing::HasSubstr("not found")
    );
}

TEST(Require, MissingModule) {
    Fixture f;

    EXPECT_THAT(f.error("require('nope')"), testing::HasSubstr("not found"));
    EXPECT_THAT(f.error("require('')"), testing::HasSubstr("not found"));
}

TEST(Require, ErrorMessageDoesNotLeakRealPath) {
    Fixture f;

    EXPECT_THAT(
        f.error("require('bad')"),
        testing::Not(testing::HasSubstr(f.base.generic_string()))
    );
    EXPECT_THAT(
        f.error("require('nope')"),
        testing::Not(testing::HasSubstr(f.base.generic_string()))
    );
}

TEST(Require, ModuleMustReturnOneValue) {
    Fixture f;

    EXPECT_THAT(f.error("require('none')"), testing::HasSubstr("exactly one value"));
    EXPECT_THAT(f.error("require('nilmod')"), testing::HasSubstr("returned nil"));

    f.writeScript("two.luau", "return 1, 2");
    EXPECT_THAT(
        f.error("require('two')"),
        testing::HasSubstr("exactly one value (returned 2)")
    );
}

TEST(Require, SyntaxErrorIsReported) {
    Fixture f;

    EXPECT_THAT(f.error("require('syntax')"), testing::HasSubstr("cannot load module"));
}

TEST(Require, YieldedModuleNeverResumesAfterFailure) {
    Fixture f;

    std::string out = f.run(
        "print('first=' .. tostring(select(2, pcall(require, 'yielding'))))"
    );
    lua_gc(*f.main, LUA_GCCOLLECT, 0);
    out += f.pump(std::chrono::milliseconds(300));
    out += f.run(
        "print('second=' .. tostring(select(2, pcall(require, 'yielding'))))"
    );
    out += f.pump(std::chrono::milliseconds(300));

    EXPECT_EQ(count(out, "start"), 2u);
    EXPECT_EQ(count(out, "yielded"), 2u);
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("after wait")));
}

TEST(Require, FailedModuleSpawnedThreadKeepsContext) {
    Fixture f;
    f.writeScript(
        "spawner.luau",
        "task.delay(0.02, function() "
        "print('child=' .. tostring((pcall(security))) .. "
        "' env=' .. tostring((pcall(envOnly))) .. "
        "' req=' .. require('lib/util')) end) "
        "error('spawnerfail')"
    );

    std::string out = f.run(
        "print('err=' .. tostring(select(2, pcall(require, 'spawner'))))"
    );
    lua_gc(*f.main, LUA_GCCOLLECT, 0);
    out += f.pump(std::chrono::milliseconds(300));

    EXPECT_THAT(out, testing::HasSubstr("spawnerfail"));
    EXPECT_THAT(out, testing::HasSubstr("child=true env=false req=util:3"));
}

TEST(Require, RepeatedFailuresDoNotLeakContexts) {
    Fixture f;

    f.run("pcall(require, 'bad')");
    collectGarbage(*f.main);
    const std::size_t before = luau::liveContexts();
    f.run("for i = 1, 1000 do pcall(require, 'bad') end");
    collectGarbage(*f.main);

    EXPECT_EQ(luau::liveContexts(), before);
}

TEST(Require, ModuleDoesNotSeeCallerGlobals) {
    Fixture f;
    f.writeScript("who.luau", "return { seen = tostring(who) }");

    EXPECT_THAT(
        f.run("who = 'first' print('got=' .. require('who').seen)"),
        testing::HasSubstr("got=nil")
    );
}

TEST(Require, CacheIsSharedAcrossEnvironmentsOfAState) {
    Fixture f;

    EXPECT_EQ(count(f.run("require('counter')"), "loadingcounter"), 1u);
    EXPECT_EQ(count(f.run("require('counter')"), "loadingcounter"), 0u);
}

TEST(Require, DestroyedEnvironmentReleasesContexts) {
    Fixture f;
    f.holder.reset();
    collectGarbage(*f.main);
    const std::size_t before = luau::liveContexts();

    for (int i = 0; i < 200; i++)
        f.run(
            "require('math') require('lib/util') "
            "task.spawn(function() end) coroutine.wrap(function() end)()"
        );
    f.holder.reset();
    collectGarbage(*f.main);

    EXPECT_EQ(luau::liveContexts(), before);
}

TEST(Require, WaitingThreadOutlivesItsEnvironment) {
    Fixture f;

    f.run(
        "task.spawn(function() "
        "  task.wait(0.01) "
        "  print('later=' .. require('math').add(2, 2)) "
        "end)"
    );
    f.holder.reset();
    collectGarbage(*f.main);

    EXPECT_THAT(
        f.pump(std::chrono::milliseconds(200)), testing::HasSubstr("later=4")
    );
}

TEST(Require, ModuleInheritsCallerPermissions) {
    Fixture f;
    f.writeScript("elevate.luau", "return tostring((pcall(envOnly)))");

    std::string out = f.run(
        "print('caller=' .. tostring((pcall(envOnly)))) "
        "print('module=' .. require('elevate'))"
    );

    EXPECT_THAT(out, testing::HasSubstr("caller=false"));
    EXPECT_THAT(out, testing::HasSubstr("module=false"));
}

TEST(Require, LuauBeatsLua) {
    Fixture f;
    f.writeScript("both.lua", "return 'fromlua'");
    f.writeScript("both.luau", "return 'fromluau'");

    EXPECT_THAT(
        f.run("print(require('both'))"), testing::HasSubstr("fromluau")
    );
}

TEST(Require, FileBeatsDirectoryInit) {
    Fixture f;
    f.writeScript("pkg/init.luau", "return 'frominit'");
    f.writeScript("pkg/init.lua", "return 'frominitlua'");
    f.writeScript("pkg.lua", "return 'fromfile'");

    EXPECT_THAT(f.run("print(require('pkg'))"), testing::HasSubstr("fromfile"));
}

TEST(Require, DirectoryInitLuauBeatsInitLua) {
    Fixture f;
    f.writeScript("pkg/init.lua", "return 'frominitlua'");
    f.writeScript("pkg/init.luau", "return 'frominitluau'");

    EXPECT_THAT(
        f.run("print(require('pkg'))"), testing::HasSubstr("frominitluau")
    );
}

TEST(Require, DirectoryInitLuaFallback) {
    Fixture f;
    f.writeScript("pkg/init.lua", "return 'frominitlua'");

    EXPECT_THAT(
        f.run("print(require('pkg'))"), testing::HasSubstr("frominitlua")
    );
}

TEST(Require, CycleFailureClearsAllLoadingMarkers) {
    Fixture f;

    std::string out = f.run(
        "local _, e1 = pcall(require, 'a') "
        "local _, e2 = pcall(require, 'a') "
        "local _, e3 = pcall(require, 'b') "
        "print('e1=' .. e1) print('e2=' .. e2) print('e3=' .. e3) "
        "print('same=' .. tostring(e1 == e2))"
    );

    EXPECT_THAT(out, testing::HasSubstr("same=true"));
    EXPECT_THAT(
        out,
        testing::HasSubstr(
            "e1=error loading module 'a': "
            "error loading module 'b': cyclic require of 'a'"
        )
    );
    EXPECT_THAT(
        out,
        testing::HasSubstr(
            "e3=error loading module 'b': "
            "error loading module 'a': cyclic require of 'b'"
        )
    );
}

TEST(Require, ExplicitExtensionIsNotStripped) {
    Fixture f;

    EXPECT_THAT(
        f.error("require('math.luau')"),
        testing::HasSubstr("module 'math.luau' not found")
    );
    EXPECT_THAT(
        f.error("require('plain.lua')"), testing::HasSubstr("not found")
    );
}

TEST(Require, ModuleGlobalsDoNotLeak) {
    Fixture f;

    std::string out = f.run(
        "require('leak') print('leaked=' .. tostring(leakedglobal))"
    );

    EXPECT_THAT(out, testing::HasSubstr("leaked=nil"));
}

TEST(Require, FailsWithoutVfsOrRequirePermission) {
    const std::pair<luau::Capability, std::string> cases[] = {
        {luau::kDefaultCapabilities, "not available"},
        {luau::kDefaultCapabilities & ~luau::Capability::eRequire,
         "Cannot access. permission: \"require\""},
    };
    for (const auto& [caps, expected] : cases) {
        luau::State main(caps);
        luau::global::registerDefaultFunctions(*main);
        luau::sandbox(main);
        luau::Environment env(main);
        luau::sandbox(env);

        try {
            luau::run::runLuau(*env, "require('x')");
            ADD_FAILURE() << "expected throw: " << expected;
        } catch (const std::exception& e) {
            EXPECT_THAT(std::string(e.what()), testing::HasSubstr(expected));
        }
    }
}

TEST(Require, ModuleFunctionResolvesFromItsOwnFolder) {
    Fixture f;
    f.writeScript(
        "lib/loader.luau",
        "return { load = function() return require('util') end }"
    );

    EXPECT_THAT(
        f.run("print('got=' .. require('lib/loader').load())"),
        testing::HasSubstr("got=util:3")
    );
    EXPECT_THAT(
        f.run(
            "local ok, v = pcall(require('lib/loader').load) "
            "print('pcall=' .. tostring(v))"
        ),
        testing::HasSubstr("pcall=util:3")
    );
    EXPECT_THAT(f.error("require('util')"), testing::HasSubstr("not found"));
}

TEST(Require, CacheIsPerPermissionSet) {
    Fixture f;

    std::string out = f.run("require('counter') require('counter')");

    luau::Environment withEnv(
        f.main, luau::kDefaultCapabilities | luau::Capability::eEnv
    );
    luau::sandbox(withEnv);
    withEnv.envData->vfs = f.vfs;
    testing::internal::CaptureStdout();
    luau::run::runLuau(*withEnv, "require('counter') require('counter')");
    out += testing::internal::GetCapturedStdout();

    EXPECT_EQ(count(out, "loadingcounter"), 2u);
}

namespace {
    void writePackage(
        Fixture& f,
        const std::string& dir,
        const std::string& entry,
        const std::string& source
    ) {
        f.writeScript(dir + "/package.json", "{\"main\": \"" + entry + "\"}");
        f.writeScript(dir + "/" + entry, source);
    }
}

TEST(Require, ScopedPackageUsesPackageJsonMain) {
    Fixture f;
    writePackage(
        f, "node_modules/@me/pkg", "src/init.luau",
        "return 'main:' .. require('./other')"
    );
    f.writeScript("node_modules/@me/pkg/src/other.luau", "return 'sibling'");

    EXPECT_THAT(
        f.run("print(require('@me/pkg'))"),
        testing::HasSubstr("main:sibling")
    );
}

TEST(Require, ScopedPackageWithoutMainUsesInit) {
    Fixture f;
    f.writeScript("node_modules/@me/pkg/init.luau", "return 'pkginit'");

    EXPECT_THAT(
        f.run("print(require('@me/pkg'))"), testing::HasSubstr("pkginit")
    );
}

TEST(Require, ScopedPackageSubpath) {
    Fixture f;
    f.writeScript("node_modules/@me/pkg/util/math.luau", "return 'submodule'");

    EXPECT_THAT(
        f.run("print(require('@me/pkg/util/math'))"),
        testing::HasSubstr("submodule")
    );
}

TEST(Require, ScopedPackageNearestNodeModulesWins) {
    Fixture f;
    writePackage(f, "node_modules/@me/dep", "init.luau", "return 'outer'");
    writePackage(
        f, "node_modules/@me/pkg", "src/init.luau",
        "return require('@me/dep')"
    );

    EXPECT_THAT(
        f.run("print(require('@me/pkg'))"), testing::HasSubstr("outer")
    );

    Fixture g;
    writePackage(g, "node_modules/@me/dep", "init.luau", "return 'outer'");
    writePackage(
        g, "node_modules/@me/pkg", "src/init.luau",
        "return require('@me/dep')"
    );
    writePackage(
        g, "node_modules/@me/pkg/node_modules/@me/dep", "init.luau",
        "return 'nested'"
    );

    EXPECT_THAT(
        g.run("print(require('@me/pkg'))"), testing::HasSubstr("nested")
    );
}

TEST(Require, ScopedPackageNotFound) {
    Fixture f;
    f.writeScript("node_modules/@me/pkg/init.luau", "return 1");
    f.writeScript("node_modules/@me/broken/package.json", "{\"main\": 1");

    for (const char* name :
         {"@me/nope", "@me", "@/pkg", "@me/..", "@me/broken",
          "@me/pkg/nope"}) {
        EXPECT_THAT(
            f.error(std::format("require('{}')", name)),
            testing::HasSubstr("not found")
        ) << name;
    }
}

TEST(Require, ScopedPackageMainCannotEscapeRoot) {
    Fixture f;
    f.writeScript(
        "node_modules/@me/pkg/package.json",
        "{\"main\": \"../../../../../outside.luau\"}"
    );

    EXPECT_THAT(
        f.error("require('@me/pkg')"), testing::HasSubstr("not found")
    );
}

TEST(Require, PkgAliasPointsToNodeModules) {
    Fixture f;
    writePackage(f, "node_modules/@me/pkg", "src/init.luau", "return 'scoped'");
    f.writeScript("node_modules/plain/init.luau", "return 'unscoped'");
    f.writeScript("node_modules/plain/sub.luau", "return 'sub'");

    EXPECT_THAT(
        f.run("print(require('@pkg/@me/pkg'), require('@pkg/plain'), "
              "require('@pkg/plain/sub'), "
              "require('@pkg/@me/pkg') == require('@me/pkg'))"),
        testing::HasSubstr("scoped\tunscoped\tsub\ttrue")
    );
    for (const char* name : {"@pkg/", "@pkg/..", "@pkg/@me", "@pkg/nope"}) {
        EXPECT_THAT(
            f.error(std::format("require('{}')", name)),
            testing::HasSubstr("not found")
        ) << name;
    }
}

namespace {
    constexpr const char* kPackagePermissions =
        "return table.concat({"
        "tostring(hasPermission('require')), "
        "tostring(hasPermission('instance')), "
        "tostring(hasPermission('window')), "
        "tostring(hasPermission('worker'))}, ',')";
}

TEST(Require, PackageGetsOnlyThePackageCapabilities) {
    Fixture f;
    f.writeScript("node_modules/@me/pkg/init.luau", kPackagePermissions);
    f.writeScript("plain.luau", kPackagePermissions);

    EXPECT_THAT(
        f.run("print(require('@me/pkg'))"),
        testing::HasSubstr("true,true,false,false")
    );
    EXPECT_THAT(
        f.run("print(require('plain'))"),
        testing::HasSubstr("true,true,true,true")
    );
}

TEST(Require, DirectPathIntoNodeModulesIsStillAPackage) {
    Fixture f;
    f.writeScript("node_modules/@me/pkg/init.luau", kPackagePermissions);

    EXPECT_THAT(
        f.run("print(require('node_modules/@me/pkg/init'))"),
        testing::HasSubstr("true,true,false,false")
    );
}

TEST(Require, PackageSiblingsAndDependenciesStayWithinTheLimit) {
    Fixture f;
    f.writeScript(
        "node_modules/@me/pkg/init.luau", "return require('./inner')"
    );
    f.writeScript("node_modules/@me/pkg/inner.luau", kPackagePermissions);

    EXPECT_THAT(
        f.run("print(require('@me/pkg'))"),
        testing::HasSubstr("true,true,false,false")
    );
}

TEST(Require, PackageCannotGainWhatTheCallerLacks) {
    Fixture f;
    f.writeScript("node_modules/@me/pkg/init.luau", kPackagePermissions);
    f.main.__sharedEnvData->capabilities = luau::Capability::eRequire;

    EXPECT_THAT(
        f.run("print(require('@me/pkg'))"),
        testing::HasSubstr("true,false,false,false")
    );
}
