#include <gmock/gmock.h>
#include <gtest/gtest.h>

import std;
import content;
import osinfo;
import vfs;

namespace fs = std::filesystem;

namespace {
    struct Dir {
        fs::path path;

        Dir() {
            static std::atomic<int> counter = 0;
            path = fs::temp_directory_path() /
                   std::format(
                       "content_test_{}_{}",
                       std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count(),
                       counter++
                   );
            fs::create_directories(path);
        }

        ~Dir() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }

        void write(const fs::path& rel, const std::string& s) const {
            fs::create_directories((path / rel).parent_path());
            std::ofstream(path / rel) << s;
        }
    };

    std::vector<std::string_view> args(std::initializer_list<std::string_view> a) {
        return {a};
    }

    std::string errorOf(auto&& fn) {
        try {
            fn();
        } catch (const std::exception& e) {
            return e.what();
        }
        return "";
    }
}

TEST(ContentManifest, ParsesAllFields) {
    auto m = content::parseManifest(
        R"({"name":"demo","version":"1.2.3","main":"a/main.luau"})"
    );

    EXPECT_EQ(m.name, "demo");
    EXPECT_EQ(m.version, "1.2.3");
    EXPECT_EQ(m.main, "a/main.luau");
}

TEST(ContentManifest, NameAndVersionAreOptionalAndUnknownKeysIgnored) {
    auto m = content::parseManifest(R"({"main":"m.luau","future":{"x":1}})");

    EXPECT_EQ(m.name, "");
    EXPECT_EQ(m.version, "");
    EXPECT_EQ(m.main, "m.luau");
}

TEST(ContentManifest, RejectsBadInput) {
    auto err = [](std::string_view json) {
        return errorOf([&] { content::parseManifest(json); });
    };

    EXPECT_THAT(err("not json"), testing::HasSubstr("not valid JSON"));
    EXPECT_THAT(err("[]"), testing::HasSubstr("must be a JSON object"));
    EXPECT_THAT(err("{}"), testing::HasSubstr("\"main\" is required"));
    EXPECT_THAT(
        err(R"({"main":""})"), testing::HasSubstr("\"main\" must not be empty")
    );
    EXPECT_THAT(err(R"({"main":3})"), testing::HasSubstr("wrong value type"));
    EXPECT_THAT(
        err(R"({"main":"m","name":5})"), testing::HasSubstr("wrong value type")
    );
    EXPECT_THROW(content::parseManifest("not json"), std::runtime_error);
}

TEST(ContentManifest, PermissionsDefaultToEmpty) {
    auto m = content::parseManifest(R"({"main":"m.luau"})");
    EXPECT_TRUE(m.permissions.empty());
}

TEST(ContentManifest, ParsesPermissionsInOrderWithoutCheckingNames) {
    auto m = content::parseManifest(
        R"({"main":"m.luau","permissions":["process","nope","env","process"]})"
    );
    EXPECT_EQ(
        m.permissions,
        (std::vector<std::string>{"process", "nope", "env", "process"})
    );
}

TEST(ContentManifest, RejectsPermissionsThatAreNotStringArrays) {
    auto err = [](std::string_view json) {
        return errorOf([&] { content::parseManifest(json); });
    };

    for (std::string_view bad : {
             R"({"main":"m","permissions":"process"})",
             R"({"main":"m","permissions":{"process":true}})",
             R"({"main":"m","permissions":["env",1]})",
             R"({"main":"m","permissions":[null]})",
         })
        EXPECT_THAT(
            err(bad),
            testing::HasSubstr("\"permissions\" must be an array of strings")
        ) << bad;
}

TEST(ContentManifest, LoadReadsThroughVfs) {
    Dir d;
    d.write("app.json", R"({"main":"s/main.luau"})");
    d.write("s/main.luau", "print(1)");

    VFS vfs(d.path);
    EXPECT_EQ(content::loadManifest(vfs).main, "s/main.luau");
}

TEST(ContentManifest, LoadFailsWithoutManifest) {
    Dir d;

    VFS vfs(d.path);
    EXPECT_NE(
        errorOf([&] { content::loadManifest(vfs); }).find("app.json not found"),
        std::string::npos
    );
}

