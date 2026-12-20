#include <gmock/gmock.h>
#include <gtest/gtest.h>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

import std;
import fsio;

namespace fs = std::filesystem;
using fsio::Error;
using fsio::Kind;
using testing::HasSubstr;
using testing::Not;

namespace {
    struct TempDir {
        fs::path path;

        TempDir() {
            static std::atomic<int> counter = 0;
            path = fs::temp_directory_path() /
                   std::format(
                       "fsio_test_{}_{}",
                       std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count(),
                       counter++
                   );
            fs::create_directories(path);
            path = fs::canonical(path);
        }

        ~TempDir() {
            std::error_code ec;
            fs::permissions(path, fs::perms::owner_all, fs::perm_options::add, ec);
            fs::remove_all(path, ec);
        }

        void write(const fs::path& rel, const std::string& s) const {
            fs::create_directories((path / rel).parent_path());
            std::ofstream(path / rel, std::ios::binary) << s;
        }

        std::string read(const fs::path& rel) const {
            std::ifstream in(path / rel, std::ios::binary);
            return {std::istreambuf_iterator<char>(in), {}};
        }
    };

    std::vector<std::string> split(std::string_view rel) {
        std::vector<std::string> out;
        for (auto part : std::views::split(rel, '/'))
            if (!std::ranges::empty(part))
                out.emplace_back(part.begin(), part.end());
        return out;
    }

    fsio::Place inside(const TempDir& d, std::string_view rel) {
        return fsio::Place{
            d.path, split(rel), true, false, "data:/" + std::string(rel)
        };
    }

    fsio::Place raw(const fs::path& p) {
        std::u8string u = p.generic_u8string();
        return fsio::rawPlace(std::string(u.begin(), u.end()));
    }

    template <class T>
    Error errorOf(const fsio::Result<T>& r) {
        EXPECT_FALSE(r.has_value());
        return r ? Error::Io : r.error().error;
    }

    std::vector<std::string> names(const std::vector<fsio::Entry>& entries) {
        std::vector<std::string> out;
        for (const fsio::Entry& e : entries)
            out.push_back(e.name);
        return out;
    }
}

TEST(Fsio, WriteCreatesParentsAndReadsBack) {
    TempDir d;
    ASSERT_TRUE(fsio::write(inside(d, "a/b/c.txt"), "hello"));
    EXPECT_EQ(d.read("a/b/c.txt"), "hello");
    EXPECT_EQ(fsio::read(inside(d, "a/b/c.txt")).value(), "hello");
}

TEST(Fsio, WriteReplacesWithoutLeavingTempFiles) {
    TempDir d;
    d.write("f.txt", "old content that is longer");
    ASSERT_TRUE(fsio::write(inside(d, "f.txt"), "new"));
    EXPECT_EQ(d.read("f.txt"), "new");
    auto entries = fsio::list(inside(d, "")).value();
    EXPECT_EQ(names(entries), std::vector<std::string>{"f.txt"});
}

TEST(Fsio, AppendCreatesAndExtends) {
    TempDir d;
    ASSERT_TRUE(fsio::append(inside(d, "log/a.txt"), "one"));
    ASSERT_TRUE(fsio::append(inside(d, "log/a.txt"), "two"));
    EXPECT_EQ(d.read("log/a.txt"), "onetwo");
}

TEST(Fsio, ReadErrors) {
    TempDir d;
    d.write("dir/x", "");
    EXPECT_EQ(errorOf(fsio::read(inside(d, "missing"))), Error::NotFound);
    EXPECT_EQ(errorOf(fsio::read(inside(d, "dir"))), Error::NotAFile);
    EXPECT_EQ(errorOf(fsio::read(inside(d, ""))), Error::NotAFile);
    EXPECT_EQ(errorOf(fsio::read(inside(d, "dir/x/y"))), Error::NotADirectory);
}

