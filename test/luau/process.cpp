#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::Capability;

#ifdef _WIN32
#define POSIX_ONLY() GTEST_SKIP() << "POSIX commands"
#else
#define POSIX_ONLY() static_cast<void>(0)
#endif

namespace {
    // Logger 접두어("<시각> [파일:줄]: ") 제거
    std::string strip(const std::string& s) {
        static const std::regex prefix(R"(\d{4}-\d\d-\d\dT[\d:.]+Z \[[^\]]*\]: )");
        return std::regex_replace(s, prefix, "");
    }

    struct Fixture {
        std::unique_ptr<luau::State> main;

        explicit Fixture(Capability caps = luau::kAllCapabilities)
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::sandbox(*main);
        }

        std::string run(const std::string& src) {
            luau::Environment env(*main);
            luau::sandbox(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return strip(testing::internal::GetCapturedStdout());
        }

        std::string error(const std::string& src) {
            try {
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        // 자식이 모두 끝나고 전달할 작업이 없을 때까지
        static std::string pump(std::chrono::milliseconds limit = 10s) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (std::chrono::steady_clock::now() < end) {
                s.drain();
                if (luau::library::processLiveChildren() == 0 && !s.hasPending())
                    break;
                std::this_thread::sleep_for(1ms);
            }
            return strip(testing::internal::GetCapturedStdout());
        }
    };

    std::string luaQuote(const std::string& s) {
        std::string out = "\"";
        for (char c : s) {
            if (c == '\\' || c == '"')
                out += '\\';
            out += c;
        }
        return out + "\"";
    }
}

TEST(Process, SpawnRequiresProcessPermission) {
    Fixture f(luau::kAllCapabilities & ~Capability::eProcess);
    EXPECT_NE(
        f.error(R"(Process.Spawn({"/bin/echo", "x"}))")
            .find("Cannot access. permission: \"process\""),
        std::string::npos
    );
    EXPECT_EQ(luau::library::processLiveChildren(), 0u);
}

TEST(Process, EnvRequiresEnvPermission) {
    Fixture low(luau::kDefaultCapabilities);
    EXPECT_NE(
        low.error(R"(Process.GetEnv("PATH"))").find("permission: \"env\""),
        std::string::npos
    );
    EXPECT_NE(
        low.error(R"(Process.SetEnv("A", "b"))").find("permission: \"env\""),
        std::string::npos
    );

    Fixture withEnv(Capability::eEnv);
    EXPECT_EQ(withEnv.run(R"(print(type(Process.GetEnv("PATH"))))"), "string\n");
}

TEST(Process, PidAndCwdReadableWithoutPermissions) {
    luau::library::setProcessId(4321);
    Fixture f(Capability::eNone);
    std::string cwd = std::filesystem::current_path().string();
    EXPECT_EQ(
        f.run("print(Process.Pid) print(Process.Cwd)"),
        "4321\n" + cwd + "\n"
    );
    EXPECT_NE(f.error("local _ = Process.Nope").find("not a valid member"), std::string::npos);
    EXPECT_NE(f.error("Process.Pid = 1").find("readonly"), std::string::npos);
    luau::library::setProcessId(0);
}

TEST(Process, SetEnvAndGetEnv) {
    Fixture f(luau::kDefaultCapabilities | Capability::eEnv);
    EXPECT_EQ(
        f.run(R"(
            Process.SetEnv("VKLR_PROCESS_TEST", "abc")
            print(Process.GetEnv("VKLR_PROCESS_TEST"))
            Process.SetEnv("VKLR_PROCESS_TEST", nil)
            print(Process.GetEnv("VKLR_PROCESS_TEST"))
        )"),
        "abc\nnil\n"
    );
    EXPECT_NE(f.error(R"(Process.SetEnv("A=B", "x"))").find("invalid"), std::string::npos);
    EXPECT_NE(f.error(R"(Process.SetEnv("", "x"))").find("invalid"), std::string::npos);
    EXPECT_NE(f.error(R"(Process.SetEnv("A", 5))").find("string"), std::string::npos);
}

TEST(Process, SpawnedChildInheritsSetEnv) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        Process.SetEnv("VKLR_PROCESS_INHERIT", "yes")
        local c = Process.Spawn({"/bin/sh", "-c", "echo $VKLR_PROCESS_INHERIT"})
        c.Output:Connect(function(s) print(s) end)
    )");
    EXPECT_EQ(Fixture::pump(), "yes\n\n");
    f.run(R"(Process.SetEnv("VKLR_PROCESS_INHERIT", nil))");
}

