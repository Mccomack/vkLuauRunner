#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;

namespace {
    std::string run(
        const std::string& src,
        luau::Capability caps = luau::kDefaultCapabilities
    ) {
        luau::State main(caps);
        luau::global::registerDefaultFunctions(*main);
        luau::sandbox(main);
        luau::Environment env(main);
        luau::sandbox(env);

        testing::internal::CaptureStdout();
        try {
            luau::run::runLuau(*env, src);
        } catch (...) {
            testing::internal::GetCapturedStdout();
            throw;
        }
        return testing::internal::GetCapturedStdout();
    }
}

TEST(Logging, WarnWritesAtWarnLevelWithAllArguments) {
    std::string out = run("warn('careful', 1, true)");
    EXPECT_THAT(out, testing::HasSubstr("Warn"));
    EXPECT_THAT(out, testing::HasSubstr("careful\t1\ttrue"));
}

TEST(Logging, PrintErrorWritesAtErrorLevelWithoutThrowing) {
    std::string out = run("printError('bad', 2) print('after')");
    EXPECT_THAT(out, testing::HasSubstr("Error"));
    EXPECT_THAT(out, testing::HasSubstr("bad\t2"));
    EXPECT_THAT(out, testing::HasSubstr("after"));
}

namespace {
    // Logger 줄 형식: "<시각>[ <수준>] [<파일>:<줄>]: <내용>"
    bool hasLevel(const std::string& out, std::string_view level) {
        return out.find(std::format(" {} [", level)) != std::string::npos;
    }
}

TEST(Logging, EachFunctionWritesItsOwnLevel) {
    std::string warn = run("warn('w')");
    std::string error = run("printError('e')");
    std::string plain = run("print('p')");

    EXPECT_TRUE(hasLevel(warn, "Warn"));
    EXPECT_FALSE(hasLevel(warn, "Error"));
    EXPECT_TRUE(hasLevel(error, "Error"));
    EXPECT_FALSE(hasLevel(error, "Warn"));
    EXPECT_FALSE(hasLevel(plain, "Warn"));
    EXPECT_FALSE(hasLevel(plain, "Error"));
}

TEST(Logging, ZeroArgumentsWriteAnEmptyLineAtTheLevel) {
    std::string warn = run("warn()");
    EXPECT_TRUE(hasLevel(warn, "Warn"));
    EXPECT_THAT(warn, testing::EndsWith("]: \n"));

    std::string error = run("printError()");
    EXPECT_TRUE(hasLevel(error, "Error"));
    EXPECT_THAT(error, testing::EndsWith("]: \n"));

    EXPECT_THAT(run("print()"), testing::EndsWith("]: \n"));
}

TEST(Logging, NilArgumentsAreStringified) {
    std::string out = run("warn(nil, 'x')");
    EXPECT_THAT(out, testing::HasSubstr("nil\tx"));
}

TEST(Logging, ScriptsWithoutCapabilitiesKeepTheirLevels) {
    std::string out =
        run("warn('uw') printError('ue')", luau::Capability::eNone);
    EXPECT_TRUE(hasLevel(out, "Warn"));
    EXPECT_TRUE(hasLevel(out, "Error"));
    EXPECT_THAT(out, testing::HasSubstr("uw"));
    EXPECT_THAT(out, testing::HasSubstr("ue"));
}

TEST(Permission, CoroutinesSeeTheSamePermissions) {
    const std::pair<luau::Capability, std::string> cases[] = {
        {luau::kDefaultCapabilities, "co=true"},
        {luau::Capability::eNone, "co=false"},
    };
    for (const auto& [caps, expected] : cases) {
        EXPECT_THAT(
            run("print('co=' .. tostring(coroutine.wrap(function() "
                "return hasPermission('worker') end)()))",
                caps),
            testing::HasSubstr(expected)
        );
    }
}
