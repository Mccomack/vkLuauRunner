#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;
import osinfo;

namespace {
    std::string run(
        const std::string& src,
        os::OS osName,
        luau::SecurityType level = luau::SecurityType::eDefault
    ) {
        luau::State main(level);
        luau::global::registerDefaultFunctions(*main);
        luau::registerEnum(*main);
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

TEST(Platform, ReportsTheGivenOs) {
    for (os::OS o : {os::Windows, os::macOS, os::Linux, os::Unknown})
        EXPECT_THAT(
            run("print(Platform.OS)", o),
            testing::HasSubstr("Enum.OS." + std::string(os::OSname[o]))
        );
}

TEST(Platform, IsAnEnumItemSoScriptsCanBranchOnIt) {
    EXPECT_THAT(
        run("print(typeof(Platform.OS), Platform.OS == Enum.OS.Linux)", os::Linux),
        testing::HasSubstr("EnumItem\ttrue")
    );
    EXPECT_THAT(
        run("print(Platform.OS == Enum.OS.Linux, Platform.OS == 'macOS')", os::macOS),
        testing::HasSubstr("false\tfalse")
    );
}

TEST(Platform, IsReadOnly) {
    EXPECT_THROW(run("Platform.OS = Enum.OS.Linux", os::macOS), std::runtime_error);
    EXPECT_THROW(run("Platform.Other = 1", os::macOS), std::runtime_error);
}

TEST(Platform, ReassigningTheGlobalOnlyShadowsItInThatScript) {
    // 스크립트마다 전역 테이블이 따로라 대입해도 공유 Platform은 그대로
    EXPECT_THAT(
        run("Platform = {OS = 'Fake'} print(Platform.OS)", os::Linux),
        testing::HasSubstr("Fake")
    );
    EXPECT_THAT(run("print(Platform.OS)", os::Linux), testing::HasSubstr("Enum.OS.Linux"));
}

TEST(Platform, ReadableAtTheLowestSecurityLevel) {
    EXPECT_THAT(
        run("print(Platform.OS)", os::Windows, luau::SecurityType::eNone),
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

    EXPECT_THAT(out, testing::HasSubstr("Enum.OS." + std::string(os::name)));
    EXPECT_NE(os::name, "Unknown");
}

TEST(Platform, UnaffectedByLuauOsLibrary) {
    EXPECT_THAT(
        run("print(type(os.time()), Platform.OS)", os::Linux),
        testing::HasSubstr("number\tEnum.OS.Linux")
    );
}