TEST(ContentManifest, LoadFailsWhenMainMissing) {
    Dir d;
    d.write("app.json", R"({"main":"nope.luau"})");

    VFS vfs(d.path);
    EXPECT_NE(
        errorOf([&] { content::loadManifest(vfs); })
            .find("main script not found"),
        std::string::npos
    );
}

TEST(ContentManifest, MainCannotEscapeRoot) {
    Dir d;
    d.write("root/app.json", R"({"main":"../outside.luau"})");
    d.write("outside.luau", "print(1)");

    VFS vfs(d.path / "root");
    EXPECT_THROW(content::loadManifest(vfs), std::runtime_error);
}

TEST(ContentManifest, MainMustBeAFile) {
    Dir d;
    d.write("app.json", R"({"main":"dir"})");
    fs::create_directories(d.path / "dir");

    VFS vfs(d.path);
    EXPECT_THROW(content::loadManifest(vfs), std::runtime_error);
}

TEST(ContentArgs, FindsSeparateAndEqualsForms) {
    auto a = args({"--x", "--content", "/p/q"});
    EXPECT_EQ(content::contentFromArgs(a), fs::path("/p/q"));

    auto b = args({"--content=/r/s"});
    EXPECT_EQ(content::contentFromArgs(b), fs::path("/r/s"));
}

TEST(ContentArgs, AbsentIsNullopt) {
    auto a = args({"--other", "x"});
    EXPECT_FALSE(content::contentFromArgs(a).has_value());
}

TEST(ContentArgs, MissingValueThrows) {
    auto a = args({"--content"});
    EXPECT_THROW(content::contentFromArgs(a), std::runtime_error);

    auto b = args({"--content="});
    EXPECT_THROW(content::contentFromArgs(b), std::runtime_error);
}

TEST(ContentLocate, CliBeatsEnvBeatsBundledBeatsFallback) {
    Dir cli, env, bundled, fallback;
    bundled.write("app.json", "{}");

    content::Sources s{cli.path, env.path, bundled.path, fallback.path};
    EXPECT_EQ(content::locate(s), fs::absolute(cli.path));

    s.cli.reset();
    EXPECT_EQ(content::locate(s), fs::absolute(env.path));

    s.env.reset();
    EXPECT_EQ(content::locate(s), fs::absolute(bundled.path));

    s.bundled.reset();
    EXPECT_EQ(content::locate(s), fallback.path);
}

TEST(ContentLocate, BundledWithoutManifestIsSkipped) {
    Dir bundled, fallback;

    content::Sources s{std::nullopt, std::nullopt, bundled.path, fallback.path};
    EXPECT_EQ(content::locate(s), fallback.path);
}

TEST(ContentLocate, ExplicitMissingDirectoryThrows) {
    Dir d;

    content::Sources s{d.path / "nope", std::nullopt, std::nullopt, d.path};
    EXPECT_THROW(content::locate(s), std::runtime_error);

    content::Sources e{std::nullopt, d.path / "nope", std::nullopt, d.path};
    EXPECT_THROW(content::locate(e), std::runtime_error);
}

TEST(ContentLocate, EmptyEnvIsIgnored) {
    Dir fallback;

    content::Sources s{std::nullopt, fs::path(""), std::nullopt, fallback.path};
    EXPECT_EQ(content::locate(s), fallback.path);
}

TEST(ContentLocate, RelativeCliBecomesAbsoluteFromCwd) {
    Dir d;
    fs::path rel = d.path.lexically_relative(fs::current_path());
    ASSERT_TRUE(rel.is_relative());

    content::Sources s{rel, std::nullopt, std::nullopt, d.path};
    fs::path got = content::locate(s);

    EXPECT_TRUE(got.is_absolute());
    EXPECT_EQ(fs::canonical(got), fs::canonical(d.path));
}

TEST(ContentLocate, CliThatIsAFileThrows) {
    Dir d;
    d.write("file.txt", "x");

    content::Sources s{d.path / "file.txt", std::nullopt, std::nullopt, d.path};
    EXPECT_THAT(
        errorOf([&] { content::locate(s); }),
        testing::HasSubstr("content directory not found")
    );
}

TEST(ContentLocate, BadEnvIsIgnoredWhenCliGiven) {
    Dir cli, fallback;

    content::Sources s{
        cli.path, cli.path / "nope", std::nullopt, fallback.path
    };
    EXPECT_EQ(content::locate(s), fs::absolute(cli.path));
}

