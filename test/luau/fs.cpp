#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif
import std;
import luau;
import content;
import fsio;
import vfs;

using namespace std::chrono_literals;
using luau::Capability;
using testing::HasSubstr;
using testing::Not;

namespace fs = std::filesystem;

namespace {
    std::string strip(const std::string& s) {
        static const std::regex prefix(R"(\d{4}-\d\d-\d\dT[\d:.]+Z \[[^\]]*\]: )");
        std::string out = std::regex_replace(s, prefix, "");
        std::ranges::replace(out, '\t', ' ');
        return out;
    }

    std::string generic(const fs::path& p) {
        std::u8string u = p.generic_u8string();
        return std::string(u.begin(), u.end());
    }

    struct TempDir {
        fs::path path;

        explicit TempDir(std::string_view tag) {
            static std::atomic<int> counter = 0;
            path = fs::temp_directory_path() /
                   std::format(
                       "fs_luau_{}_{}_{}",
                       tag,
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

    int record(lua_State* L) {
        auto* log = static_cast<std::vector<std::string>*>(
            lua_tolightuserdata(L, lua_upvalueindex(1))
        );
        log->emplace_back(luaL_checkstring(L, 1));
        return 0;
    }

    constexpr Capability kEverything = luau::kAllCapabilities;

    struct Fixture {
        TempDir app{"app"};
        TempDir data{"data"};
        TempDir outside{"outside"};
        fs::path dataRoot = data.path / "apps" / "test.app" / "data";
        std::vector<std::string> log;
        std::vector<std::string> vfsHidden;
        std::unique_ptr<luau::State> main;
        std::vector<luau::Environment> scripts;

        explicit Fixture(Capability caps = kEverything, bool withId = true) {
            luau::library::setFsRoots(
                {app.path,
                 withId ? std::optional(dataRoot) : std::optional<fs::path>()}
            );
            luau::TaskScheduler::getInstance().drain();
            main = std::make_unique<luau::State>(caps);
            lua_State* L = *main;
            luau::global::registerDefaultFunctions(L);
            luau::library::registerDefaultLibraries(L);
            lua_pushlightuserdata(L, &log);
            lua_pushcclosure(L, record, "record", 1);
            lua_setglobal(L, "record");
            luau::sandbox(*main);
        }

        ~Fixture() {
            pump(5s);
            scripts.clear();
            main.reset();
            fsio::drain();
            luau::library::setFsRoots({});
        }

        std::string expand(std::string src) const {
            for (auto [key, value] :
                 {std::pair{"OUT", generic(outside.path)},
                  std::pair{"DATA", generic(dataRoot)},
                  std::pair{"APP", generic(app.path)}}) {
                std::string token = std::string("$") + key;
                for (std::size_t at; (at = src.find(token)) != std::string::npos;)
                    src.replace(at, token.size(), value);
            }
            return src;
        }

        std::string start(const std::string& src) {
            luau::Environment& env = scripts.emplace_back(*main);
            luau::sandbox(env);
            env.envData->vfs = std::make_shared<VFS>(app.path, vfsHidden);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, expand(src));
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return strip(testing::internal::GetCapturedStdout());
        }

        std::string error(const std::string& src) {
            try {
                start(src);
                pump();
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 10s) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (std::chrono::steady_clock::now() < end) {
                s.drain();
                if (luau::library::fsPendingOps() == 0 && !s.hasPending())
                    break;
                s.waitUntil(std::min(end, std::chrono::steady_clock::now() + 2ms));
            }
            return strip(testing::internal::GetCapturedStdout());
        }

        std::string run(const std::string& src) {
            std::string out = start(src);
            return out + pump();
        }

        bool waitLog(std::size_t n) {
            auto deadline = std::chrono::steady_clock::now() + 10s;
            auto& s = luau::TaskScheduler::getInstance();
            while (log.size() < n) {
                if (std::chrono::steady_clock::now() >= deadline)
                    return false;
                s.waitUntil(std::min(deadline, std::chrono::steady_clock::now() + 5ms));
                s.drain();
            }
            return true;
        }
    };

    // 스크립트를 코루틴 안에서 실행: 오류는 출력으로
    std::string spawned(std::string_view body) {
        return std::format(
            "task.spawn(function() local ok, e = pcall(function() {} end) "
            "if not ok then print('error: ' .. tostring(e)) end end)",
            body
        );
    }
}

TEST(Fs, DataMethodsRoundTrip) {
    Fixture f;
    EXPECT_EQ(
        f.run(spawned(R"(
            print(Fs.Data:WriteAsync("notes/a.txt", "hello"))
            print(Fs.Data:AppendAsync("notes/a.txt", " world"))
            print(Fs.Data:ReadAsync("notes/a.txt"))
            print(Fs.Data:WriteAsync("b.bin", buffer.fromstring("bytes")))
            print(Fs.Data:MakeDirAsync("empty/inner"))
            print(Fs.Data:MakeDirAsync("empty/inner"))
            local list = Fs.Data:ListAsync()
            for _, e in list do print(e.Name, e.Kind) end
            local info = Fs.Data:StatAsync("notes/a.txt")
            print(info.Kind, info.Size, type(info.Modified))
            print(Fs.Data:RenameAsync("b.bin", "notes/c.bin"))
            for _, e in Fs.Data:ListAsync("notes") do print(e.Name) end
            print(Fs.Data:RemoveAsync("notes"))
            print(Fs.Data:RemoveAsync("notes", { Recursive = true }))
            print(Fs.Data:ReadAsync("notes/a.txt"))
        )")),
        "true\n"
        "true\n"
        "hello world\n"
        "true\n"
        "true\n"
        "true\n"
        "b.bin Enum.FsKind.File\n"
        "empty Enum.FsKind.Directory\n"
        "notes Enum.FsKind.Directory\n"
        "Enum.FsKind.File 11 number\n"
        "true\n"
        "a.txt\n"
        "c.bin\n"
        "false Enum.FsError.NotEmpty data:/notes: directory is not empty\n"
        "true\n"
        "nil Enum.FsError.NotFound data:/notes/a.txt: No such file or directory\n"
    );
    EXPECT_FALSE(fs::exists(f.dataRoot / "notes"));
}

TEST(Fs, DataFolderIsCreatedLazilyUnderTheId) {
    Fixture f;
    EXPECT_FALSE(fs::exists(f.dataRoot));
    EXPECT_EQ(f.run(spawned(R"(print(Fs.Data:WriteAsync("x", "1")))")), "true\n");
    EXPECT_EQ(f.data.read("apps/test.app/data/x"), "1");
}

TEST(Fs, ErrorMessagesDoNotLeakRealPaths) {
    Fixture f;
    std::string out = f.run(spawned(R"(
        print(Fs.Data:ReadAsync("missing"))
        print(Fs.App:ReadAsync("missing"))
        print(Fs.Data:ReadAsync("../x"))
    )"));
    EXPECT_THAT(out, HasSubstr("data:/missing"));
    EXPECT_THAT(out, HasSubstr("app:/missing"));
    EXPECT_THAT(out, Not(HasSubstr(generic(f.data.path))));
    EXPECT_THAT(out, Not(HasSubstr(generic(f.app.path))));
}

TEST(Fs, AppIsReadOnly) {
    Fixture f;
    f.app.write("levels/1.json", "{}");
    EXPECT_EQ(
        f.run(spawned(R"(
            print(Fs.App:ReadAsync("levels/1.json"))
            print(Fs:ReadAsync("app:/levels/1.json"))
            for _, e in Fs.App:ListAsync("levels") do print(e.Name) end
            print(Fs.App:WriteAsync("levels/1.json", "x"))
            print(Fs:AppendAsync("app:/levels/1.json", "x"))
            print(Fs.App:MakeDirAsync("new"))
            print(Fs.App:RemoveAsync("levels", { Recursive = true }))
            Fs.Data:WriteAsync("d", "1")
            print(Fs:RenameAsync("data:/d", "app:/d"))
            print(Fs:RenameAsync("app:/levels/1.json", "data:/1.json"))
        )")),
        "{}\n"
        "{}\n"
        "1.json\n"
        "false Enum.FsError.Denied app:/levels/1.json: app:/ is read-only\n"
        "false Enum.FsError.Denied app:/levels/1.json: app:/ is read-only\n"
        "false Enum.FsError.Denied app:/new: app:/ is read-only\n"
        "false Enum.FsError.Denied app:/levels: app:/ is read-only\n"
        "false Enum.FsError.Denied app:/d: app:/ is read-only\n"
        "false Enum.FsError.Denied app:/levels/1.json: app:/ is read-only\n"
    );
    EXPECT_EQ(f.app.read("levels/1.json"), "{}");
    EXPECT_FALSE(fs::exists(f.app.path / "new"));
}

TEST(Fs, FsTakesAbsoluteAndPrefixedPaths) {
    Fixture f;
    f.outside.write("in.txt", "outside");
    EXPECT_EQ(
        f.run(spawned(R"(
            print(Fs:ReadAsync("$OUT/in.txt"))
            print(Fs:WriteAsync("$OUT/sub/out.txt", "raw"))
            print(Fs:WriteAsync("data:/p.txt", "prefixed"))
            print(Fs.Data:ReadAsync("p.txt"))
            print(Fs:ReadAsync("data:/p.txt"))
            print(Fs:RenameAsync("data:/p.txt", "$OUT/moved.txt"))
            print(Fs:ReadAsync("$OUT/moved.txt"))
            print(Fs:StatAsync("$OUT").Kind)
            print(#Fs:ListAsync("$OUT"))
            print(Fs:RemoveAsync("$OUT/sub", { Recursive = true }))
            print(Fs:MakeDirAsync("$OUT/made/deep"))
        )")),
        "outside\n"
        "true\n"
        "true\n"
        "prefixed\n"
        "prefixed\n"
        "true\n"
        "prefixed\n"
        "Enum.FsKind.Directory\n"
        "3\n"
        "true\n"
        "true\n"
    );
    EXPECT_EQ(f.outside.read("moved.txt"), "prefixed");
    EXPECT_FALSE(fs::exists(f.outside.path / "sub"));
    EXPECT_TRUE(fs::is_directory(f.outside.path / "made/deep"));
}

TEST(Fs, DotDotIsNormalizedInsideAndDeniedOutside) {
    Fixture f;
    EXPECT_EQ(
        f.run(spawned(R"(
            print(Fs.Data:WriteAsync("a/../b/./c.txt", "x"))
            print(Fs.Data:ReadAsync("b/c.txt"))
            print(Fs.Data:ReadAsync("../outside"))
            print(Fs:WriteAsync("data:/a/../../x", "x"))
            print(Fs.App:ReadAsync("../../etc/passwd"))
        )")),
        "true\n"
        "x\n"
        "nil Enum.FsError.Denied data:/../outside: leaves data:/\n"
        "false Enum.FsError.Denied data:/a/../../x: leaves data:/\n"
        "nil Enum.FsError.Denied app:/../../etc/passwd: leaves app:/\n"
    );
}

#ifndef _WIN32
TEST(Fs, SymlinkEscapeIsDenied) {
    Fixture f;
    f.outside.write("secret", "s");
    fs::create_directories(f.dataRoot);
    fs::create_directory_symlink(f.outside.path, f.dataRoot / "out");
    fs::create_directory_symlink(f.outside.path, f.app.path / "out");
    EXPECT_EQ(
        f.run(spawned(R"(
            print(Fs.Data:ReadAsync("out/secret"))
            print(Fs.Data:WriteAsync("out/new", "x"))
            print(Fs.App:ReadAsync("out/secret"))
            print(Fs.Data:RemoveAsync("out", { Recursive = true }))
        )")),
        "nil Enum.FsError.Denied data:/out/secret: leaves the allowed folder\n"
        "false Enum.FsError.Denied data:/out/new: leaves the allowed folder\n"
        "nil Enum.FsError.Denied app:/out/secret: leaves the allowed folder\n"
        "true\n"
    );
    EXPECT_FALSE(fs::exists(f.outside.path / "new"));
    EXPECT_EQ(f.outside.read("secret"), "s");
    EXPECT_FALSE(fs::is_symlink(f.dataRoot / "out"));
}
#endif

TEST(Fs, MisuseThrows) {
    Fixture f;
    struct Case {
        const char* call;
        const char* message;
    };
    const Case cases[] = {
        {"Fs:ReadAsync('./save.json')",
         "relative path './save.json'. use 'data:/save.json', Fs.Data, or an "
         "absolute path (Path.Resolve)"},
        {"Fs:ReadAsync('save.json')", "relative path 'save.json'"},
        {"Fs:ReadAsync('')", "relative path ''"},
        {"Fs:ListAsync()", "path must be a string"},
        {"Fs.Data:ReadAsync('/abs')", "Fs.Data:ReadAsync: takes a path relative to data:/"},
        {"Fs.App:ReadAsync('data:/x')", "Fs.App:ReadAsync: takes a path relative to app:/"},
        {"Fs:ReadAsync('foo:/x')", "unknown path prefix in 'foo:/x'"},
        {"Fs:ReadAsync('data:a')", "'data:a' needs '/' after the prefix: 'data:/a'"},
        {"Fs.Data:ReadAsync(1)", "path must be a string"},
        {"Fs.Data:WriteAsync('x', 1)", "data must be a string or a buffer"},
        {"Fs.Data:RemoveAsync('x', { Recursiv = true })", "unknown option 'Recursiv'"},
        {"Fs.Data:RemoveAsync('x', { Recursive = 1 })", "Recursive must be a boolean"},
        {"Fs.Data:RemoveAsync('x', 5)", "options must be a table"},
        {"Fs.Data.ReadAsync('x')", "call it with ':'"},
        {"Fs.Data:ReadAsync('a\\0b')", "must not contain NUL"},
        {"Fs.Data:Path('../x')", "leaves data:/"},
        {"Fs.Data:Path('/x')", "takes a path relative to data:/"},
        {"local _ = Fs.Nope", "'Nope' is not a valid member of Fs"},
        {"local _ = Fs.Data.App", "'App' is not a valid member of Fs.Data"},
        {"Fs.Data.Path(Fs, 'x')", "call it on Fs.App or Fs.Data"},
    };
    for (const Case& c : cases)
        EXPECT_THAT(f.run(spawned(c.call)), HasSubstr(c.message)) << c.call;
}

TEST(Fs, ObjectsAreReadOnly) {
    Fixture f;
    for (const char* assign :
         {"Fs.App = 1", "Fs.Data.ReadAsync = nil", "Fs.HomePath = 'x'"})
        EXPECT_THAT(f.error(assign), HasSubstr("Fs is read-only")) << assign;
    EXPECT_EQ(f.run("print(Fs, Fs.App, Fs.Data, Fs.Data == Fs.Data)"), "Fs Fs.App Fs.Data true\n");
}

TEST(Fs, NotYieldableThrowsBeforeStarting) {
    Fixture f;
    EXPECT_THAT(
        f.run(R"(
            local ok, e = pcall(table.sort, {1, 2}, function()
                Fs.Data:WriteAsync("never.txt", "x")
                return true
            end)
            print(e)
        )"),
        HasSubstr("Fs.Data:WriteAsync: cannot yield from here")
    );
    EXPECT_FALSE(fs::exists(f.dataRoot / "never.txt"));
}

TEST(Fs, DefaultBundleHasStorageButNotRawAccess) {
    Fixture f(luau::kDefaultCapabilities);
    f.outside.write("x", "x");
    EXPECT_EQ(
        f.run(spawned(R"(print(Fs.Data:WriteAsync("ok", "1"), Fs.App:Path("a")))")),
        "true app:/a\n"
    );
    for (const char* call :
         {"Fs:ReadAsync('$OUT/x')",
          "Fs:ListAsync('$OUT')",
          "Fs:StatAsync('$OUT/x')",
          "local _ = Fs.HomePath",
          "local _ = Fs.TempPath"})
        EXPECT_THAT(f.run(spawned(call)), HasSubstr("permission: \"fs-read\""))
            << call;
    for (const char* call :
         {"Fs:WriteAsync('$OUT/x', 'y')",
          "Fs:AppendAsync('$OUT/x', 'y')",
          "Fs:MakeDirAsync('$OUT/d')",
          "Fs:RemoveAsync('$OUT/x')",
          "Fs:RenameAsync('data:/ok', '$OUT/y')"})
        EXPECT_THAT(f.run(spawned(call)), HasSubstr("permission: \"fs-write\""))
            << call;
    EXPECT_EQ(f.outside.read("x"), "x");
    EXPECT_FALSE(fs::exists(f.outside.path / "y"));
}

TEST(Fs, StorageIsNeededForAppAndData) {
    Fixture f(kEverything & ~Capability::eStorage);
    f.app.write("a", "a");
    for (const char* call :
         {"Fs.Data:ReadAsync('x')",
          "Fs.App:ReadAsync('a')",
          "Fs:ReadAsync('data:/x')",
          "Fs:ReadAsync('app:/a')",
          "Fs:RenameAsync('$OUT/a', 'data:/a')"})
        EXPECT_THAT(f.run(spawned(call)), HasSubstr("permission: \"storage\""))
            << call;
}

TEST(Fs, FsReadAloneCannotWrite) {
    Fixture f(luau::kDefaultCapabilities | Capability::eFsRead);
    f.outside.write("x", "x");
    std::string out = f.run(spawned(R"(
        print(Fs:ReadAsync("$OUT/x"))
        print(type(Fs.HomePath), type(Fs.TempPath))
        print(Fs:WriteAsync("$OUT/x", "y"))
    )"));
    EXPECT_THAT(out, HasSubstr("x\nstring string\n"));
    EXPECT_THAT(out, HasSubstr("permission: \"fs-write\""));
    EXPECT_EQ(f.outside.read("x"), "x");
}

TEST(Fs, HomeAndTempPathsAreAbsolute) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(print(Path.IsAbsolute(Fs.HomePath), Path.IsAbsolute(Fs.TempPath)))"),
        "true true\n"
    );
}

TEST(Fs, HandleInNarrowerWorkerIsBlocked) {
    Fixture f;
    f.app.write(
        "w.luau",
        "local ok, e = pcall(function() return Fs.Data:ReadAsync('x') end) "
        "Parent:Send(tostring(e))"
    );
    f.app.write(
        "ok.luau",
        "Fs.Data:WriteAsync('from-worker', 'w') "
        "Parent:Send(Fs.Data:ReadAsync('from-worker') .. ' ' .. Path.Name('a/b'))"
    );
    f.start(
        "Worker.new('w', { Permissions = { 'worker' } }).OnMessage:Connect(record)"
    );
    ASSERT_TRUE(f.waitLog(1));
    EXPECT_THAT(f.log[0], HasSubstr("permission: \"storage\""));
    f.start("Worker.new('ok').OnMessage:Connect(record)");
    ASSERT_TRUE(f.waitLog(2));
    EXPECT_EQ(f.log[1], "w b");
}

TEST(Fs, PackageCannotUseStorage) {
    Fixture f;
    f.app.write(
        "node_modules/@me/pkg/init.luau",
        "local ok, e = pcall(function() return Fs.Data:ReadAsync('x') end) "
        "return tostring(e)"
    );
    EXPECT_THAT(
        f.run(spawned("print(require('@me/pkg'))")),
        HasSubstr("permission: \"storage\"")
    );
}

TEST(Fs, MissingIdExplainsHowToFixIt) {
    Fixture f(kEverything, false);
    for (const char* call :
         {"Fs.Data:ReadAsync('x')", "Fs:WriteAsync('data:/x', 'y')"})
        EXPECT_THAT(
            f.run(spawned(call)), HasSubstr("add \"id\" to app.json")
        ) << call;
    EXPECT_EQ(f.run(spawned("print(Fs.Data:Path('x'))")), "data:/x\n");
}

TEST(Fs, PathMethodNormalizes) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            print(Fs.Data:Path("notes/a.md"))
            print(Fs.Data:Path("./x/../y"))
            print(Fs.App:Path(""))
        )"),
        "data:/notes/a.md\n"
        "data:/y\n"
        "app:/\n"
    );
}

TEST(Fs, WritesApplyInSpawnOrder) {
    Fixture f;
    f.run(R"(
        for i = 1, 30 do
            task.spawn(function() Fs.Data:AppendAsync("order.txt", tostring(i) .. ",") end)
        end
        task.spawn(function() Fs.Data:WriteAsync("last.txt", "first") end)
        task.spawn(function() Fs.Data:WriteAsync("last.txt", "second") end)
    )");
    std::string expected;
    for (int i = 1; i <= 30; ++i)
        expected += std::format("{},", i);
    EXPECT_EQ(f.data.read("apps/test.app/data/order.txt"), expected);
    EXPECT_EQ(f.data.read("apps/test.app/data/last.txt"), "second");
}

TEST(Fs, WriteSurvivesTaskCancel) {
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local th = task.spawn(function()
                Fs.Data:WriteAsync("kept.txt", "kept")
                print("resumed")
            end)
            task.cancel(th)
        )"),
        ""
    );
    EXPECT_EQ(f.data.read("apps/test.app/data/kept.txt"), "kept");
    EXPECT_EQ(luau::library::fsPendingOps(), 0u);
}

TEST(Fs, WriteSurvivesStateClose) {
    Fixture f;
    f.start(R"(
        for i = 1, 20 do
            task.spawn(function() Fs.Data:WriteAsync("closed" .. i, "v") end)
        end
    )");
    f.scripts.clear();
    f.main.reset();
    fsio::drain();
    for (int i = 1; i <= 20; ++i)
        EXPECT_EQ(f.data.read(std::format("apps/test.app/data/closed{}", i)), "v");
}

TEST(Fs, PendingOpKeepsTheSchedulerBusy) {
    Fixture f;
    f.start(spawned(R"(Fs.Data:WriteAsync("busy", "x"))"));
    EXPECT_TRUE(luau::TaskScheduler::getInstance().hasPending());
    f.pump();
    EXPECT_EQ(luau::library::fsPendingOps(), 0u);
}

TEST(Fs, PathHelpers) {
    Fixture f(Capability::eNone);
    EXPECT_EQ(
        f.run(R"(
            print(Path.Join("data:/a", "b"), Path.Join("a/", "b", "c.txt"), Path.Join("a", "../../b"))
            print(Path.Join("data:/", "b"), Path.Join("", "x"))
            print(Path.Parent("data:/a"), Path.Parent("data:/a/b/"), Path.Parent("/a/b"), Path.Parent("/a"), Path.Parent("/"), Path.Parent("a") == "")
            print(Path.Name("data:/a/b.txt"), Path.Name("/x/y/"), Path.Name("/") == "")
            print(Path.Extension("a/b.luau"), Path.Extension("a/.bashrc") == "", Path.Extension("a.tar.gz"), Path.Extension("noext") == "")
            print(Path.IsAbsolute("/a"), Path.IsAbsolute("a"), Path.IsAbsolute("data:/a"))
            print(Path.Resolve("/x/y"), Path.Resolve("data:/q"), Path.Resolve("app:/r"))
            print(Path.Resolve("./a/../b"))
        )"),
        "data:/a/b a/b/c.txt ../b\n"
        "data:/b x\n"
        "data:/ data:/a /a / / true\n"
        "b.txt y true\n"
        ".luau true .gz true\n"
        "true false false\n"
        "/x/y data:/q app:/r\n" +
            generic(fs::current_path() / "b") + "\n"
    );
    EXPECT_THAT(f.error("Path.Join()"), HasSubstr("at least one path"));
    EXPECT_THAT(f.error("Path.Name(1)"), HasSubstr("must be a string"));
}

TEST(Fs, PathJoinKeepsTheBase) {
    Fixture f(Capability::eNone);
    EXPECT_EQ(
        f.run(R"(
            print(Path.Join("a", "b"), Path.Join("data:/a", "../b"), Path.Join("a", "", "b"))
            print(Path.Join("/x/y", "../z"), Path.Join("app:/a/b", "..", "c"), Path.Join("a", ".."))
        )"),
        "a/b data:/b a/b\n"
        "/x/z app:/a/c .\n"
    );
    for (const char* call :
         {"Path.Join('a', '/abs')",
          "Path.Join('data:/a', 'app:/b')",
          "Path.Join('/x', 'data:/y')",
          "Path.Join('a', 'data:b')"})
        EXPECT_THAT(f.error(call), HasSubstr("use Path.Resolve")) << call;
    for (const char* call :
         {"Path.Join('data:/a', '../../x')",
          "Path.Join('app:/', '..')",
          "Path.Join('/a', '../../b')",
          "Path.Join('data:/a/..', '..')"})
        EXPECT_THAT(f.error(call), HasSubstr("goes above the root")) << call;
}

TEST(Fs, JoinWithUntrustedPieceNeverLeavesData) {
    Fixture f;
    const char* attacks[] = {
        "/etc/x", "../../x", "data:/../x", "app:/x", "data:x", "../saves/../../x",
        "a/../../../x", "..\\\\..\\\\x", "./../../x",
    };
    for (const char* attack : attacks) {
        std::string out = f.run(std::format(
            R"(local ok, p = pcall(Path.Join, Fs.Data:Path("saves"), "{}")
            print(ok and p or "rejected"))",
            attack
        ));
        if (out != "rejected\n") {
            EXPECT_TRUE(out.starts_with("data:/")) << attack << " -> " << out;
            std::string_view path = std::string_view(out).substr(6);
            path.remove_suffix(1);
            for (auto part : std::views::split(path, '/'))
                EXPECT_NE(std::string_view(part.begin(), part.end()), "..")
                    << attack << " -> " << out;
        }
    }
}

TEST(Fs, AppCannotSeeOtherAppsDataOrRequireIt) {
    Fixture f;
    f.app.write("apps/victim.app/data/token.txt", "token");
    f.app.write("config.json", "{}");
    f.app.write("logs/a.log", "log");
    f.app.write("main.luau", "");
    luau::library::setFsRoots(
        {f.app.path,
         f.app.path / "apps" / "test.app" / "data",
         {"apps", "config.json", "logs"}}
    );
    f.vfsHidden = {"apps"};
    std::string out = f.run(spawned(R"(
        print(Fs.App:ReadAsync("apps/victim.app/data/token.txt"))
        print(Fs:ReadAsync("app:/config.json"))
        print(Fs.App:ListAsync("logs"))
        for _, e in Fs.App:ListAsync() do print(e.Name) end
        print(Fs.Data:WriteAsync("evil.luau", "return 'pwned'"))
        print(pcall(require, "./apps/test.app/data/evil"))
    )"));
    EXPECT_THAT(out, HasSubstr(
        "nil Enum.FsError.Denied app:/apps/victim.app/data/token.txt: not accessible\n"
        "nil Enum.FsError.Denied app:/config.json: not accessible\n"
        "nil Enum.FsError.Denied app:/logs: not accessible\n"
        "main.luau\n"
        "true\n"
        "false"
    ));
    EXPECT_THAT(out, Not(HasSubstr("pwned")));
    EXPECT_EQ(f.app.read("apps/test.app/data/evil.luau"), "return 'pwned'");
}

TEST(Fs, NormalLayoutIsUnaffectedByHiding) {
    Fixture f;
    f.app.write("apps/readme.txt", "content's own apps folder");
    EXPECT_EQ(
        f.run(spawned(R"(print(Fs.App:ReadAsync("apps/readme.txt")))")),
        "content's own apps folder\n"
    );
}

namespace {
    // 막는 동안 Contained 큐가 쌓임. 소멸 때 풀어줌
    struct BlockedQueue {
        std::atomic<bool> released = false;

        BlockedQueue() {
            fsio::submit(fsio::Queue::Contained, [this] {
                while (!released)
                    std::this_thread::sleep_for(1ms);
            });
        }

        ~BlockedQueue() { released = true; }
    };
}

TEST(Fs, QueuedOpCountIsCapped) {
    Fixture f;
    {
        BlockedQueue blocked;
        f.start(R"(
            tooLarge = 0
            for i = 1, 1030 do
                task.spawn(function()
                    local ok, e = Fs.Data:AppendAsync("many.txt", "x")
                    if e == Enum.FsError.TooLarge then tooLarge += 1 end
                end)
            end
            task.delay(0.2, function() print("refused", tooLarge) end)
        )");
        EXPECT_THAT(f.pump(1s), HasSubstr("refused 6"));
    }
    f.pump();
    EXPECT_EQ(f.data.read("apps/test.app/data/many.txt").size(), 1024u);
}

TEST(Fs, QueuedBytesAndSinglePayloadAreCapped) {
    Fixture f;
    std::string out;
    {
        BlockedQueue blocked;
        f.start(R"(
            local big = buffer.create(60 * 1024 * 1024)
            for i = 1, 5 do
                task.spawn(function()
                    local ok, e, m = Fs.Data:WriteAsync("big" .. i, big)
                    if not ok then print(i, e, m) end
                end)
            end
            task.spawn(function()
                print("huge", Fs.Data:WriteAsync("huge", buffer.create(64 * 1024 * 1024 + 1)))
            end)
        )");
        out = f.pump(300ms);
    }
    out += f.pump();
    EXPECT_THAT(out, HasSubstr("5 Enum.FsError.TooLarge too many pending file operations"));
    EXPECT_THAT(out, HasSubstr("huge false Enum.FsError.TooLarge data larger than 64MB"));
    for (int i = 1; i <= 4; ++i)
        EXPECT_TRUE(fs::exists(f.dataRoot / std::format("big{}", i)));
    EXPECT_FALSE(fs::exists(f.dataRoot / "big5"));
    EXPECT_FALSE(fs::exists(f.dataRoot / "huge"));
}

namespace {
    // closed는 프로세스 전역: 실패해도 다음 테스트가 거부당하지 않게 복구
    struct ReopenOnExit {
        ~ReopenOnExit() { fsio::reopen(); }
    };
}

TEST(Fs, QuitStopsWorkerFloodWithinTheDeadline) {
    ReopenOnExit reopenAtEnd;
    Fixture f;
    f.app.write(
        "flood.luau",
        "for i = 1, 64 do task.spawn(function() while true do "
        "Fs.Data:AppendAsync('log' .. (i % 4), 'x') end end) end"
    );
    f.start("Worker.new('flood')");
    auto until = std::chrono::steady_clock::now() + 5s;
    while (luau::library::fsPendingOps() == 0 &&
           std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(1ms);
    EXPECT_GT(luau::library::fsPendingOps(), 0u);

    auto start = std::chrono::steady_clock::now();
    luau::worker::closeWorkers(*f.main);
    std::size_t abandoned = fsio::shutdown(5s);
    EXPECT_EQ(abandoned, 0u);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 6s);

    EXPECT_EQ(
        f.run(spawned(R"(print(Fs.Data:WriteAsync("late", "x")))")),
        "false Enum.FsError.Io file system is shutting down\n"
    );
}

TEST(Fs, MakeDirTooDeepIsTooLarge) {
    Fixture f;
    EXPECT_THAT(
        f.run(spawned(R"(print(Fs.Data:MakeDirAsync(string.rep("a/", 300) .. "leaf")))")),
        HasSubstr("false Enum.FsError.TooLarge")
    );
}

namespace {
    // Fixture의 data.path를 appData로 쓰는 id 'test.app' 소유 확인
    void claimFrom(Fixture& f, const fs::path& contentRoot) {
        luau::library::FsRoots roots{f.app.path, f.dataRoot, {}};
        roots.claimData = [contentRoot, appData = f.data.path] {
            using Refused = luau::library::FsRoots::Refused;
            auto r = content::claimData("test.app", contentRoot, appData);
            return r ? std::optional(Refused{r->message, r->detail})
                     : std::nullopt;
        };
        luau::library::setFsRoots(std::move(roots));
    }

    fs::path ownerOf(const Fixture& f) {
        return content::ownerFile("test.app", f.data.path);
    }

    std::string recordedRoot(const Fixture& f) {
        return f.data.read("apps/test.app/owner.json");
    }

    std::string ownerJson(const fs::path& root) {
        return std::format(R"({{"root":"{}"}})", generic(root));
    }
}

TEST(Fs, FirstDataUseRecordsTheOwner) {
    Fixture f;
    claimFrom(f, f.app.path);
    EXPECT_FALSE(fs::exists(ownerOf(f)));
    EXPECT_EQ(f.run(spawned(R"(print(Fs.Data:WriteAsync("a", "1")))")), "true\n");
    EXPECT_EQ(recordedRoot(f), ownerJson(f.app.path));
    EXPECT_EQ(f.run(spawned(R"(print(Fs.Data:ReadAsync("a")))")), "1\n");
}

TEST(Fs, SameRootKeepsUsingData) {
    Fixture f;
    f.data.write("apps/test.app/owner.json", ownerJson(f.app.path));
    f.data.write("apps/test.app/data/a", "kept");
    claimFrom(f, f.app.path);
    EXPECT_EQ(f.run(spawned(R"(print(Fs:ReadAsync("data:/a")))")), "kept\n");
}

TEST(Fs, LiveOtherOwnerIsRefused) {
    Fixture f;
    f.outside.write("app.json", R"({"main":"m.luau","id":"test.app"})");
    f.data.write("apps/test.app/owner.json", ownerJson(f.outside.path));
    f.data.write("apps/test.app/data/secret", "theirs");
    claimFrom(f, f.app.path);
    std::string out = f.run(spawned(R"(
        print(Fs.Data:ReadAsync("secret"))
        print(Fs:ReadAsync("data:/secret"))
        print(Fs.Data:ListAsync())
        print(Fs.Data:WriteAsync("secret", "mine"))
    )"));
    std::string results;
    std::vector<std::string> warnings;
    for (auto line : std::views::split(out, '\n')) {
        std::string l(line.begin(), line.end());
        if (l.contains(" Warn ["))
            warnings.push_back(l);
        else if (!l.empty())
            results += l + "\n";
    }
    EXPECT_EQ(
        results,
        "nil Enum.FsError.Denied id 'test.app' is owned by another app\n"
        "nil Enum.FsError.Denied id 'test.app' is owned by another app\n"
        "nil Enum.FsError.Denied id 'test.app' is owned by another app\n"
        "false Enum.FsError.Denied id 'test.app' is owned by another app\n"
    );
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_THAT(warnings[0], HasSubstr(generic(f.outside.path)));
    EXPECT_THAT(warnings[0], HasSubstr("owner.json to take it over"));
    EXPECT_EQ(f.data.read("apps/test.app/data/secret"), "theirs");
    EXPECT_EQ(recordedRoot(f), ownerJson(f.outside.path));
}

TEST(Fs, VanishedOwnerIsAdopted) {
    Fixture f;
    f.data.write("apps/test.app/owner.json", ownerJson(f.outside.path / "gone"));
    f.data.write("apps/test.app/data/a", "old");
    claimFrom(f, f.app.path);
    EXPECT_EQ(f.run(spawned(R"(print(Fs.Data:ReadAsync("a")))")), "old\n");
    EXPECT_EQ(recordedRoot(f), ownerJson(f.app.path));
}

TEST(Fs, OwnerWithoutAppJsonIsAdopted) {
    Fixture f;
    f.data.write("apps/test.app/owner.json", ownerJson(f.outside.path));
    claimFrom(f, f.app.path);
    EXPECT_EQ(f.run(spawned(R"(print(Fs.Data:WriteAsync("a", "1")))")), "true\n");
    EXPECT_EQ(recordedRoot(f), ownerJson(f.app.path));
}

TEST(Fs, CorruptOrMissingOwnerIsAdopted) {
    for (const char* owner : {"{not json", R"({"root":3})", ""}) {
        Fixture f;
        f.data.write("apps/test.app/data/a", "legacy");
        if (*owner)
            f.data.write("apps/test.app/owner.json", owner);
        claimFrom(f, f.app.path);
        EXPECT_EQ(f.run(spawned(R"(print(Fs.Data:ReadAsync("a")))")), "legacy\n")
            << owner;
        EXPECT_EQ(recordedRoot(f), ownerJson(f.app.path)) << owner;
    }
}

TEST(Fs, AppThatNeverUsesDataCreatesNothing) {
    Fixture f;
    claimFrom(f, f.app.path);
    f.app.write("a.txt", "a");
    EXPECT_EQ(f.run(spawned(R"(print(Fs.App:ReadAsync("a.txt")))")), "a\n");
    EXPECT_FALSE(fs::exists(f.data.path / "apps"));
}

TEST(Fs, OwnerFileIsUnreachable) {
    Fixture f;
    claimFrom(f, f.app.path);
    EXPECT_EQ(
        f.run(spawned(R"(
            print(Fs.Data:WriteAsync("x", "1"))
            print(Fs.Data:ReadAsync("../owner.json"))
            print(Fs:ReadAsync("data:/../owner.json"))
        )")),
        "true\n"
        "nil Enum.FsError.Denied data:/../owner.json: leaves data:/\n"
        "nil Enum.FsError.Denied data:/../owner.json: leaves data:/\n"
    );
}

TEST(Fs, OwnerFileIsHiddenWhenContentHoldsAppData) {
    Fixture f;
    // 콘텐츠 루트 == appData (디버그 빌드의 기본 루트)
    fs::path root = f.app.path;
    fs::path dataRoot = root / "apps" / "test.app" / "data";
    content::Hidden hidden = content::hiddenInContent(root, root);
    luau::library::FsRoots roots{root, dataRoot, hidden.fromApp};
    roots.claimData = [root] {
        using Refused = luau::library::FsRoots::Refused;
        auto r = content::claimData("test.app", root, root);
        return r ? std::optional(Refused{r->message, r->detail})
                 : std::nullopt;
    };
    luau::library::setFsRoots(std::move(roots));
    f.vfsHidden = hidden.fromVfs;
    f.app.write("main.luau", "");
    std::string out = f.run(spawned(R"(
        print(Fs.Data:WriteAsync("x", "1"))
        print(Fs.App:ReadAsync("apps/test.app/owner.json"))
        print(Fs:ReadAsync("app:/apps/test.app/owner.json"))
        print(pcall(require, "./apps/test.app/owner.json"))
    )"));
    EXPECT_TRUE(fs::exists(root / "apps/test.app/owner.json"));
    EXPECT_THAT(out, HasSubstr(
        "true\n"
        "nil Enum.FsError.Denied app:/apps/test.app/owner.json: not accessible\n"
        "nil Enum.FsError.Denied app:/apps/test.app/owner.json: not accessible\n"
        "false"
    ));
    EXPECT_THAT(out, HasSubstr("not found"));
    EXPECT_THAT(out, Not(HasSubstr(generic(root))));
}