TEST(Fsio, MessagesUseTheShownNameNotTheRealPath) {
    TempDir d;
    auto r = fsio::read(inside(d, "missing.txt"));
    ASSERT_FALSE(r);
    EXPECT_THAT(r.error().message, HasSubstr("data:/missing.txt"));
    EXPECT_THAT(r.error().message, Not(HasSubstr(d.path.string())));
}

TEST(Fsio, ListIsSortedWithKinds) {
    TempDir d;
    d.write("b.txt", "");
    d.write("a/x", "");
    d.write("c.txt", "");
    auto entries = fsio::list(inside(d, "")).value();
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_EQ(entries[0].name, "a");
    EXPECT_EQ(entries[0].kind, Kind::Directory);
    EXPECT_EQ(entries[1].name, "b.txt");
    EXPECT_EQ(entries[1].kind, Kind::File);
    EXPECT_EQ(errorOf(fsio::list(inside(d, "b.txt"))), Error::NotADirectory);
    EXPECT_EQ(errorOf(fsio::list(inside(d, "nope"))), Error::NotFound);
}

TEST(Fsio, StatReportsKindSizeAndTime) {
    TempDir d;
    d.write("f", "12345");
    auto info = fsio::stat(inside(d, "f")).value();
    EXPECT_EQ(info.kind, Kind::File);
    EXPECT_EQ(info.size, 5u);
    auto now = std::chrono::duration_cast<std::chrono::seconds>(
                   std::chrono::system_clock::now().time_since_epoch()
    )
                   .count();
    EXPECT_LE(std::abs(info.modified - now), 60);
    EXPECT_EQ(fsio::stat(inside(d, "")).value().kind, Kind::Directory);
}

TEST(Fsio, MakeDirIsIdempotentButNotOverFiles) {
    TempDir d;
    d.write("file", "");
    EXPECT_TRUE(fsio::makeDir(inside(d, "a/b/c")));
    EXPECT_TRUE(fsio::makeDir(inside(d, "a/b/c")));
    EXPECT_TRUE(fs::is_directory(d.path / "a/b/c"));
    EXPECT_TRUE(fsio::makeDir(inside(d, "")));
    auto r = fsio::makeDir(inside(d, "file"));
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().error, Error::Exists);
}

TEST(Fsio, RenameMovesAndReplaces) {
    TempDir d;
    d.write("a", "A");
    d.write("b", "B");
    ASSERT_TRUE(fsio::rename(inside(d, "a"), inside(d, "b")));
    EXPECT_EQ(d.read("b"), "A");
    EXPECT_FALSE(fs::exists(d.path / "a"));
    auto r = fsio::rename(inside(d, "a"), inside(d, "c"));
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().error, Error::NotFound);
    auto root = fsio::rename(inside(d, ""), inside(d, "x"));
    ASSERT_FALSE(root);
    EXPECT_EQ(root.error().error, Error::Denied);
}

TEST(Fsio, RemoveNeedsRecursiveForNonEmptyAndRefusesRoot) {
    TempDir d;
    d.write("dir/sub/f", "");
    d.write("empty/.keep", "");
    fs::remove(d.path / "empty/.keep");
    auto r = fsio::remove(inside(d, "dir"), false);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().error, Error::NotEmpty);
    EXPECT_TRUE(fsio::remove(inside(d, "empty"), false));
    EXPECT_TRUE(fsio::remove(inside(d, "dir"), true));
    EXPECT_FALSE(fs::exists(d.path / "dir"));
    auto root = fsio::remove(inside(d, ""), true);
    ASSERT_FALSE(root);
    EXPECT_EQ(root.error().error, Error::Denied);
    EXPECT_TRUE(fs::exists(d.path));
    auto fsRoot = fsio::remove(fsio::rawPlace("/"), false);
    ASSERT_FALSE(fsRoot);
    EXPECT_EQ(fsRoot.error().error, Error::Denied);
    EXPECT_EQ(errorOf(fsio::stat(inside(d, "missing"))), Error::NotFound);
}

