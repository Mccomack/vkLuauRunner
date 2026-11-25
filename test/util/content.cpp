#include <gtest/gtest.h>

import std;
import content;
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
    EXPECT_THROW(content::parseManifest("not json"), std::runtime_error);
    EXPECT_THROW(content::parseManifest("[]"), std::runtime_error);
    EXPECT_THROW(content::parseManifest("{}"), std::runtime_error);
    EXPECT_THROW(content::parseManifest(R"({"main":""})"), std::runtime_error);
    EXPECT_THROW(content::parseManifest(R"({"main":3})"), std::runtime_error);
    EXPECT_THROW(
        content::parseManifest(R"({"main":"m","name":5})"), std::runtime_error
    );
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