namespace {
    // 전역 root와 VKLR_CONTENT 복원
    struct InitGuard {
        std::optional<std::string> oldEnv;

        InitGuard() {
            if (const char* v = std::getenv(content::kEnvName))
                oldEnv = v;
            unsetenv(content::kEnvName);
        }

        ~InitGuard() {
            if (oldEnv)
                setenv(content::kEnvName, oldEnv->c_str(), 1);
            else
                unsetenv(content::kEnvName);
            content::reset();
        }

        static void init(std::vector<std::string> a) {
            a.insert(a.begin(), "program");
            std::vector<char*> argv;
            for (std::string& s : a)
                argv.push_back(s.data());
            content::init(static_cast<int>(argv.size()), argv.data());
        }
    };
}

TEST(ContentInit, RootIsAppPathBeforeInit) {
    content::reset();
    EXPECT_EQ(content::root(), os::appPath);
}

TEST(ContentInit, ResetRestoresDefaultRoot) {
    InitGuard g;
    Dir d;

    InitGuard::init({"--content", d.path.string()});
    ASSERT_NE(content::root(), os::appPath);
    EXPECT_EQ(content::root(), fs::absolute(d.path));

    content::reset();
    EXPECT_EQ(content::root(), os::appPath);
}

TEST(ContentInit, CliSetsRoot) {
    InitGuard g;
    Dir d;

    InitGuard::init({"--content", d.path.string()});
    EXPECT_EQ(content::root(), fs::absolute(d.path));

    Dir e;
    InitGuard::init({"--content=" + e.path.string()});
    EXPECT_EQ(content::root(), fs::absolute(e.path));
}

TEST(ContentInit, EnvSetsRootAndCliOverridesIt) {
    InitGuard g;
    Dir env, cli;

    setenv(content::kEnvName, env.path.c_str(), 1);
    InitGuard::init({});
    EXPECT_EQ(content::root(), fs::absolute(env.path));

    InitGuard::init({"--content", cli.path.string()});
    EXPECT_EQ(content::root(), fs::absolute(cli.path));

    setenv(content::kEnvName, (env.path / "nope").c_str(), 1);
    InitGuard::init({"--content", cli.path.string()});
    EXPECT_EQ(content::root(), fs::absolute(cli.path));
}

TEST(ContentInit, MissingDirectoryThrowsAndKeepsRoot) {
    InitGuard g;
    Dir d;

    InitGuard::init({"--content", d.path.string()});
    EXPECT_THROW(
        InitGuard::init({"--content", (d.path / "nope").string()}),
        std::runtime_error
    );
    EXPECT_EQ(content::root(), fs::absolute(d.path));

    setenv(content::kEnvName, (d.path / "nope").c_str(), 1);
    EXPECT_THROW(InitGuard::init({}), std::runtime_error);
    EXPECT_EQ(content::root(), fs::absolute(d.path));
}

TEST(ContentInit, GuardRestoresAppPathRoot) {
    {
        InitGuard g;
        Dir d;
        InitGuard::init({"--content", d.path.string()});
    }
    EXPECT_EQ(content::root(), fs::absolute(os::appPath));
}

TEST(ContentInit, ArgsAreStoredWithoutTheProgramName) {
    InitGuard g;
    Dir d;

    InitGuard::init({"--content", d.path.string(), "--flag", "x y"});
    EXPECT_EQ(
        content::args(),
        (std::vector<std::string>{"--content", d.path.string(), "--flag", "x y"})
    );

    InitGuard::init({});
    EXPECT_TRUE(content::args().empty());
}

TEST(ContentInit, ResetClearsArgs) {
    InitGuard g;
    InitGuard::init({"--flag"});
    ASSERT_FALSE(content::args().empty());

    content::reset();
    EXPECT_TRUE(content::args().empty());
}

TEST(ContentInit, FailedInitKeepsPreviousArgs) {
    InitGuard g;
    Dir d;

    InitGuard::init({"--content", d.path.string()});
    EXPECT_THROW(
        InitGuard::init({"--content", (d.path / "nope").string()}),
        std::runtime_error
    );
    EXPECT_EQ(
        content::args(), (std::vector<std::string>{"--content", d.path.string()})
    );
}
