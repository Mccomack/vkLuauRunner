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

TEST(Logger, ShortPath) {
    const std::pair<const char*, std::string_view> cases[] = {
        {"/a/b/engine/x/y.cppm", "x/y.cppm"},
        {"/a/platform/linux/main.cpp", "linux/main.cpp"},
        {"/r/test/util/a.cpp", "util/a.cpp"},
        {"/usr/include/foo.h", "foo.h"},
        {"foo.h", "foo.h"},
        {nullptr, "?"},
        {"", ""},
        {R"(C:\a\engine\x\y.cppm)", "x/y.cppm"},
        {R"(C:\a/engine/x\y.cppm)", "x/y.cppm"},
        {R"(C:\a\b.cpp)", "b.cpp"},
        {"/a/engine/b/engine/c.cppm", "c.cppm"},
        {"/a/engine/b/platform/c.cpp", "b/platform/c.cpp"},
        {"/a/platform/b/engine/c.cpp", "c.cpp"},
    };
    for (auto [path, expected] : cases) {
        EXPECT_EQ(Logger::shortPath(path), expected)
            << (path ? path : "nullptr");
    }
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
