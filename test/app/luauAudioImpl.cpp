#include <stdlib.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
import std;
import luau;
import luauAudioImpl;

using namespace std::chrono_literals;

namespace {
    void put16(std::string& s, std::uint16_t v) {
        s.push_back(static_cast<char>(v & 0xff));
        s.push_back(static_cast<char>(v >> 8));
    }

    void put32(std::string& s, std::uint32_t v) {
        put16(s, static_cast<std::uint16_t>(v & 0xffff));
        put16(s, static_cast<std::uint16_t>(v >> 16));
    }

    std::string wav(int channels, int rate, int frames) {
        std::string s = "RIFF";
        put32(s, static_cast<std::uint32_t>(36 + frames * channels * 2));
        s += "WAVEfmt ";
        put32(s, 16);
        put16(s, 1);
        put16(s, static_cast<std::uint16_t>(channels));
        put32(s, static_cast<std::uint32_t>(rate));
        put32(s, static_cast<std::uint32_t>(rate * channels * 2));
        put16(s, static_cast<std::uint16_t>(channels * 2));
        put16(s, 16);
        s += "data";
        put32(s, static_cast<std::uint32_t>(frames * channels * 2));
        for (int i = 0; i < frames * channels; i++)
            put16(s, static_cast<std::uint16_t>((i % 64) * 200));
        return s;
    }

    constexpr std::size_t kLimit = luau::object::kDefaultMaxSoundBytes;

    // 소리 장치 없이 시험: OpenAL의 null 드라이버
    class LuauAudioImplTest : public ::testing::Test {
       protected:
        void SetUp() override { ::setenv("ALSOFT_DRIVERS", "null", 1); }

        static std::vector<int> waitEnded(
            LuauAudioImpl& impl,
            std::size_t count,
            std::chrono::milliseconds limit = 3000ms
        ) {
            std::vector<int> all;
            auto end = std::chrono::steady_clock::now() + limit;
            while (all.size() < count && std::chrono::steady_clock::now() < end) {
                for (int id : impl.collectEnded())
                    all.push_back(id);
                std::this_thread::sleep_for(5ms);
            }
            return all;
        }
    };
}

TEST_F(LuauAudioImplTest, OpensTheDeviceOnFirstUse) {
    LuauAudioImpl impl;
    EXPECT_TRUE(impl.available());
    EXPECT_TRUE(impl.unavailableReason().empty());
}

TEST_F(LuauAudioImplTest, LoadReportsDurationAndFormat) {
    LuauAudioImpl impl;
    auto id = impl.load(wav(1, 8000, 4000), kLimit);
    ASSERT_TRUE(id) << id.error();
    auto info = impl.soundInfo(*id);
    ASSERT_TRUE(info);
    EXPECT_EQ(info->channels, 1);
    EXPECT_EQ(info->sampleRate, 8000);
    EXPECT_DOUBLE_EQ(info->duration, 0.5);
}

TEST_F(LuauAudioImplTest, LoadRespectsTheByteLimit) {
    LuauAudioImpl impl;
    auto small = impl.load(wav(1, 8000, 4000), 1000);
    ASSERT_FALSE(small);
    EXPECT_THAT(small.error(), testing::HasSubstr("larger than 1000 bytes"));
    EXPECT_TRUE(impl.load(wav(1, 8000, 4000), 8000));
}

TEST_F(LuauAudioImplTest, LoadRejectsBadAndMultichannelData) {
    LuauAudioImpl impl;
    EXPECT_FALSE(impl.load("not audio", kLimit));
    auto six = impl.load(wav(6, 8000, 100), kLimit);
    ASSERT_FALSE(six);
    EXPECT_THAT(six.error(), testing::HasSubstr("mono and stereo"));
}

TEST_F(LuauAudioImplTest, IdsAreNeverReused) {
    LuauAudioImpl impl;
    auto a = impl.load(wav(1, 8000, 100), kLimit);
    ASSERT_TRUE(a);
    ASSERT_TRUE(impl.unload(*a));
    auto b = impl.load(wav(1, 8000, 100), kLimit);
    ASSERT_TRUE(b);
    EXPECT_NE(*a, *b);
    EXPECT_FALSE(impl.soundInfo(*a));
    EXPECT_FALSE(impl.unload(*a));
}

