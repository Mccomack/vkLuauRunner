#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;

namespace {
    std::string run(const std::string& src, luau::SecurityType level) {
        luau::State main(level);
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
    std::string out = run("warn('careful', 1, true)", luau::SecurityType::eDefault);
    EXPECT_THAT(out, testing::HasSubstr("Warn"));
    EXPECT_THAT(out, testing::HasSubstr("careful\t1\ttrue"));
}

TEST(Logging, PrintErrorWritesAtErrorLevelWithoutThrowing) {
    std::string out = run("printError('bad', 2) print('after')", luau::SecurityType::eDefault);
    EXPECT_THAT(out, testing::HasSubstr("Error"));
    EXPECT_THAT(out, testing::HasSubstr("bad\t2"));
    EXPECT_THAT(out, testing::HasSubstr("after"));
}

TEST(Logging, PrintStaysAtPlainLevel) {
    std::string out = run("print('plain')", luau::SecurityType::eDefault);
    EXPECT_THAT(out, testing::HasSubstr("plain"));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("Warn")));
    EXPECT_THAT(out, testing::Not(testing::HasSubstr("Error")));
}

TEST(Logging, AvailableToUntrustedScripts) {
    EXPECT_THAT(
        run("warn('x') printError('y')", luau::SecurityType::eUntrusted),
        testing::HasSubstr("y")
    );
}

TEST(SecurityLevel, ReturnsTheCallersLevel) {
    EXPECT_THAT(
        run("print(getSecurityLevel())", luau::SecurityType::eDefault),
        testing::HasSubstr(std::to_string(static_cast<int>(luau::SecurityType::eDefault)))
    );
    EXPECT_THAT(
        run("print(getSecurityLevel())", luau::SecurityType::eUntrusted),
        testing::HasSubstr(std::to_string(static_cast<int>(luau::SecurityType::eUntrusted)))
    );
}

namespace {
    // Logger 줄 형식: "<시각>[ <수준>] [<파일>:<줄>]: <내용>"
    bool hasLevel(const std::string& out, std::string_view level) {
        return out.find(std::format(" {} [", level)) != std::string::npos;
    }
}

TEST(Logging, EachFunctionWritesItsOwnLevel) {
    std::string warn = run("warn('w')", luau::SecurityType::eDefault);
    std::string error = run("printError('e')", luau::SecurityType::eDefault);
    std::string plain = run("print('p')", luau::SecurityType::eDefault);

    EXPECT_TRUE(hasLevel(warn, "Warn"));
    EXPECT_FALSE(hasLevel(warn, "Error"));
    EXPECT_TRUE(hasLevel(error, "Error"));
    EXPECT_FALSE(hasLevel(error, "Warn"));
    EXPECT_FALSE(hasLevel(plain, "Warn"));
    EXPECT_FALSE(hasLevel(plain, "Error"));
}

TEST(Logging, ZeroArgumentsWriteAnEmptyLineAtTheLevel) {
    std::string warn = run("warn()", luau::SecurityType::eDefault);
    EXPECT_TRUE(hasLevel(warn, "Warn"));
    EXPECT_THAT(warn, testing::EndsWith("]: \n"));

    std::string error = run("printError()", luau::SecurityType::eDefault);
    EXPECT_TRUE(hasLevel(error, "Error"));
    EXPECT_THAT(error, testing::EndsWith("]: \n"));

    EXPECT_THAT(run("print()", luau::SecurityType::eDefault), testing::EndsWith("]: \n"));
}

TEST(Logging, NilArgumentsAreStringified) {
    std::string out = run("warn(nil, 'x')", luau::SecurityType::eDefault);
    EXPECT_THAT(out, testing::HasSubstr("nil\tx"));
}

TEST(Logging, UntrustedWarnKeepsItsLevel) {
    std::string out = run("warn('u')", luau::SecurityType::eUntrusted);
    EXPECT_TRUE(hasLevel(out, "Warn"));
    EXPECT_THAT(out, testing::HasSubstr("u"));
}

TEST(SecurityLevel, ReturnsANumberAndIgnoresArguments) {
    EXPECT_THAT(
        run("print(type(getSecurityLevel('x', 1)))", luau::SecurityType::eDefault),
        testing::HasSubstr("number")
    );
}

TEST(SecurityLevel, CoroutinesSeeTheSameLevel) {
    std::string expected =
        std::to_string(static_cast<int>(luau::SecurityType::eUntrusted));
    EXPECT_THAT(
        run("print('co=' .. coroutine.wrap(function() return getSecurityLevel() end)())",
            luau::SecurityType::eUntrusted),
        testing::HasSubstr("co=" + expected)
    );
}
