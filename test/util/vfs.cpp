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

TEST(VFS, RootMustBeDirectory) {
    Tree t;

    EXPECT_THROW(VFS(t.base / "nope"), std::runtime_error);
    EXPECT_THROW(VFS(t.root() / "top.txt"), std::runtime_error);
}

TEST(VFS, MoveToAndParent) {
    Tree t;
    VFS vfs(t.root());
    EXPECT_EQ(vfs.currentPath(), "/");

    EXPECT_TRUE(vfs.moveTo("a/b"));
    EXPECT_EQ(vfs.currentPath(), "/a/b");

    EXPECT_TRUE(vfs.moveToParent());
    EXPECT_EQ(vfs.currentPath(), "/a");

    EXPECT_TRUE(vfs.moveToParent());
    EXPECT_EQ(vfs.currentPath(), "/");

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
    EXPECT_EQ(*r, "/a/b/file.txt");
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

namespace {
    // 메모리 백엔드, "/secret" 차단
    class MemoryBackend final : public VFSBackend {
       public:
        std::map<std::string, std::string> files;
        std::set<std::string> dirs{"/"};

        bool contains(const std::string& v) const override {
            return !v.starts_with("/secret");
        }
        bool exists(const std::string& v) const override {
            return contains(v) && (files.contains(v) || dirs.contains(v));
        }
        bool isFile(const std::string& v) const override {
            return contains(v) && files.contains(v);
        }
        bool isDirectory(const std::string& v) const override {
            return contains(v) && dirs.contains(v);
        }
        std::optional<std::string> readFile(const std::string& v
        ) const override {
            if (!isFile(v))
                return std::nullopt;
            return files.at(v);
        }
    };

    std::shared_ptr<MemoryBackend> makeMemory() {
        auto m = std::make_shared<MemoryBackend>();
        m->dirs.insert("/a");
        m->dirs.insert("/a/b");
        m->files["/a/b/file.txt"] = "hello";
        m->files["/secret/key"] = "nope";
        return m;
    }
}

TEST(VFSBackend, CustomBackendIsUsed) {
    VFS vfs(makeMemory());

    EXPECT_TRUE(vfs.moveTo("a/b"));
    EXPECT_EQ(vfs.currentPath(), "/a/b");
    EXPECT_EQ(vfs.readFile("file.txt"), "hello");
    EXPECT_EQ(vfs.readFile("../b/file.txt"), "hello");
    EXPECT_TRUE(vfs.isDirectory("/a"));
    EXPECT_FALSE(vfs.isFile("/a"));
    EXPECT_FALSE(vfs.exists("/missing"));
}

TEST(VFSBackend, BackendCanRefusePaths) {
    VFS vfs(makeMemory());

    EXPECT_FALSE(vfs.resolve("/secret/key").has_value());
    EXPECT_FALSE(vfs.readFile("/secret/key").has_value());
}

TEST(VFSBackend, VfsStillBlocksEscapeBeforeBackend) {
    VFS vfs(makeMemory());

    EXPECT_FALSE(vfs.resolve("..").has_value());
    EXPECT_FALSE(vfs.resolve("/a/../../x").has_value());
}

TEST(VFSBackend, CopiesShareBackendButNotCwd) {
    auto mem = makeMemory();
    VFS a(mem);
    a.moveTo("a");
    VFS b = a;
    b.moveTo("b");

    EXPECT_EQ(a.currentPath(), "/a");
    EXPECT_EQ(b.currentPath(), "/a/b");

    mem->files["/a/new.txt"] = "late";
    EXPECT_EQ(a.readFile("new.txt"), "late");
    EXPECT_EQ(b.readFile("../new.txt"), "late");
}

TEST(VFSBackend, NullBackendThrows) {
    EXPECT_THROW(VFS(std::shared_ptr<const VFSBackend>{}), std::invalid_argument);
}

TEST(VFSBackend, DirBackendCanBeSharedAcrossVfs) {
    Tree t;
    auto dir = std::make_shared<DirBackend>(t.root());
    VFS a(dir);
    VFS b(dir);
    b.moveTo("a");

    EXPECT_EQ(a.readFile("top.txt"), "top");
    EXPECT_EQ(b.readFile("b/file.txt"), "hello");
    EXPECT_EQ(dir->rootPath(), fs::canonical(t.root()));
}

TEST(VFS, MoveToRootAndEmptyPath) {
    Tree t;
    VFS vfs(t.root());
    vfs.moveTo("a/b");

    EXPECT_EQ(vfs.resolve(""), "/a/b");
    EXPECT_EQ(vfs.resolve("."), "/a/b");

    vfs.moveToRoot();
    EXPECT_EQ(vfs.currentPath(), "/");
    EXPECT_EQ(vfs.resolve(""), "/");
    EXPECT_TRUE(vfs.isFile("top.txt"));
}

TEST(DirBackend, RejectsUnnormalizedEscape) {
    Tree t;
    DirBackend dir(t.root());
    std::string real = (t.base / "outside" / "secret.txt").generic_string();

    EXPECT_FALSE(dir.contains("/../outside/secret.txt"));
    EXPECT_FALSE(dir.contains("/a/../../outside"));
    EXPECT_FALSE(dir.contains("/a/b/../../../outside/secret.txt"));
    EXPECT_FALSE(dir.contains("/" + real));
    EXPECT_FALSE(dir.exists("/../outside/secret.txt"));
    EXPECT_FALSE(dir.isFile("/../outside/secret.txt"));
    EXPECT_FALSE(dir.isDirectory("/../outside"));
    EXPECT_FALSE(dir.readFile("/../outside/secret.txt").has_value());
    EXPECT_FALSE(dir.readFile("/" + real).has_value());

    EXPECT_TRUE(dir.contains("/a/../top.txt"));
    EXPECT_EQ(dir.readFile("/a/../top.txt"), "top");
    EXPECT_TRUE(dir.contains("/"));
    EXPECT_TRUE(dir.isDirectory("/"));
}

TEST(DirBackend, RejectsFileSymlinkOutside) {
    Tree t;

    std::error_code ec;
    fs::create_symlink(
        t.base / "outside" / "secret.txt", t.root() / "secretLink", ec
    );
    if (ec)
        GTEST_SKIP() << "cannot create symlink: " << ec.message();

    DirBackend dir(t.root());
    VFS vfs(t.root());

    EXPECT_FALSE(dir.contains("/secretLink"));
    EXPECT_FALSE(dir.readFile("/secretLink").has_value());
    EXPECT_FALSE(vfs.resolve("secretLink").has_value());
    EXPECT_FALSE(vfs.isFile("secretLink"));
    EXPECT_FALSE(vfs.readFile("secretLink").has_value());
}

TEST(DirBackend, PathUnderDirSymlinkOutsideIsRejected) {
    Tree t;

    std::error_code ec;
    fs::create_directory_symlink(
        t.base / "outside", t.root() / "outsideLink", ec
    );
    if (ec)
        GTEST_SKIP() << "cannot create symlink: " << ec.message();

    VFS vfs(t.root());

    EXPECT_FALSE(vfs.resolve("outsideLink/new.txt").has_value());
    EXPECT_FALSE(vfs.resolve("outsideLink/x/y.txt").has_value());
}

TEST(DirBackend, DanglingSymlinkOutsideIsRejected) {
    Tree t;
    fs::path target = t.base / "outside" / "later.txt";

    std::error_code ec;
    fs::create_symlink(target, t.root() / "dangling", ec);
    if (ec)
        GTEST_SKIP() << "cannot create symlink: " << ec.message();

    DirBackend dir(t.root());
    VFS vfs(t.root());

    EXPECT_FALSE(dir.contains("/dangling"));
    EXPECT_FALSE(dir.contains("/dangling/new.txt"));
    EXPECT_FALSE(vfs.resolve("dangling").has_value());
    EXPECT_FALSE(vfs.resolve("dangling/new.txt").has_value());
    EXPECT_FALSE(vfs.exists("dangling"));
    EXPECT_FALSE(vfs.readFile("dangling").has_value());

    Tree::write(target, "late secret");

    EXPECT_FALSE(vfs.resolve("dangling").has_value());
    EXPECT_FALSE(vfs.exists("dangling"));
    EXPECT_FALSE(vfs.readFile("dangling").has_value());
}

TEST(DirBackend, DanglingSymlinkInsideIsRejected) {
    Tree t;

    std::error_code ec;
    fs::create_symlink(t.root() / "later.txt", t.root() / "dangling", ec);
    if (!ec)
        fs::create_directory_symlink(
            t.root() / "laterDir", t.root() / "a" / "d", ec
        );
    if (ec)
        GTEST_SKIP() << "cannot create symlink: " << ec.message();

    DirBackend dir(t.root());
    VFS vfs(t.root());

    EXPECT_FALSE(dir.contains("/dangling"));
    EXPECT_FALSE(vfs.resolve("dangling").has_value());
    EXPECT_FALSE(vfs.resolve("a/d").has_value());
    EXPECT_FALSE(vfs.resolve("a/d/new.txt").has_value());
    EXPECT_FALSE(vfs.moveTo("a/d"));
}

TEST(DirBackend, MissingPlainPathIsStillAllowed) {
    Tree t;
    DirBackend dir(t.root());

    EXPECT_TRUE(dir.contains("/missing"));
    EXPECT_TRUE(dir.contains("/a/missing/new.txt"));
    EXPECT_TRUE(dir.contains("/a/b/file.txt/x"));
    EXPECT_FALSE(dir.exists("/a/missing/new.txt"));
}

TEST(VFSBackend, SharedBackendIsThreadSafe) {
    Tree t;
    auto dir = std::make_shared<DirBackend>(t.root());
    VFS base(dir);

    std::atomic<int> wrong = 0;
    std::vector<std::jthread> workers;
    for (int w = 0; w < 8; w++) {
        workers.emplace_back([base, w, &wrong] {
            VFS vfs = base;
            if (w % 2)
                vfs.moveTo("a");
            const std::string prefix = w % 2 ? "b/" : "a/b/";
            const std::string up = w % 2 ? "../" : "";

            for (int i = 0; i < 500; i++) {
                if (vfs.readFile(prefix + "file.txt") != "hello" ||
                    vfs.readFile(up + "top.txt") != "top" ||
                    vfs.resolve(prefix + "file.txt") != "/a/b/file.txt" ||
                    vfs.resolve(up + "../outside").has_value() ||
                    !vfs.isDirectory(prefix))
                    wrong++;
            }
        });
    }
    workers.clear();

    EXPECT_EQ(wrong.load(), 0);
}

TEST(VFS, RecognizesWindowsReservedNames) {
    for (const char* name :
         {"CON", "nul", "Aux.txt", "prn .luau", "COM1", "lpt9.tar.gz", "CONIN$"})
        EXPECT_TRUE(isWindowsReservedName(name)) << name;
    for (const char* name :
         {"console", "null.luau", "COM", "COM0", "COM10", "lpt", "a.nul", ""})
        EXPECT_FALSE(isWindowsReservedName(name)) << name;
}

TEST(VFS, HiddenSubpathIsNotFoundInAnyCase) {
    Tree t;
    fs::create_directories(t.root() / "apps" / "x" / "data");
    Tree::write(t.root() / "apps" / "x" / "data" / "evil.luau", "return 1");
    VFS vfs(t.root(), {"apps"});

    for (std::string_view p :
         {"/apps/x/data/evil.luau", "/APPS/x/data/evil.luau", "apps",
          "a/../apps/x/data/evil.luau"}) {
        EXPECT_FALSE(vfs.isFile(p)) << p;
        EXPECT_FALSE(vfs.readFile(p)) << p;
        EXPECT_FALSE(vfs.resolve(p)) << p;
    }
    EXPECT_EQ(vfs.readFile("/top.txt"), "top");
    EXPECT_TRUE(vfs.isDirectory("/a"));
}

#ifndef _WIN32
TEST(VFS, LinkIntoHiddenSubpathIsNotFound) {
    Tree t;
    fs::create_directories(t.root() / "apps");
    Tree::write(t.root() / "apps" / "f.luau", "x");
    fs::create_directory_symlink(t.root() / "apps", t.root() / "alias");
    VFS vfs(t.root(), {"apps"});
    EXPECT_FALSE(vfs.isFile("/alias/f.luau"));
    EXPECT_FALSE(vfs.readFile("/alias/f.luau"));
}

TEST(VFS, AbsoluteLinkThroughAnAliasOfTheRootIsRead) {
    Tree t;
    Tree::write(t.root() / "real.luau", "real");
    // 루트를 다른 경로로 가리키는 링크: /tmp -> /private/tmp와 같은 상황
    fs::create_directory_symlink(t.root(), t.base / "alias");
    fs::create_symlink(t.base / "alias" / "real.luau", t.root() / "main.luau");
    VFS vfs(t.base / "alias");
    EXPECT_EQ(vfs.readFile("/main.luau"), "real");
}
#endif

TEST(VFS, ReadsFilesLargerThanTheFsLimit) {
    Tree t;
    fs::path big = t.root() / "big.bin";
    Tree::write(big, "");
    fs::resize_file(big, (std::uintmax_t{64} << 20) + 1);
    VFS vfs(t.root());
    auto data = vfs.readFile("/big.bin");
    ASSERT_TRUE(data);
    EXPECT_EQ(data->size(), (std::size_t{64} << 20) + 1);
}