TEST(Fsio, DotDotInsideRootIsResolvedAndAboveRootIsDenied) {
    TempDir d;
    d.write("a/f", "x");
    fsio::Place p{d.path, {"a", "..", "a", "f"}, true, false, "data:/a/f"};
    EXPECT_EQ(fsio::read(p).value(), "x");
    fsio::Place up{d.path, {"..", "x"}, true, false, "data:/../x"};
    EXPECT_EQ(errorOf(fsio::read(up)), Error::Denied);
}

TEST(Fsio, RawPathsWork) {
    TempDir d;
    ASSERT_TRUE(fsio::write(raw(d.path / "r/f.txt"), "raw"));
    EXPECT_EQ(fsio::read(raw(d.path / "r/f.txt")).value(), "raw");
    auto r = fsio::read(raw(d.path / "missing"));
    ASSERT_FALSE(r);
    EXPECT_THAT(r.error().message, HasSubstr((d.path / "missing").string()));
}

TEST(Fsio, CreateRootMakesTheDataFolder) {
    TempDir d;
    fsio::Place p{d.path / "apps/id/data", {"f"}, true, true, "data:/f"};
    ASSERT_TRUE(fsio::write(p, "v"));
    EXPECT_EQ(d.read("apps/id/data/f"), "v");
    fsio::Place missing{d.path / "nope", {"f"}, true, false, "app:/f"};
    EXPECT_EQ(errorOf(fsio::read(missing)), Error::NotFound);
}

