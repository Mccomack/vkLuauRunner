#include <gtest/gtest.h>

import std;
import logger;

namespace {
    constexpr std::string_view kTimestamp =
        R"(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{6}Z)";

    bool matches(const std::string& s, const std::string& pattern) {
        return std::regex_match(s, std::regex(pattern));
    }
}

TEST(Logger, ShortPathKeepsEngineRelativePath) {
    EXPECT_EQ(Logger::shortPath("/a/b/engine/x/y.cppm"), "x/y.cppm");
}

TEST(Logger, ShortPathKeepsPlatformRelativePath) {
    EXPECT_EQ(
        Logger::shortPath("/a/platform/linux/main.cpp"), "linux/main.cpp"
    );
}

TEST(Logger, ShortPathKeepsTestRelativePath) {
    EXPECT_EQ(Logger::shortPath("/r/test/util/a.cpp"), "util/a.cpp");
}

TEST(Logger, ShortPathWithoutRootKeepsFileName) {
    EXPECT_EQ(Logger::shortPath("/usr/include/foo.h"), "foo.h");
    EXPECT_EQ(Logger::shortPath("foo.h"), "foo.h");
}

TEST(Logger, ShortPathNullIsQuestionMark) {
    EXPECT_EQ(Logger::shortPath(nullptr), "?");
}

TEST(Logger, ShortPathEmptyStaysEmpty) {
    EXPECT_EQ(Logger::shortPath(""), "");
}

TEST(Logger, ShortPathNormalizesBackslash) {
    EXPECT_EQ(Logger::shortPath(R"(C:\a\engine\x\y.cppm)"), "x/y.cppm");
    EXPECT_EQ(Logger::shortPath(R"(C:\a/engine/x\y.cppm)"), "x/y.cppm");
    EXPECT_EQ(Logger::shortPath(R"(C:\a\b.cpp)"), "b.cpp");
}

TEST(Logger, ShortPathUsesLastOccurrenceOfFirstMatchingRoot) {
    EXPECT_EQ(Logger::shortPath("/a/engine/b/engine/c.cppm"), "c.cppm");
    EXPECT_EQ(
        Logger::shortPath("/a/engine/b/platform/c.cpp"), "b/platform/c.cpp"
    );
    EXPECT_EQ(Logger::shortPath("/a/platform/b/engine/c.cpp"), "c.cpp");
}

TEST(Logger, FormatContainsLevelAndShortenedLocation) {
    auto loc = std::source_location::current();
    std::string line = Logger::format("hello", "Error", loc);

    EXPECT_TRUE(matches(
        line,
        std::format(
            R"({} Error \[util/logger\.cpp:{}\]: hello\n)",
            kTimestamp,
            loc.line()
        )
    )) << line;
}

TEST(Logger, FormatWithoutLevel) {
    auto loc = std::source_location::current();
    std::string line = Logger::format("hello", std::nullopt, loc);

    EXPECT_TRUE(matches(
        line,
        std::format(
            R"({} \[util/logger\.cpp:{}\]: hello\n)", kTimestamp, loc.line()
        )
    )) << line;
}