TEST_F(LuauAudioImplTest, VoiceEndsAndIsReportedOnce) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 400), kLimit);
    ASSERT_TRUE(sound);
    auto voice = impl.play(*sound, {});
    ASSERT_TRUE(voice) << voice.error();
    EXPECT_EQ(impl.finiteVoices(), 1u);

    EXPECT_EQ(waitEnded(impl, 1), std::vector<int>{*voice});
    EXPECT_EQ(impl.finiteVoices(), 0u);
    EXPECT_FALSE(impl.isPlaying(*voice));
    EXPECT_TRUE(impl.collectEnded().empty());
}

TEST_F(LuauAudioImplTest, NotifierRunsWhenAVoiceEnds) {
    LuauAudioImpl impl;
    std::atomic<int> calls{0};
    impl.setEndedNotifier([&calls] { calls++; });
    auto sound = impl.load(wav(1, 8000, 400), kLimit);
    ASSERT_TRUE(sound);
    auto voice = impl.play(*sound, {});
    ASSERT_TRUE(voice);

    auto end = std::chrono::steady_clock::now() + 3000ms;
    while (calls == 0 && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(5ms);
    EXPECT_GE(calls.load(), 1);
    EXPECT_EQ(impl.collectEnded(), std::vector<int>{*voice});
}

TEST_F(LuauAudioImplTest, NotifierDoesNotRunForLoopingVoices) {
    LuauAudioImpl impl;
    std::atomic<int> calls{0};
    impl.setEndedNotifier([&calls] { calls++; });
    auto sound = impl.load(wav(1, 8000, 400), kLimit);
    ASSERT_TRUE(sound);
    luau::object::PlayOptions options;
    options.loop = true;
    ASSERT_TRUE(impl.play(*sound, options));

    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(calls.load(), 0);
}

TEST_F(LuauAudioImplTest, LateEventDoesNotEndAVoiceReusingTheSource) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 80000), kLimit);
    ASSERT_TRUE(sound);
    auto a = impl.play(*sound, {});
    ASSERT_TRUE(a);
    ASSERT_TRUE(impl.stop(*a));
    auto b = impl.play(*sound, {});
    ASSERT_TRUE(b);

    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(impl.collectEnded(), std::vector<int>{*a});
    EXPECT_TRUE(impl.isPlaying(*b));
}

TEST_F(LuauAudioImplTest, StoppingAnEndedVoiceBeforeCollectReportsItOnce) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 160), kLimit);
    ASSERT_TRUE(sound);
    auto voice = impl.play(*sound, {});
    ASSERT_TRUE(voice);

    std::this_thread::sleep_for(200ms);
    impl.stop(*voice);
    EXPECT_EQ(impl.collectEnded(), std::vector<int>{*voice});
    EXPECT_TRUE(impl.collectEnded().empty());
}

TEST_F(LuauAudioImplTest, CloseIsIdempotentAndSilencesTheNotifier) {
    LuauAudioImpl impl;
    std::atomic<int> calls{0};
    impl.setEndedNotifier([&calls] { calls++; });
    auto sound = impl.load(wav(1, 8000, 400), kLimit);
    ASSERT_TRUE(sound);
    ASSERT_TRUE(impl.play(*sound, {}));

    impl.close();
    impl.close();
    int before = calls;
    std::this_thread::sleep_for(150ms);
    EXPECT_EQ(calls.load(), before);
    EXPECT_FALSE(impl.available());
}

TEST_F(LuauAudioImplTest, StopReportsTheVoiceOnNextCollect) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 80000), kLimit);
    ASSERT_TRUE(sound);
    auto voice = impl.play(*sound, {});
    ASSERT_TRUE(voice);

    EXPECT_TRUE(impl.stop(*voice));
    EXPECT_FALSE(impl.stop(*voice));
    EXPECT_EQ(impl.collectEnded(), std::vector<int>{*voice});
}