TEST(Process, EchoDeliversOutputThenExit) {
    POSIX_ONLY();
    Fixture f;
    EXPECT_EQ(
        f.run(R"(
            local c = Process.Spawn({"/bin/echo", "hello", "world"})
            print(c.Running, c.ExitCode, c.Pid > 0)
            c.Output:Connect(function(s, isErr) print("out", s, isErr) end)
            c.Exited:Connect(function(code)
                print("exit", code, c.Running, c.ExitCode)
            end)
        )"),
        "true\tnil\ttrue\n"
    );
    EXPECT_EQ(Fixture::pump(), "out\thello world\n\tfalse\nexit\t0\tfalse\t0\n");
}

TEST(Process, HandlerConnectedLateInSameRunGetsFirstOutput) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        local c = Process.Spawn({"/bin/echo", "early"})
        local start = os.clock()
        while os.clock() - start < 0.2 do end
        c.Output:Connect(function(s) print(s) end)
    )");
    EXPECT_EQ(Fixture::pump(), "early\n\n");
}

TEST(Process, ExitCodeFromShell) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        local c = Process.Spawn({"/bin/sh", "-c", "exit 3"})
        c.Exited:Connect(function(code) print(code, c.ExitCode) end)
    )");
    EXPECT_EQ(Fixture::pump(), "3\t3\n");
}

TEST(Process, ArgumentsAreNotShellInterpreted) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        local c = Process.Spawn({"/bin/echo", "$HOME; rm -rf x | `id`"})
        c.Output:Connect(function(s) print(s) end)
    )");
    EXPECT_EQ(Fixture::pump(), "$HOME; rm -rf x | `id`\n\n");
}

TEST(Process, StderrIsSeparateUnlessMerged) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        local c = Process.Spawn({"/bin/sh", "-c", "echo out; echo err 1>&2"})
        local out, err = "", ""
        c.Output:Connect(function(s, isErr)
            if isErr then err ..= s else out ..= s end
        end)
        c.Exited:Connect(function() print(out, err) end)
    )");
    EXPECT_EQ(Fixture::pump(), "out\n\terr\n\n");

    f.run(R"(
        local c = Process.Spawn({"/bin/sh", "-c", "echo out; echo err 1>&2"},
            { MergeStderr = true })
        local all, anyErr = "", false
        c.Output:Connect(function(s, isErr)
            all ..= s
            anyErr = anyErr or isErr
        end)
        c.Exited:Connect(function() print(all, anyErr) end)
    )");
    EXPECT_EQ(Fixture::pump(), "out\nerr\n\tfalse\n");
}

TEST(Process, StdinRoundTripThroughCat) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        local c = Process.Spawn({"/bin/cat"}, { Stdin = true })
        local got = ""
        c.Output:Connect(function(s) got ..= s end)
        c.Exited:Connect(function(code) print(got, code) end)
        print(c:Write("ping\n"), c:Write("pong\n"))
        c:CloseStdin()
    )");
    EXPECT_EQ(Fixture::pump(), "ping\npong\n\t0\n");
}

TEST(Process, WriteErrors) {
    POSIX_ONLY();
    Fixture f;
    EXPECT_NE(
        f.error(R"(Process.Spawn({"/bin/echo"}):Write("x"))").find("Stdin = true"),
        std::string::npos
    );
    EXPECT_NE(
        f.error(R"(
            local c = Process.Spawn({"/bin/cat"}, { Stdin = true })
            c:CloseStdin()
            c:Write("x")
        )").find("stdin is closed"),
        std::string::npos
    );
    Fixture::pump();
}

TEST(Process, KillTerminatesChild) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        local c = Process.Spawn({"/bin/sleep", "30"})
        c.Exited:Connect(function(code) print("term", code) end)
        print(c:Kill())
    )");
    EXPECT_EQ(Fixture::pump(), "term\t-15\n");

    EXPECT_EQ(
        f.run(R"(
            local c = Process.Spawn({"/bin/sleep", "30"})
            c.Exited:Connect(function(code)
                print("kill", code, c:Kill())
            end)
            print(c:Kill(true))
        )"),
        "true\n"
    );
    EXPECT_EQ(Fixture::pump(), "kill\t-9\tfalse\n");
}

TEST(Process, MissingExecutableIsScriptError) {
    Fixture f;
    std::string err =
        f.error(R"(Process.Spawn({"/nonexistent/vklr-no-such-binary"}))");
    EXPECT_NE(err.find("cannot start '/nonexistent/vklr-no-such-binary'"), std::string::npos)
        << err;
    EXPECT_EQ(luau::library::processLiveChildren(), 0u);
}

