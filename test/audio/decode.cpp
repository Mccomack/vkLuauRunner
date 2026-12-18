#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import audioDecode;

namespace {
    void put16(std::string& s, std::uint16_t v) {
        s.push_back(static_cast<char>(v & 0xff));
        s.push_back(static_cast<char>(v >> 8));
    }

    void put32(std::string& s, std::uint32_t v) {
        put16(s, static_cast<std::uint16_t>(v & 0xffff));
        put16(s, static_cast<std::uint16_t>(v >> 16));
    }

    std::string wav(int channels, int rate, const std::vector<std::int16_t>& pcm) {
        std::string s = "RIFF";
        put32(s, static_cast<std::uint32_t>(36 + pcm.size() * 2));
        s += "WAVEfmt ";
        put32(s, 16);
        put16(s, 1);
        put16(s, static_cast<std::uint16_t>(channels));
        put32(s, static_cast<std::uint32_t>(rate));
        put32(s, static_cast<std::uint32_t>(rate * channels * 2));
        put16(s, static_cast<std::uint16_t>(channels * 2));
        put16(s, 16);
        s += "data";
        put32(s, static_cast<std::uint32_t>(pcm.size() * 2));
        for (std::int16_t v : pcm)
            put16(s, static_cast<std::uint16_t>(v));
        return s;
    }
}

TEST(AudioDecode, ReadsMonoWav) {
    auto pcm = audio::decode(wav(1, 8000, {0, 100, -100, 32767}));
    ASSERT_TRUE(pcm) << pcm.error();
    EXPECT_EQ(pcm->channels, 1);
    EXPECT_EQ(pcm->sampleRate, 8000);
    EXPECT_EQ(pcm->frames(), 4u);
    EXPECT_EQ(pcm->samples, (std::vector<std::int16_t>{0, 100, -100, 32767}));
}

TEST(AudioDecode, ReadsStereoWavInterleaved) {
    auto pcm = audio::decode(wav(2, 44100, {1, 2, 3, 4, 5, 6}));
    ASSERT_TRUE(pcm) << pcm.error();
    EXPECT_EQ(pcm->channels, 2);
    EXPECT_EQ(pcm->sampleRate, 44100);
    EXPECT_EQ(pcm->frames(), 3u);
    EXPECT_EQ(pcm->samples[1], 2);
    EXPECT_EQ(pcm->samples[4], 5);
}

TEST(AudioDecode, RejectsUnknownFormat) {
    auto pcm = audio::decode("this is not audio at all");
    ASSERT_FALSE(pcm);
    EXPECT_THAT(pcm.error(), testing::HasSubstr("unsupported"));
}

TEST(AudioDecode, RejectsEmptyInput) {
    EXPECT_FALSE(audio::decode(""));
}

TEST(AudioDecode, RejectsTruncatedWav) {
    std::string bytes = wav(1, 8000, {1, 2, 3, 4});
    EXPECT_FALSE(audio::decode(bytes.substr(0, 20)));
}

TEST(AudioDecode, RejectsEmptyWavData) {
    EXPECT_FALSE(audio::decode(wav(1, 8000, {})));
}

TEST(AudioDecode, RejectsResultLargerThanLimit) {
    std::vector<std::int16_t> samples(1000, 7);
    auto pcm = audio::decode(wav(1, 8000, samples), 1000);
    ASSERT_FALSE(pcm);
    EXPECT_THAT(pcm.error(), testing::HasSubstr("larger than 1000 bytes"));

    EXPECT_TRUE(audio::decode(wav(1, 8000, samples), 2000));
}

TEST(AudioDecode, RejectsGarbageWithOggMagic) {
    auto pcm = audio::decode("OggS garbage that is not a vorbis stream");
    ASSERT_FALSE(pcm);
}

TEST(AudioDecode, RejectsGarbageWithFlacMagic) {
    EXPECT_FALSE(audio::decode("fLaC garbage"));
}

TEST(AudioDecode, RejectsGarbageWithMp3Magic) {
    EXPECT_FALSE(audio::decode("ID3 garbage"));
}