TEST(Fsio, HiddenSubpathsAreDeniedAndUnlisted) {
    TempDir d;
    d.write("apps/other/data/token", "t");
    d.write("config.json", "{}");
    d.write("logs/l.txt", "l");
    d.write("level.json", "ok");
    auto hide = [&](std::string_view rel) {
        fsio::Place p = inside(d, rel);
        p.hidden = {"apps", "config.json", "logs"};
        return p;
    };
    EXPECT_EQ(errorOf(fsio::read(hide("apps/other/data/token"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::read(hide("APPS/other/data/token"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::read(hide("Config.JSON"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::list(hide("logs"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::stat(hide("apps"))), Error::Denied);
    EXPECT_FALSE(fsio::write(hide("apps/new"), "x"));
    EXPECT_FALSE(fsio::remove(hide("apps"), true));
    EXPECT_FALSE(fsio::rename(hide("level.json"), hide("logs/x")));
    EXPECT_EQ(fsio::read(hide("level.json")).value(), "ok");
    auto entries = fsio::list(hide("")).value();
    EXPECT_EQ(names(entries), std::vector<std::string>{"level.json"});
    EXPECT_EQ(d.read("apps/other/data/token"), "t");
    EXPECT_FALSE(fs::exists(d.path / "apps/new"));
}

#ifdef _WIN32
TEST(Fsio, TrailingDotOrSpaceDoesNotBypassHidden) {
    TempDir d;
    d.write("logs/l.txt", "l");
    d.write("config.json", "{}");
    auto hide = [&](std::string_view rel) {
        fsio::Place p = inside(d, rel);
        p.hidden = {"config.json", "logs"};
        return p;
    };
    EXPECT_EQ(errorOf(fsio::read(hide("logs./l.txt"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::read(hide("logs /l.txt"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::read(hide("config.json."))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::read(hide("config.json "))), Error::Denied);
}
#endif

TEST(Fsio, ReadLimitIsAParameter) {
    TempDir d;
    d.write("big", "");
    fs::resize_file(d.path / "big", fsio::kMaxRead + 1);
    EXPECT_EQ(errorOf(fsio::read(inside(d, "big"))), Error::TooLarge);
    EXPECT_EQ(errorOf(fsio::read(inside(d, "big"), 10)), Error::TooLarge);
    auto all = fsio::read(inside(d, "big"), fsio::kNoLimit);
    ASSERT_TRUE(all);
    EXPECT_EQ(all->size(), fsio::kMaxRead + 1);
}

TEST(Fsio, CreatedFoldersAreDepthBounded) {
    TempDir d;
    std::string deep;
    for (std::size_t i = 0; i < fsio::kMaxCreateDepth; ++i)
        deep += "a/";
    EXPECT_TRUE(fsio::makeDir(inside(d, deep)));
    auto mk = fsio::makeDir(inside(d, deep + "b"));
    ASSERT_FALSE(mk);
    EXPECT_EQ(mk.error().error, Error::TooLarge);
    auto w = fsio::write(inside(d, deep + "b/c/f"), "x");
    ASSERT_FALSE(w);
    EXPECT_EQ(w.error().error, Error::TooLarge);
    EXPECT_TRUE(fsio::write(inside(d, deep + "f"), "x"));
    EXPECT_TRUE(fsio::remove(inside(d, "a"), true));
}

namespace {
    // closed는 프로세스 전역: 실패해도 다음 테스트가 거부당하지 않게 복구
    struct ReopenOnExit {
        ~ReopenOnExit() { fsio::reopen(); }
    };
}

TEST(Fsio, ShutdownStopsWaitingAndRejectsLaterJobs) {
    ReopenOnExit reopenAtEnd;
    std::atomic<bool> release = false;
    ASSERT_TRUE(fsio::submit(fsio::Queue::Raw, [&] {
        while (!release)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }));
    auto start = std::chrono::steady_clock::now();
    std::size_t abandoned = fsio::shutdown(std::chrono::milliseconds(200));
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(3));
    EXPECT_EQ(abandoned, 1u);
    EXPECT_FALSE(fsio::submit(fsio::Queue::Contained, [] {}));
    EXPECT_FALSE(fsio::submit(fsio::Queue::Raw, [] {}));
    release = true;
    fsio::reopen();
    std::atomic<bool> ran = false;
    EXPECT_TRUE(fsio::submit(fsio::Queue::Contained, [&] { ran = true; }));
    fsio::drain();
    EXPECT_TRUE(ran);
    EXPECT_EQ(fsio::shutdown(std::chrono::seconds(5)), 0u);
}

#ifndef _WIN32
TEST(Fsio, SymlinkInsideRootIsFollowed) {
    TempDir d;
    d.write("real/f", "via link");
    fs::create_directory_symlink("real", d.path / "alias");
    fs::create_symlink(d.path / "real/f", d.path / "abs");
    EXPECT_EQ(fsio::read(inside(d, "alias/f")).value(), "via link");
    EXPECT_EQ(fsio::read(inside(d, "abs")).value(), "via link");
}

TEST(Fsio, SymlinkLeavingRootIsDenied) {
    TempDir outside;
    outside.write("secret", "s");
    TempDir d;
    fs::create_directory_symlink(outside.path, d.path / "out");
    fs::create_symlink(outside.path / "secret", d.path / "file");
    fs::create_symlink("../../etc", d.path / "rel");
    EXPECT_EQ(errorOf(fsio::read(inside(d, "out/secret"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::read(inside(d, "file"))), Error::Denied);
    EXPECT_EQ(errorOf(fsio::list(inside(d, "rel"))), Error::Denied);
    auto w = fsio::write(inside(d, "out/new"), "x");
    ASSERT_FALSE(w);
    EXPECT_EQ(w.error().error, Error::Denied);
    EXPECT_FALSE(fs::exists(outside.path / "new"));
    auto a = fsio::append(inside(d, "file"), "x");
    ASSERT_FALSE(a);
    EXPECT_EQ(outside.read("secret"), "s");
}

TEST(Fsio, ListReportsLinksAsOther) {
    TempDir d;
    d.write("f", "");
    fs::create_symlink("f", d.path / "link");
    auto entries = fsio::list(inside(d, "")).value();
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].name, "f");
    EXPECT_EQ(entries[1].kind, Kind::Other);
}

TEST(Fsio, WriteKeepsPermissionBits) {
    TempDir d;
    d.write("script.sh", "old");
    fs::permissions(d.path / "script.sh", fs::perms(0750));
    ASSERT_TRUE(fsio::write(inside(d, "script.sh"), "new"));
    EXPECT_EQ(
        fs::status(d.path / "script.sh").permissions() & fs::perms::mask,
        fs::perms(0750)
    );
}

TEST(Fsio, WriteThroughRawSymlinkKeepsTheLink) {
    TempDir d;
    d.write("target.txt", "old");
    fs::create_symlink(d.path / "target.txt", d.path / "link.txt");
    ASSERT_TRUE(fsio::write(raw(d.path / "link.txt"), "new"));
    EXPECT_TRUE(fs::is_symlink(d.path / "link.txt"));
    EXPECT_EQ(d.read("target.txt"), "new");
}

TEST(Fsio, WriteThroughInnerSymlinkKeepsTheLink) {
    TempDir d;
    d.write("target.txt", "old");
    fs::create_symlink("target.txt", d.path / "link.txt");
    ASSERT_TRUE(fsio::write(inside(d, "link.txt"), "new"));
    EXPECT_TRUE(fs::is_symlink(d.path / "link.txt"));
    EXPECT_EQ(d.read("target.txt"), "new");
}

TEST(Fsio, AbsoluteLinkThroughAnAliasOfTheRootIsFollowed) {
    TempDir d;
    TempDir other;
    d.write("real/f", "aliased");
    fs::create_directory_symlink(d.path, other.path / "alias");
    fs::create_symlink(other.path / "alias/real/f", d.path / "abs");
    EXPECT_EQ(fsio::read(inside(d, "abs")).value(), "aliased");
}

TEST(Fsio, TempFileIsNeverWiderThanTheTarget) {
    TempDir d;
    d.write("secret", "s");
    fs::permissions(d.path / "secret", fs::perms(0600));
    std::atomic<bool> done = false;
    std::vector<unsigned> seen;
    std::thread watcher([&] {
        while (!done) {
            std::error_code ec;
            for (auto& e : fs::directory_iterator(d.path, ec)) {
                if (e.path().extension() != ".tmp")
                    continue;
                struct stat st {};
                if (::stat(e.path().c_str(), &st) == 0)
                    seen.push_back(st.st_mode & 0777);
            }
        }
    });
    const std::string big(16 << 20, 'S');
    for (int i = 0; i < 8; ++i)
        ASSERT_TRUE(fsio::write(inside(d, "secret"), big));
    done = true;
    watcher.join();
    for (unsigned mode : seen)
        EXPECT_EQ(mode & 077, 0u) << std::oct << mode;
    EXPECT_EQ(
        fs::status(d.path / "secret").permissions() & fs::perms::mask,
        fs::perms(0600)
    );
}

TEST(Fsio, DeepTreeIsRemovedWithFewDescriptors) {
    TempDir d;
    // fd 한도(256)보다 깊으면 충분. APFS는 깊은 mkdir이 느림
    constexpr int kDepth = 600;
    int cur = ::open(d.path.c_str(), O_RDONLY | O_DIRECTORY);
    ASSERT_GE(cur, 0);
    for (int i = 0; i < kDepth; ++i) {
        ASSERT_EQ(::mkdirat(cur, "a", 0700), 0);
        if (i % 100 == 0) {
            int f = ::openat(cur, "file", O_WRONLY | O_CREAT, 0600);
            ::close(f);
        }
        int next = ::openat(cur, "a", O_RDONLY | O_DIRECTORY);
        ::close(cur);
        ASSERT_GE(next, 0);
        cur = next;
    }
    ::close(cur);

    rlimit saved{};
    ASSERT_EQ(::getrlimit(RLIMIT_NOFILE, &saved), 0);
    rlimit low = saved;
    low.rlim_cur = 256;
    ASSERT_EQ(::setrlimit(RLIMIT_NOFILE, &low), 0);
    auto r = fsio::remove(inside(d, "a"), true);
    ::setrlimit(RLIMIT_NOFILE, &saved);
    EXPECT_TRUE(r) << (r ? "" : r.error().message);
    EXPECT_FALSE(fs::exists(d.path / "a"));
}

TEST(Fsio, FifoIsNotAFileAndDoesNotBlock) {
    TempDir d;
    ASSERT_EQ(::mkfifo((d.path / "pipe").c_str(), 0600), 0);
    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(errorOf(fsio::read(inside(d, "pipe"))), Error::NotAFile);
    auto a = fsio::append(inside(d, "pipe"), "x");
    ASSERT_FALSE(a);
    EXPECT_EQ(a.error().error, Error::NotAFile);
    auto w = fsio::write(inside(d, "pipe"), "x");
    ASSERT_FALSE(w);
    EXPECT_EQ(w.error().error, Error::NotAFile);
    EXPECT_EQ(fsio::stat(inside(d, "pipe")).value().kind, Kind::Other);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(5));
}

TEST(Fsio, DevicesAreNotFiles) {
    EXPECT_EQ(errorOf(fsio::read(fsio::rawPlace("/dev/null"))), Error::NotAFile);
}

TEST(Fsio, ReadOverLimitIsTooLarge) {
    TempDir d;
    d.write("big", "");
    fs::resize_file(d.path / "big", fsio::kMaxRead + 1);
    EXPECT_EQ(errorOf(fsio::read(inside(d, "big"))), Error::TooLarge);
}

TEST(Fsio, RemoveDoesNotFollowSymlinks) {
    TempDir outside;
    outside.write("keep/f", "k");
    TempDir d;
    d.write("tree/own", "");
    fs::create_directory_symlink(outside.path / "keep", d.path / "tree/link");
    fs::create_symlink(outside.path / "keep/f", d.path / "filelink");
    ASSERT_TRUE(fsio::remove(inside(d, "tree"), true));
    ASSERT_TRUE(fsio::remove(inside(d, "filelink"), false));
    EXPECT_FALSE(fs::exists(d.path / "tree"));
    EXPECT_FALSE(fs::is_symlink(d.path / "filelink"));
    EXPECT_EQ(outside.read("keep/f"), "k");

    fs::create_directory_symlink(outside.path / "keep", d.path / "dirlink");
    ASSERT_TRUE(fsio::remove(raw(d.path / "dirlink"), true));
    EXPECT_FALSE(fs::is_symlink(d.path / "dirlink"));
    EXPECT_EQ(outside.read("keep/f"), "k");
}

TEST(Fsio, ReadOnlyFolderIsDenied) {
    if (::geteuid() == 0)
        GTEST_SKIP() << "root ignores permissions";
    TempDir d;
    fs::create_directory(d.path / "ro");
    fs::permissions(d.path / "ro", fs::perms(0500));
    auto w = fsio::write(inside(d, "ro/f"), "x");
    fs::permissions(d.path / "ro", fs::perms(0700));
    ASSERT_FALSE(w);
    EXPECT_EQ(w.error().error, Error::Denied);
}
#endif

TEST(Fsio, ContainedQueueRunsInOrderAndDrainWaits) {
    std::mutex m;
    std::vector<int> order;
    for (int i = 0; i < 50; ++i)
        fsio::submit(fsio::Queue::Contained, [&, i] {
            std::scoped_lock lock(m);
            order.push_back(i);
        });
    fsio::drain();
    std::vector<int> expected(50);
    std::iota(expected.begin(), expected.end(), 0);
    EXPECT_EQ(order, expected);
}

TEST(Fsio, RawQueueDoesNotWaitForContained) {
    std::atomic<bool> release = false;
    std::atomic<bool> rawRan = false;
    fsio::submit(fsio::Queue::Contained, [&] {
        while (!release)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    fsio::submit(fsio::Queue::Raw, [&] { rawRan = true; });
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!rawRan && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    EXPECT_TRUE(rawRan);
    release = true;
    fsio::drain();
}
