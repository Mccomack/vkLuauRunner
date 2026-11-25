#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;
import vfs;

namespace fs = std::filesystem;

namespace {
    // base/root/scripts/...가 루트, base/outside.luau는 밖
    struct Fixture {
        fs::path base;
        luau::State main{luau::SecurityType::eDefault};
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
            write(s / "yielding.luau", "task.wait(0.01) return 1");
            write(s / "leak.luau", "leakedglobal = 5 return 1");
            write(s / "syntax.luau", "return +++");
            write(s / "plain.lua", "return 'plainlua'");
            write(base / "root" / "top.luau", "return 'toplevel'");
            write(base / "outside.luau", "return 'outside'");

            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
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
}

TEST(Require, LoadsModule) {
    Fixture f;

    EXPECT_THAT(
        f.run("print('sum=' .. require('math').add(2, 3))"),
        testing::HasSubstr("sum=5")
    );
}

TEST(Require, ModuleRunsOnlyOnceAndIsCached) {
    Fixture f;

    std::string out = f.run(
        "local a = require('counter') local b = require('counter') "
        "print('same=' .. tostring(a == b))"
    );

    EXPECT_EQ(count(out, "loadingcounter"), 1u);
    EXPECT_THAT(out, testing::HasSubstr("same=true"));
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

TEST(Require, CyclicRequireIsDetected) {
    Fixture f;

    EXPECT_THAT(f.error("require('a')"), testing::HasSubstr("cyclic"));
}

TEST(Require, ModuleErrorPropagates) {
    Fixture f;

    EXPECT_THAT(f.error("require('bad')"), testing::HasSubstr("badmodule"));
}

TEST(Require, ModuleMustReturnOneValue) {
    Fixture f;

    EXPECT_THAT(f.error("require('none')"), testing::HasSubstr("exactly one value"));
    EXPECT_THAT(f.error("require('nilmod')"), testing::HasSubstr("returned nil"));
}

TEST(Require, SyntaxErrorIsReported) {
    Fixture f;

    EXPECT_THAT(f.error("require('syntax')"), testing::HasSubstr("cannot load module"));
}

TEST(Require, YieldingModuleIsRejected) {
    Fixture f;

    EXPECT_THAT(f.error("require('yielding')"), testing::HasSubstr("yielded"));
}

TEST(Require, ModuleGlobalsDoNotLeak) {
    Fixture f;

    std::string out = f.run(
        "require('leak') print('leaked=' .. tostring(leakedglobal))"
    );

    EXPECT_THAT(out, testing::HasSubstr("leaked=nil"));
}

TEST(Require, ModuleCanUseGlobalLibraries) {
    Fixture f;

    EXPECT_THAT(f.run("require('counter')"), testing::HasSubstr("loadingcounter"));
}

TEST(Require, UnavailableWithoutVfs) {
    luau::State main(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*main);
    luau::sandbox(main);
    luau::Environment env(main);
    luau::sandbox(env);

    try {
        luau::run::runLuau(*env, "require('x')");
        FAIL() << "expected throw";
    } catch (const std::exception& e) {
        EXPECT_THAT(std::string(e.what()), testing::HasSubstr("not available"));
    }
}

TEST(Require, RequiresDefaultSecurityLevel) {
    luau::State main(luau::SecurityType::eUntrusted);
    luau::global::registerDefaultFunctions(*main);
    luau::sandbox(main);
    luau::Environment env(main);
    luau::sandbox(env);

    try {
        luau::run::runLuau(*env, "require('x')");
        FAIL() << "expected throw";
    } catch (const std::exception& e) {
        EXPECT_THAT(std::string(e.what()), testing::HasSubstr("Cannot access"));
    }
}