TEST_F(LuauAudioImplTest, LoopingVoiceDoesNotEndOrKeepTheAppBusy) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 400), kLimit);
    ASSERT_TRUE(sound);
    luau::object::PlayOptions options;
    options.loop = true;
    auto voice = impl.play(*sound, options);
    ASSERT_TRUE(voice);

    std::this_thread::sleep_for(150ms);
    EXPECT_TRUE(impl.collectEnded().empty());
    EXPECT_EQ(impl.finiteVoices(), 0u);

    luau::object::VoiceUpdate update;
    update.loop = false;
    EXPECT_TRUE(impl.update(*voice, update));
    EXPECT_EQ(impl.finiteVoices(), 1u);
    EXPECT_EQ(waitEnded(impl, 1), std::vector<int>{*voice});
}

TEST_F(LuauAudioImplTest, PausedVoiceStaysUntilResumed) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 800), kLimit);
    ASSERT_TRUE(sound);
    auto voice = impl.play(*sound, {});
    ASSERT_TRUE(voice);

    EXPECT_TRUE(impl.pause(*voice));
    EXPECT_FALSE(impl.isPlaying(*voice));
    EXPECT_EQ(impl.finiteVoices(), 0u);
    std::this_thread::sleep_for(250ms);
    EXPECT_TRUE(impl.collectEnded().empty());

    EXPECT_TRUE(impl.resume(*voice));
    EXPECT_EQ(waitEnded(impl, 1), std::vector<int>{*voice});
}

TEST_F(LuauAudioImplTest, PausingAnEndedVoiceBeforeCollectStillReportsIt) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 160), kLimit);
    ASSERT_TRUE(sound);
    auto voice = impl.play(*sound, {});
    ASSERT_TRUE(voice);

    std::this_thread::sleep_for(200ms);
    EXPECT_FALSE(impl.pause(*voice));
    EXPECT_EQ(impl.finiteVoices(), 1u);
    EXPECT_EQ(impl.collectEnded(), std::vector<int>{*voice});
    EXPECT_TRUE(impl.collectEnded().empty());
}

TEST_F(LuauAudioImplTest, UnloadStopsVoicesUsingTheSound) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 80000), kLimit);
    ASSERT_TRUE(sound);
    auto a = impl.play(*sound, {});
    auto b = impl.play(*sound, {});
    ASSERT_TRUE(a && b);

    EXPECT_TRUE(impl.unload(*sound));
    auto ended = impl.collectEnded();
    std::ranges::sort(ended);
    EXPECT_EQ(ended, (std::vector<int>{*a, *b}));
    EXPECT_FALSE(impl.play(*sound, {}));
}

TEST_F(LuauAudioImplTest, VoiceCountIsLimited) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 80000), kLimit);
    ASSERT_TRUE(sound);
    for (std::size_t i = 0; i < luau::object::kMaxVoices; i++)
        ASSERT_TRUE(impl.play(*sound, {})) << i;
    auto over = impl.play(*sound, {});
    ASSERT_FALSE(over);
    EXPECT_THAT(over.error(), testing::HasSubstr("too many voices"));
}

TEST_F(LuauAudioImplTest, GainLimitsAreAcceptedOnPlayAndUpdate) {
    LuauAudioImpl impl;
    auto sound = impl.load(wav(1, 8000, 80000), kLimit);
    ASSERT_TRUE(sound);
    luau::object::PlayOptions options;
    options.volume = 3.0f;
    options.minGain = 0.2f;
    options.maxGain = 2.0f;
    auto voice = impl.play(*sound, options);
    ASSERT_TRUE(voice) << voice.error();

    luau::object::VoiceUpdate update;
    update.maxGain = 5.0f;
    EXPECT_TRUE(impl.update(*voice, update));
}

TEST_F(LuauAudioImplTest, UnknownIdsAreIgnored) {
    LuauAudioImpl impl;
    ASSERT_TRUE(impl.available());
    EXPECT_FALSE(impl.stop(99));
    EXPECT_FALSE(impl.pause(99));
    EXPECT_FALSE(impl.resume(99));
    EXPECT_FALSE(impl.isPlaying(99));
    EXPECT_FALSE(impl.update(99, {}));
    EXPECT_FALSE(impl.play(99, {}));
}

TEST_F(LuauAudioImplTest, MasterVolumeIsKeptBeforeTheDeviceOpens) {
    LuauAudioImpl impl;
    impl.setMasterVolume(0.25f);
    EXPECT_FLOAT_EQ(impl.masterVolume(), 0.25f);
    ASSERT_TRUE(impl.available());
    EXPECT_FLOAT_EQ(impl.masterVolume(), 0.25f);
}
