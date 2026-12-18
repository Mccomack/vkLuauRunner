#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdlib>

import std;
import content;
import osinfo;
import vfs;

namespace fs = std::filesystem;

namespace {
    // Windows에는 setenv, unsetenv 없음. _putenv_s는 빈 값이면 변수를 지움
    void setEnv(const char* name, const char* value) {
#ifdef _WIN32
        _putenv_s(name, value);
#else
        setenv(name, value, 1);
#endif
    }

    void unsetEnv(const char* name) {
#ifdef _WIN32
        _putenv_s(name, "");
#else
        unsetenv(name);
#endif
    }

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
    EXPECT_TRUE(m.permissions.empty());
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

TEST(ContentManifest, IdIsOptional) {
    EXPECT_FALSE(content::parseManifest(R"({"main":"m.luau"})").id);
    EXPECT_EQ(
        content::parseManifest(R"({"main":"m.luau","id":"com.example.game-2"})")
            .id,
        "com.example.game-2"
    );
}

TEST(ContentManifest, RejectsInvalidIds) {
    for (std::string_view id :
         {"", ".", "..", ".hidden", "trailing.", "Upper", "a b", "a/b", "a\\b",
          "a_b", "nul", "com1", "con.app", "\xC3\xA9"}) {
        std::string json = std::format(
            R"({{"main":"m.luau","id":"{}"}})", id
        );
        EXPECT_THAT(
            errorOf([&] { content::parseManifest(json); }),
            testing::HasSubstr("\"id\"")
        ) << id;
    }
    EXPECT_THAT(
        errorOf([] { content::parseManifest(R"({"main":"m.luau","id":3})"); }),
        testing::HasSubstr("\"id\" must be a string")
    );
}

TEST(ContentManifest, DataDirIsUnderAppsById) {
    content::Manifest m;
    EXPECT_FALSE(content::dataDir(m, "/base"));
    m.id = "com.example.game";
    EXPECT_EQ(
        content::dataDir(m, "/base"),
        fs::path("/base") / "apps" / "com.example.game" / "data"
    );
}

TEST(ContentHidden, RootThatHoldsAppDataHidesAppsConfigAndLogs) {
    Dir d;
    auto same = content::hiddenInContent(d.path, d.path / "");
    EXPECT_EQ(same.fromVfs, std::vector<std::string>{"apps"});
    EXPECT_EQ(
        same.fromApp,
        (std::vector<std::string>{"apps", "config.json", "logs"})
    );

    fs::create_directories(d.path / "sub");
    auto nested = content::hiddenInContent(d.path, d.path / "sub");
    EXPECT_EQ(nested.fromVfs, std::vector<std::string>{"sub/apps"});
}

TEST(ContentHidden, SeparateContentHidesNothing) {
    Dir d;
    fs::create_directories(d.path / "content");
    auto h = content::hiddenInContent(d.path / "content", d.path);
    EXPECT_TRUE(h.fromVfs.empty());
    EXPECT_TRUE(h.fromApp.empty());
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
            unsetEnv(content::kEnvName);
        }

        ~InitGuard() {
            if (oldEnv)
                setEnv(content::kEnvName, oldEnv->c_str());
            else
                unsetEnv(content::kEnvName);
            content::reset();
        }

        static content::Launch init(std::vector<std::string> a) {
            a.insert(a.begin(), "program");
            std::vector<char*> argv;
            for (std::string& s : a)
                argv.push_back(s.data());
            return content::init(static_cast<int>(argv.size()), argv.data());
        }
    };
}

TEST(ContentInit, ResetRestoresDefaultRoot) {
    InitGuard g;
    Dir d;

    InitGuard::init({"--content", d.path.string()});
    ASSERT_NE(content::root(), os::appPath);
    EXPECT_EQ(content::root(), fs::absolute(d.path));

    content::reset();
    EXPECT_EQ(content::root(), os::appPath);
    EXPECT_TRUE(content::args().empty());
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

    setEnv(content::kEnvName, env.path.string().c_str());
    InitGuard::init({});
    EXPECT_EQ(content::root(), fs::absolute(env.path));

    InitGuard::init({"--content", cli.path.string()});
    EXPECT_EQ(content::root(), fs::absolute(cli.path));

    setEnv(content::kEnvName, (env.path / "nope").string().c_str());
    InitGuard::init({"--content", cli.path.string()});
    EXPECT_EQ(content::root(), fs::absolute(cli.path));
}

TEST(ContentInit, MissingDirectoryThrowsAndKeepsRootAndArgs) {
    InitGuard g;
    Dir d;

    InitGuard::init({"--content", d.path.string()});
    EXPECT_THROW(
        InitGuard::init({"--content", (d.path / "nope").string()}),
        std::runtime_error
    );
    EXPECT_EQ(content::root(), fs::absolute(d.path));
    EXPECT_EQ(
        content::args(), (std::vector<std::string>{"--content", d.path.string()})
    );

    setEnv(content::kEnvName, (d.path / "nope").string().c_str());
    EXPECT_THROW(InitGuard::init({}), std::runtime_error);
    EXPECT_EQ(content::root(), fs::absolute(d.path));
}

TEST(ContentInit, ArgsAreStoredWithoutTheProgramName) {
    InitGuard g;
    Dir d;

    const content::Launch launch =
        InitGuard::init({"--content", d.path.string(), "--flag", "x y"});
    const std::vector<std::string> expected{
        "--content", d.path.string(), "--flag", "x y"
    };
    EXPECT_EQ(launch.args, expected);
    EXPECT_EQ(launch.root, fs::absolute(d.path));
    EXPECT_EQ(content::args(), expected);

    InitGuard::init({});
    EXPECT_TRUE(content::args().empty());
}
