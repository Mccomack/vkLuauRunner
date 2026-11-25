#include <gtest/gtest.h>

import std;
import vfs;

namespace fs = std::filesystem;

namespace {
    // root/a/b/file.txt, root/top.txt, outside/secret.txt
    struct Tree {
        fs::path base;

        Tree() {
            static std::atomic<int> counter = 0;
            base = fs::temp_directory_path() /
                   std::format(
                       "vfs_test_{}_{}",
                       std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count(),
                       counter++
                   );

            fs::create_directories(base / "root" / "a" / "b");
            fs::create_directories(base / "outside");

            write(base / "root" / "a" / "b" / "file.txt", "hello");
            write(base / "root" / "top.txt", "top");
            write(base / "outside" / "secret.txt", "secret");
        }

        ~Tree() {
            std::error_code ec;
            fs::remove_all(base, ec);
        }

        fs::path root() const { return base / "root"; }

        static void write(const fs::path& p, const std::string& s) {
            std::ofstream(p) << s;
        }
    };
}

TEST(VFS, StartsAtRoot) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_EQ(vfs.currentPath(), "/");
}

TEST(VFS, RootMustBeDirectory) {
    Tree t;

    EXPECT_THROW(VFS(t.base / "nope"), std::runtime_error);
    EXPECT_THROW(VFS(t.root() / "top.txt"), std::runtime_error);
}

TEST(VFS, MoveToAndParent) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_TRUE(vfs.moveTo("a/b"));
    EXPECT_EQ(vfs.currentPath(), "/a/b");

    EXPECT_TRUE(vfs.moveToParent());
    EXPECT_EQ(vfs.currentPath(), "/a");

    EXPECT_TRUE(vfs.moveToParent());
    EXPECT_EQ(vfs.currentPath(), "/");
}

TEST(VFS, MoveToParentAtRootStays) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_FALSE(vfs.moveToParent());
    EXPECT_EQ(vfs.currentPath(), "/");
}

TEST(VFS, MoveToFailsForMissingOrFile) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_FALSE(vfs.moveTo("missing"));
    EXPECT_FALSE(vfs.moveTo("top.txt"));
    EXPECT_EQ(vfs.currentPath(), "/");
}

TEST(VFS, AbsolutePathIsFromRoot) {
    Tree t;
    VFS vfs(t.root());
    vfs.moveTo("a/b");

    EXPECT_TRUE(vfs.isFile("/top.txt"));
    EXPECT_FALSE(vfs.isFile("top.txt"));
    EXPECT_TRUE(vfs.moveTo("/a"));
    EXPECT_EQ(vfs.currentPath(), "/a");
}

TEST(VFS, RelativeResolvesFromCwd) {
    Tree t;
    VFS vfs(t.root());
    vfs.moveTo("a");

    EXPECT_TRUE(vfs.isFile("b/file.txt"));
    EXPECT_TRUE(vfs.isFile("./b/file.txt"));
    EXPECT_TRUE(vfs.isFile("../top.txt"));
}

TEST(VFS, NormalizesDotsAndSlashes) {
    Tree t;
    VFS vfs(t.root());

    auto r = vfs.resolve("a//./b/../b/file.txt");
    ASSERT_TRUE(r);
    EXPECT_EQ(r->virt, "/a/b/file.txt");
}

TEST(VFS, CannotEscapeWithDotDot) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_FALSE(vfs.resolve("..").has_value());
    EXPECT_FALSE(vfs.resolve("../outside/secret.txt").has_value());
    EXPECT_FALSE(vfs.resolve("a/../../outside/secret.txt").has_value());
    EXPECT_FALSE(vfs.resolve("/../outside/secret.txt").has_value());
    EXPECT_FALSE(vfs.exists("../outside/secret.txt"));
    EXPECT_FALSE(vfs.readFile("../outside/secret.txt").has_value());
}

TEST(VFS, BackslashIsSeparator) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_TRUE(vfs.isFile("a\\b\\file.txt"));
    EXPECT_FALSE(vfs.resolve("..\\outside\\secret.txt").has_value());
}

TEST(VFS, RejectsDriveAndNul) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_FALSE(vfs.resolve("C:/Windows").has_value());
    EXPECT_FALSE(vfs.resolve("C:\\Windows").has_value());
    EXPECT_FALSE(vfs.resolve("a/b:stream").has_value());
    EXPECT_FALSE(vfs.resolve(std::string_view("a\0b", 3)).has_value());
}

TEST(VFS, AbsoluteRealPathIsTreatedAsVirtual) {
    Tree t;
    VFS vfs(t.root());

    std::string real = (t.base / "outside" / "secret.txt").generic_string();

    EXPECT_FALSE(vfs.exists(real));
    EXPECT_FALSE(vfs.readFile(real).has_value());
}

TEST(VFS, SymlinkOutsideIsRejected) {
    Tree t;

    std::error_code ec;
    fs::create_directory_symlink(t.base / "outside", t.root() / "link", ec);
    if (ec)
        GTEST_SKIP() << "cannot create symlink: " << ec.message();

    VFS vfs(t.root());

    EXPECT_FALSE(vfs.resolve("link").has_value());
    EXPECT_FALSE(vfs.resolve("link/secret.txt").has_value());
    EXPECT_FALSE(vfs.readFile("link/secret.txt").has_value());
    EXPECT_FALSE(vfs.moveTo("link"));
}

TEST(VFS, SymlinkInsideIsAllowed) {
    Tree t;

    std::error_code ec;
    fs::create_directory_symlink(t.root() / "a", t.root() / "alias", ec);
    if (ec)
        GTEST_SKIP() << "cannot create symlink: " << ec.message();

    VFS vfs(t.root());

    EXPECT_TRUE(vfs.isFile("alias/b/file.txt"));
}

TEST(VFS, ReadFile) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_EQ(vfs.readFile("a/b/file.txt"), "hello");
    EXPECT_FALSE(vfs.readFile("a/b").has_value());
    EXPECT_FALSE(vfs.readFile("missing.txt").has_value());
}

TEST(VFS, QueriesDistinguishFileAndDirectory) {
    Tree t;
    VFS vfs(t.root());

    EXPECT_TRUE(vfs.exists("a"));
    EXPECT_TRUE(vfs.isDirectory("a"));
    EXPECT_FALSE(vfs.isFile("a"));
    EXPECT_TRUE(vfs.isFile("top.txt"));
    EXPECT_FALSE(vfs.isDirectory("top.txt"));
    EXPECT_FALSE(vfs.exists("missing"));
}

TEST(VFS, ResolveNonexistentInsideRootSucceeds) {
    Tree t;
    VFS vfs(t.root());

    auto r = vfs.resolve("new/file.txt");
    ASSERT_TRUE(r);
    EXPECT_FALSE(vfs.exists("new/file.txt"));
}

TEST(VFS, CopyKeepsIndependentCwd) {
    Tree t;
    VFS a(t.root());
    a.moveTo("a");

    VFS b = a;
    b.moveTo("b");

    EXPECT_EQ(a.currentPath(), "/a");
    EXPECT_EQ(b.currentPath(), "/a/b");
}
