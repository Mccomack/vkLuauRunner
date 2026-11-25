#include <gmock/gmock.h>
#include <gtest/gtest.h>
import luau;
import luauHelper;

TEST(GlobalFunctions, Print) {
    luau::Environment script = luauHelper::getEnv(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*script);

    testing::internal::CaptureStdout();
    luau::run::runLuau(*script, "print('asdf')");
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr("asdf"));
}

TEST(GlobalFunctions, CoroutineInheritsSecurityLevel) {
    luau::Environment script = luauHelper::getEnv(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*script);

    testing::internal::CaptureStdout();
    luau::run::runLuau(
        *script,
        "printSecurityLevel() "
        "coroutine.wrap(function() printSecurityLevel() end)()"
    );
    std::string out = testing::internal::GetCapturedStdout();

    const std::string expected = std::format(
        "Current level: {}", static_cast<int>(luau::SecurityType::eDefault)
    );
    auto first = out.find(expected);
    ASSERT_NE(first, std::string::npos);
    EXPECT_NE(out.find(expected, first + 1), std::string::npos);
}