TEST(Process, InvalidSpawnArguments) {
    Fixture f;
    auto err = [&](const std::string& call) {
        return f.error("Process.Spawn(" + call + ")");
    };
    EXPECT_NE(err(R"("/bin/echo")").find("array of strings"), std::string::npos);
    EXPECT_NE(err("{}").find("command is empty"), std::string::npos);
    EXPECT_NE(err(R"({""})").find("command[1] is empty"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo", 5})").find("command[2] must be a string"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo", "a\0b"})").find("NUL"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo"}, 5)").find("options must be a table"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo"}, { Shell = true })").find("unknown option 'Shell'"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo"}, { Stdin = 1 })").find("Stdin must be a boolean"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo"}, { Cwd = 1 })").find("Cwd must be a string"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo"}, { Env = { ["A=B"] = "x" } })").find("invalid environment"), std::string::npos);
    EXPECT_NE(err(R"({"/bin/echo"}, { Env = { A = true } })").find("options.Env.A must be a string"), std::string::npos);
    EXPECT_EQ(luau::library::processLiveChildren(), 0u);
}

TEST(Process, CwdAndEnvOptions) {
    POSIX_ONLY();
    Fixture f;
    std::string dir =
        std::filesystem::canonical(std::filesystem::temp_directory_path()).string();
    f.run(
        "local c = Process.Spawn({'/bin/pwd', '-P'}, { Cwd = " + luaQuote(dir) +
        " })\n"
        "c.Output:Connect(function(s) print(s) end)\n"
    );
    EXPECT_EQ(Fixture::pump(), dir + "\n\n");

    f.run(R"(
        local c = Process.Spawn(
            {"/bin/sh", "-c", 'echo "$VKLR_FOO [${HOME-unset}]"'},
            { Env = { VKLR_FOO = "bar", HOME = false } })
        c.Output:Connect(function(s) print(s) end)
    )");
    EXPECT_EQ(Fixture::pump(), "bar [unset]\n\n");
}

TEST(Process, ClosingStateKillsRunningChildren) {
    POSIX_ONLY();
    auto f = std::make_unique<Fixture>();
    f->run(R"(
        for i = 1, 3 do
            local c = Process.Spawn({"/bin/sleep", "30"})
            c.Exited:Connect(function() print("should not fire") end)
        end
    )");
    EXPECT_EQ(luau::library::processLiveChildren(), 3u);

    auto start = std::chrono::steady_clock::now();
    f.reset();
    EXPECT_LT(std::chrono::steady_clock::now() - start, 5s);
    EXPECT_EQ(luau::library::processLiveChildren(), 0u);
    EXPECT_EQ(Fixture::pump(), "");
}

TEST(Process, CollectedHandleStillDeliversExit) {
    POSIX_ONLY();
    Fixture f;
    f.run(R"(
        Process.Spawn({"/bin/sh", "-c", "sleep 0.2; exit 7"}).Exited:Connect(
            function(code) print("exit", code) end)
    )");
    lua_gc(**f.main, LUA_GCCOLLECT, 0);
    EXPECT_EQ(Fixture::pump(), "exit\t7\n");
}

TEST(Process, OutputIsChunkedAndBackpressured) {
    POSIX_ONLY();
    namespace limits = luau::library::process;
    constexpr int kTotal = 3'000'000;

    Fixture f;
    f.run(
        "local c = Process.Spawn({'/bin/sh', '-c', 'head -c " +
        std::to_string(kTotal) +
        " /dev/zero'})\n"
        "local total, biggest, chunks = 0, 0, 0\n"
        "c.Output:Connect(function(s)\n"
        "  total += #s; chunks += 1\n"
        "  if #s > biggest then biggest = #s end\n"
        "end)\n"
        "c.Exited:Connect(function(code) print(total, biggest, chunks > 1, code) end)\n"
    );

    // 첫 drain에 읽기 시작. 그 뒤 전달하지 않는 동안 읽기가 멈춰야 함
    luau::TaskScheduler::getInstance().drain();
    std::this_thread::sleep_for(300ms);
    std::size_t queued = luau::library::processQueuedBytes();
    EXPECT_GT(queued, 0u);
    EXPECT_LE(queued, limits::kMaxQueuedBytes + limits::kChunkSize);
    EXPECT_EQ(luau::library::processLiveChildren(), 1u);

    EXPECT_EQ(
        Fixture::pump(),
        std::format("{}\t{}\ttrue\t0\n", kTotal, limits::kChunkSize)
    );
    EXPECT_EQ(luau::library::processQueuedBytes(), 0u);
}

TEST(Process, ChildIsReadOnly) {
    POSIX_ONLY();
    Fixture f;
    EXPECT_NE(
        f.error(R"(Process.Spawn({"/bin/echo"}).Pid = 1)").find("read-only"),
        std::string::npos
    );
    EXPECT_NE(
        f.error(R"(local _ = Process.Spawn({"/bin/echo"}).Nope)").find("not a valid member of Child"),
        std::string::npos
    );
    Fixture::pump();
}
