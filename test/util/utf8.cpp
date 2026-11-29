#include <gtest/gtest.h>
import std;
import utf8;

TEST(Utf8, AsciiAdvancesOneByte) {
    std::size_t i = 0;

    EXPECT_EQ(utf8::index("abc", i), "a");
    EXPECT_EQ(i, 1u);
}

TEST(Utf8, TwoByteChar) {
    std::string s = "é";  // U+00E9
    std::size_t i = 0;

    EXPECT_EQ(utf8::index(s, i), s);
    EXPECT_EQ(i, 2u);
}

TEST(Utf8, ThreeByteChar) {
    std::string s = "한";
    std::size_t i = 0;

    EXPECT_EQ(utf8::index(s, i), s);
    EXPECT_EQ(i, 3u);
}

TEST(Utf8, FourByteChar) {
    std::string s = "😀";
    std::size_t i = 0;

    EXPECT_EQ(utf8::index(s, i), s);
    EXPECT_EQ(i, 4u);
}

TEST(Utf8, IteratesMixedString) {
    std::string s = "a한😀b";
    std::vector<std::string> out;

    for (std::size_t i = 0; i < s.size();)
        out.push_back(utf8::index(s, i));

    EXPECT_EQ(out, (std::vector<std::string>{"a", "한", "😀", "b"}));
}

TEST(Utf8, TruncatedSequenceDoesNotOverrun) {
    std::string s = "\xE4\xB8";
    std::size_t i = 0;

    EXPECT_EQ(utf8::index(s, i), "\xEF\xBF\xBD");
    EXPECT_EQ(i, s.size());
}

TEST(Utf8, InvalidContinuationIsNotConsumed) {
    std::string s = "\xE4\xB8\x61";
    std::size_t i = 0;

    EXPECT_EQ(utf8::index(s, i), "\xEF\xBF\xBD");
    EXPECT_EQ(i, 2u);
    EXPECT_EQ(utf8::index(s, i), "a");
}

TEST(Utf8, IndexRejectsWhatDecodeRejects) {
    for (std::string s :
         {"\xC0\x80", "\xE0\x80\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80"}) {
        std::size_t i = 0;

        EXPECT_EQ(utf8::index(s, i), "\xEF\xBF\xBD");
        EXPECT_EQ(i, 1u);
    }
}

TEST(Utf8, IndexMatchesDecode) {
    std::string s = "a\xE4\xB8\x41\xF0\x9F\x98\x80\xFF\xED\x95\x9C\xE4";
    std::u32string decoded;

    for (std::size_t i = 0; i < s.size();)
        decoded += utf8::decode(utf8::index(s, i));

    EXPECT_EQ(decoded, utf8::decode(s));
}

TEST(Utf8, InvalidLeadAdvancesOneByte) {
    for (std::string s : {"\x80\x61", "\xFF\x61"}) {
        std::size_t i = 0;

        EXPECT_EQ(utf8::index(s, i), "\xEF\xBF\xBD");
        EXPECT_EQ(i, 1u);
        EXPECT_EQ(utf8::index(s, i), "a");
    }
}

TEST(Utf8Decode, EmptyString) {
    EXPECT_EQ(utf8::decode(""), U"");
}

TEST(Utf8Decode, MixedOneToFourBytes) {
    EXPECT_EQ(
        utf8::decode("a\xC3\xA9\xED\x95\x9C\xF0\x9F\x98\x80"),
        U"a\u00E9\uD55C\U0001F600"
    );
}

TEST(Utf8Decode, MaxCodePoint) {
    EXPECT_EQ(utf8::decode("\xF4\x8F\xBF\xBF"), U"\U0010FFFF");
}

TEST(Utf8Decode, OverlongLeadIsLoneInvalidByte) {
    EXPECT_EQ(utf8::decode("\xC0\x80"), U"\uFFFD\uFFFD");
}

TEST(Utf8Decode, OverlongThreeByteRejectsSecondByte) {
    EXPECT_EQ(utf8::decode("\xE0\x80\x80"), U"\uFFFD\uFFFD\uFFFD");
}

TEST(Utf8Decode, SurrogateRejectsSecondByte) {
    EXPECT_EQ(utf8::decode("\xED\xA0\x80"), U"\uFFFD\uFFFD\uFFFD");
}

TEST(Utf8Decode, AboveMaxRejectsSecondByte) {
    EXPECT_EQ(utf8::decode("\xF4\x90\x80\x80"), U"\uFFFD\uFFFD\uFFFD\uFFFD");
}

TEST(Utf8Decode, OverlongFourByteThenAscii) {
    EXPECT_EQ(utf8::decode("\xF0\x80\x80\x41"), U"\uFFFD\uFFFD\uFFFDA");
}

TEST(Utf8Decode, LoneContinuation) {
    EXPECT_EQ(utf8::decode("\x80"), U"\uFFFD");
}

TEST(Utf8Decode, InvalidLeadBytes) {
    EXPECT_EQ(utf8::decode("\xC1\xF5\xFF"), U"\uFFFD\uFFFD\uFFFD");
}

TEST(Utf8Decode, TruncatedPrefixIsOneReplacement) {
    EXPECT_EQ(utf8::decode("\xE4\xB8"), U"\uFFFD");
    EXPECT_EQ(utf8::decode("\xF0\x9F\x98"), U"\uFFFD");
}

TEST(Utf8Decode, InvalidByteAfterPrefixIsReprocessed) {
    EXPECT_EQ(utf8::decode("\xE4\xB8\x41"), U"\uFFFDA");
    EXPECT_EQ(utf8::decode("\xC3\xC3\xA9"), U"\uFFFD\u00E9");
    EXPECT_EQ(utf8::decode("\xF0\x9F\xE4\xB8\x80"), U"\uFFFD\u4E00");
}

TEST(Utf8Decode, ResyncsAfterInvalidBytes) {
    EXPECT_EQ(utf8::decode("\xFF\x41"), U"\uFFFDA");
    EXPECT_EQ(
        utf8::decode(
            "a\x80"
            "b\xE4\xB8\x80"
        ),
        U"a\uFFFDb\u4E00"
    );
}
