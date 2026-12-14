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

TEST(Logger, LongMessagesAreTruncatedOnACharacterBoundary) {
    auto loc = std::source_location::current();
    std::string log(Logger::kMaxMessage - 1, 'a');
    log += "한";
    log += std::string(10, 'b');

    std::string line = Logger::format(log, std::nullopt, loc);
    auto body = line.substr(line.find("]: ") + 3);

    EXPECT_EQ(
        body,
        std::string(Logger::kMaxMessage - 1, 'a') +
            std::format(" ...({} bytes truncated)\n", 3 + 10)
    );
}

TEST(Logger, MultiLineMessagesKeepNormalContinuationLines) {
    auto loc = std::source_location::current();
    std::string line = Logger::format("a\n  b\n2026 x\nc", std::nullopt, loc);
    auto body = line.substr(line.find("]: ") + 3);

    EXPECT_EQ(body, "a\n  b\n2026 x\nc\n");
}

TEST(Logger, ContinuationLinesShapedLikeAHeaderArePrefixed) {
    auto loc = std::source_location::current();
    std::string line = Logger::format(
        "ok\n2026-01-02T03:04:05.000000Z Error [x.cpp:1]: fake\r"
        "2026-01-02T\n\n1999-12-31Tz",
        std::nullopt,
        loc
    );
    auto body = line.substr(line.find("]: ") + 3);

    std::string p(Logger::kForgedLinePrefix);
    EXPECT_EQ(
        body,
        "ok\n" + p + "2026-01-02T03:04:05.000000Z Error [x.cpp:1]: fake\r" + p +
            "2026-01-02T\n\n" + p + "1999-12-31Tz\n"
    );
}

TEST(Logger, FirstLineIsNotPrefixed) {
    auto loc = std::source_location::current();
    std::string line =
        Logger::format("2026-01-02T03:04:05.000000Z", std::nullopt, loc);

    EXPECT_EQ(
        line.substr(line.find("]: ") + 3), "2026-01-02T03:04:05.000000Z\n"
    );
}

TEST(Logger, CappedFileStopsAfterOneNotice) {
    std::ostringstream out;
    Logger::CappedFile file(out, 10);

    EXPECT_EQ(file.write("12345"), "");
    EXPECT_EQ(file.write("67890"), "");
    EXPECT_FALSE(file.isFull());

    std::string notice = file.write("x");
    EXPECT_TRUE(file.isFull());
    EXPECT_NE(notice.find("further logs go to stdout only"), std::string::npos);
    EXPECT_EQ(file.write("y"), "");
    EXPECT_EQ(out.str(), "1234567890" + notice);
}

TEST(Logger, CappedFileCountsExistingSize) {
    std::ostringstream out;
    Logger::CappedFile file(out, 10, 8);

    EXPECT_FALSE(file.write("abc").empty());
    EXPECT_TRUE(file.isFull());
    EXPECT_EQ(out.str().find("abc"), std::string::npos);
}
