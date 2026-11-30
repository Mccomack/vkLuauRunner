#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;
import osinfo;

namespace {
    std::string run(
        const std::string& src,
        std::string_view osName,
        luau::SecurityType level = luau::SecurityType::eDefault
    ) {
        luau::State main(level);
        luau::global::registerDefaultFunctions(*main);
        luau::library::registerPlatform(*main, osName);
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

TEST(Platform, ReportsTheGivenOsName) {
    for (std::string_view name : {"Windows", "macOS", "Linux", "Unknown"})
        EXPECT_THAT(
            run("print(Platform.OS)", name), testing::HasSubstr(std::string(name))
        );
}

TEST(Platform, IsAStringSoScriptsCanBranchOnIt) {
    EXPECT_THAT(
        run("print(type(Platform.OS), Platform.OS == 'Linux')", "Linux"),
        testing::HasSubstr("string\ttrue")
    );
    EXPECT_THAT(
        run("print(Platform.OS == 'Linux')", "macOS"), testing::HasSubstr("false")
    );
}

TEST(Platform, IsReadOnly) {
    EXPECT_THROW(run("Platform.OS = 'Linux'", "macOS"), std::runtime_error);
    EXPECT_THROW(run("Platform.Other = 1", "macOS"), std::runtime_error);
}

TEST(Platform, ReassigningTheGlobalOnlyShadowsItInThatScript) {
    // 스크립트마다 전역 테이블이 따로라 대입해도 공유 Platform은 그대로
    EXPECT_THAT(
        run("Platform = {OS = 'Fake'} print(Platform.OS)", "Linux"),
        testing::HasSubstr("Fake")
    );
    EXPECT_THAT(run("print(Platform.OS)", "Linux"), testing::HasSubstr("Linux"));
}

TEST(Platform, ReadableAtTheLowestSecurityLevel) {
    EXPECT_THAT(
        run("print(Platform.OS)", "Windows", luau::SecurityType::eNone),
        testing::HasSubstr("Windows")
    );
}

TEST(Platform, DefaultLibrariesUseTheHostOs) {
    luau::State main(luau::SecurityType::eDefault);
    luau::global::registerDefaultFunctions(*main);
    luau::library::registerDefaultLibraries(*main);
    luau::sandbox(main);
    luau::Environment env(main);
    luau::sandbox(env);

    testing::internal::CaptureStdout();
    luau::run::runLuau(*env, "print(Platform.OS)");
    std::string out = testing::internal::GetCapturedStdout();

    EXPECT_THAT(out, testing::HasSubstr(std::string(os::name)));
    EXPECT_NE(os::name, "Unknown");
}

TEST(Platform, UnaffectedByLuauOsLibrary) {
    EXPECT_THAT(
        run("print(type(os.time()), Platform.OS)", "Linux"),
        testing::HasSubstr("number\tLinux")
    );
}
