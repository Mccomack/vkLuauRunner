#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::object::AudioBackend;
using luau::object::AudioObject;
using luau::object::Listener;
using luau::object::PlayOptions;
using luau::object::SoundId;
using luau::object::SoundInfo;
using luau::object::VoiceId;
using luau::object::VoiceUpdate;

namespace {
    struct FakeAudio : AudioBackend {
        bool open = true;
        std::string reason = "no audio output device";
        std::string lastBytes;
        std::size_t lastMaxBytes = 0;
        PlayOptions lastPlay;
        VoiceUpdate lastUpdate;
        Listener listener;
        float master = 1.0f;
        std::vector<VoiceId> ended;
        std::set<SoundId> sounds;
        std::set<VoiceId> voices;
        std::set<VoiceId> paused;
        SoundId lastSound = 0;
        VoiceId lastVoice = 0;

        bool available() override { return open; }
        std::string unavailableReason() const override { return reason; }

        std::expected<SoundId, std::string> load(
            std::string_view bytes,
            std::size_t maxBytes
        ) override {
            lastBytes = bytes;
            lastMaxBytes = maxBytes;
            if (bytes == "bad")
                return std::unexpected("unsupported audio format");
            sounds.insert(++lastSound);
            return lastSound;
        }
        std::optional<SoundInfo> soundInfo(SoundId id) const override {
            if (!sounds.contains(id))
                return std::nullopt;
            return SoundInfo{1.5, 2, 44100};
        }
        bool unload(SoundId id) override { return sounds.erase(id) > 0; }

        std::expected<VoiceId, std::string> play(
            SoundId id,
            const PlayOptions& options
        ) override {
            if (!sounds.contains(id))
                return std::unexpected("unknown sound");
            lastPlay = options;
            voices.insert(++lastVoice);
            return lastVoice;
        }
        bool stop(VoiceId id) override { return voices.erase(id) > 0; }
        bool pause(VoiceId id) override {
            if (!voices.contains(id))
                return false;
            paused.insert(id);
            return true;
        }
        bool resume(VoiceId id) override {
            if (!voices.contains(id))
                return false;
            paused.erase(id);
            return true;
        }
        bool isPlaying(VoiceId id) const override {
            return voices.contains(id) && !paused.contains(id);
        }
        bool update(VoiceId id, const VoiceUpdate& u) override {
            if (!voices.contains(id))
                return false;
            lastUpdate = u;
            return true;
        }
        void setMasterVolume(float v) override { master = v; }
        float masterVolume() const override { return master; }
        void setListener(const Listener& l) override { listener = l; }
        std::vector<VoiceId> collectEnded() override {
            return std::exchange(ended, {});
        }
        std::size_t finiteVoices() const override { return voices.size(); }
    };

    struct Fixture {
        FakeAudio fake;
        AudioObject audio{fake};
        std::unique_ptr<luau::State> main;

        explicit Fixture(luau::Capability caps = luau::kDefaultCapabilities)
            : main(std::make_unique<luau::State>(caps)) {
            luau::global::registerDefaultFunctions(**main);
            luau::object::addService(**main, audio.info());
            luau::sandbox(*main);
        }

        std::string run(const std::string& src) {
            return exec("local Audio = engine:GetService('Audio') " + src);
        }

        std::string exec(const std::string& src) {
            luau::Environment env(*main);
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

        std::string error(const std::string& src) {
            try {
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 2000ms) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }
    };
}

TEST(Audio, LoadReturnsAnIdAndPassesTheBytes) {
    Fixture f;
    EXPECT_THAT(f.run("print(Audio:Load('RIFFdata'))"), testing::HasSubstr("1"));
    EXPECT_EQ(f.fake.lastBytes, "RIFFdata");
}

TEST(Audio, LoadAcceptsABuffer) {
    Fixture f;
    f.run("local b = buffer.create(4) buffer.writeu8(b, 0, 65) print(Audio:Load(b))");
    EXPECT_EQ(f.fake.lastBytes.size(), 4u);
    EXPECT_EQ(f.fake.lastBytes[0], 'A');
}

TEST(Audio, LoadUsesTheDefaultLimitAndAcceptsMaxBytes) {
    Fixture f;
    f.run("Audio:Load('x')");
    EXPECT_EQ(f.fake.lastMaxBytes, luau::object::kDefaultMaxSoundBytes);

    f.run("Audio:Load('x', { MaxBytes = 1000000000 })");
    EXPECT_EQ(f.fake.lastMaxBytes, 1000000000u);
}

TEST(Audio, MaxBytesStopsAtTheApiLimit) {
    Fixture f;
    f.run("Audio:Load('x', { MaxBytes = 2147483647 })");
    EXPECT_EQ(f.fake.lastMaxBytes, luau::object::kMaxSoundBytes);
    EXPECT_THAT(
        f.error("Audio:Load('x', { MaxBytes = 2147483648 })"),
        testing::HasSubstr("between 1 and 2147483647")
    );
}

TEST(Audio, LoadRejectsBadMaxBytes) {
    Fixture f;
    for (const char* v : {"0", "-5", "1.5", "0/0", "math.huge", "'big'"})
        EXPECT_NE(
            f.error(std::format("Audio:Load('x', {{ MaxBytes = {} }})", v)), ""
        ) << v;
    EXPECT_THAT(
        f.error("Audio:Load('x', { Max = 5 })"),
        testing::HasSubstr("unknown option 'Max'")
    );
}

TEST(Audio, LoadFailureIsNilAndAReason) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(Audio:Load('bad'))"),
        testing::HasSubstr("nil\tunsupported audio format")
    );
}

TEST(Audio, UnavailableDeviceFailsWithoutThrowing) {
    Fixture f;
    f.fake.open = false;
    EXPECT_THAT(
        f.run("print(Audio.Available, Audio:Load('x'))"),
        testing::HasSubstr("false\tnil\tno audio output device")
    );
}

TEST(Audio, LoadRequiresAStringOrBuffer) {
    Fixture f;
    EXPECT_NE(f.error("Audio:Load(5)"), "");
    EXPECT_NE(f.error("Audio:Load({})"), "");
}

TEST(Audio, SoundInfoIsATableOrNil) {
    Fixture f;
    EXPECT_THAT(
        f.run("local s = Audio:Load('x') local i = Audio:GetSoundInfo(s) "
              "print(i.Duration, i.Channels, i.SampleRate, Audio:GetSoundInfo(99))"),
        testing::HasSubstr("1.5\t2\t44100\tnil")
    );
}

TEST(Audio, UnloadForgetsTheSound) {
    Fixture f;
    EXPECT_THAT(
        f.run("local s = Audio:Load('x') print(Audio:Unload(s), Audio:Unload(s))"),
        testing::HasSubstr("true\tfalse")
    );
}

TEST(Audio, PlayPassesOptions) {
    Fixture f;
    f.run(R"(
        local s = Audio:Load('x')
        Audio:Play(s, { Volume = 0.5, Speed = 2, Loop = true, Position = vector.create(1, 2, 3) })
    )");
    EXPECT_FLOAT_EQ(f.fake.lastPlay.volume, 0.5f);
    EXPECT_FLOAT_EQ(f.fake.lastPlay.speed, 2.0f);
    EXPECT_TRUE(f.fake.lastPlay.loop);
    ASSERT_TRUE(f.fake.lastPlay.position);
    EXPECT_EQ(*f.fake.lastPlay.position, (luau::object::Vec3{1, 2, 3}));
}

TEST(Audio, PlayDefaults) {
    Fixture f;
    f.run("Audio:Play(Audio:Load('x'))");
    EXPECT_FLOAT_EQ(f.fake.lastPlay.volume, 1.0f);
    EXPECT_FLOAT_EQ(f.fake.lastPlay.speed, 1.0f);
    EXPECT_FALSE(f.fake.lastPlay.loop);
    EXPECT_FALSE(f.fake.lastPlay.position);
}

TEST(Audio, PlayOfUnknownSoundIsNilAndAReason) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(Audio:Play(42))"), testing::HasSubstr("nil\tunknown sound")
    );
}

TEST(Audio, MisusedOptionsAreScriptErrors) {
    Fixture f;
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), { Volume = -0.1 })"),
        testing::HasSubstr("Volume must be a finite number, 0 or more")
    );
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), { Volume = 'loud' })"),
        testing::HasSubstr("Volume must be a number")
    );
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), { Speed = 0 })"),
        testing::HasSubstr("Speed must be a number between")
    );
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), { Loop = 1 })"),
        testing::HasSubstr("Loop must be a boolean")
    );
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), { Position = {1, 2, 3} })"),
        testing::HasSubstr("Position must be a vector")
    );
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), { Volum = 1 })"),
        testing::HasSubstr("unknown option 'Volum'")
    );
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), 5)"), testing::Not(testing::IsEmpty())
    );
}

TEST(Audio, NanAndInfiniteVolumesAreRejected) {
    Fixture f;
    for (const char* v : {"0/0", "math.huge", "-math.huge", "1e300"})
        EXPECT_THAT(
            f.error(std::format("Audio:Play(Audio:Load('x'), {{ Volume = {} }})", v)),
            testing::HasSubstr("finite number")
        ) << v;
}

TEST(Audio, GainLimitsArePassedToPlayAndSetVoice) {
    Fixture f;
    f.run("local v = Audio:Play(Audio:Load('x'), { MinGain = 0.1, MaxGain = 2 })");
    ASSERT_TRUE(f.fake.lastPlay.minGain);
    ASSERT_TRUE(f.fake.lastPlay.maxGain);
    EXPECT_FLOAT_EQ(*f.fake.lastPlay.minGain, 0.1f);
    EXPECT_FLOAT_EQ(*f.fake.lastPlay.maxGain, 2.0f);

    f.run("local v = Audio:Play(Audio:Load('x')) Audio:SetVoice(v, { MaxGain = 0.5 })");
    EXPECT_FALSE(f.fake.lastUpdate.minGain);
    ASSERT_TRUE(f.fake.lastUpdate.maxGain);
    EXPECT_FLOAT_EQ(*f.fake.lastUpdate.maxGain, 0.5f);
}

TEST(Audio, GainLimitsDefaultToUnset) {
    Fixture f;
    f.run("Audio:Play(Audio:Load('x'))");
    EXPECT_FALSE(f.fake.lastPlay.minGain);
    EXPECT_FALSE(f.fake.lastPlay.maxGain);
}

TEST(Audio, BadGainLimitsAreScriptErrors) {
    Fixture f;
    for (const char* opt : {"MinGain = -1", "MaxGain = 0/0", "MaxGain = math.huge", "MinGain = 'x'"})
        EXPECT_NE(
            f.error(std::format("Audio:Play(Audio:Load('x'), {{ {} }})", opt)), ""
        ) << opt;
    EXPECT_THAT(
        f.error("Audio:Play(Audio:Load('x'), { MinGain = 2, MaxGain = 1 })"),
        testing::HasSubstr("MinGain must not exceed MaxGain")
    );
    EXPECT_THAT(
        f.error("local v = Audio:Play(Audio:Load('x')) Audio:SetVoice(v, { MinGain = 2, MaxGain = 1 })"),
        testing::HasSubstr("MinGain must not exceed MaxGain")
    );
}

TEST(Audio, VolumeAboveOneIsAllowed) {
    Fixture f;
    f.run("Audio:Play(Audio:Load('x'), { Volume = 8 })");
    EXPECT_FLOAT_EQ(f.fake.lastPlay.volume, 8.0f);

    f.run("Audio.MasterVolume = 3");
    EXPECT_FLOAT_EQ(f.fake.master, 3.0f);
}

TEST(Audio, VoiceControlForwardsToTheBackend) {
    Fixture f;
    EXPECT_THAT(
        f.run(R"(
            local v = Audio:Play(Audio:Load('x'))
            print(Audio:IsPlaying(v), Audio:Pause(v), Audio:IsPlaying(v), Audio:Resume(v), Audio:IsPlaying(v))
            print(Audio:Stop(v), Audio:Stop(v), Audio:Pause(v), Audio:IsPlaying(v))
        )"),
        testing::AllOf(
            testing::HasSubstr("true\ttrue\tfalse\ttrue\ttrue"),
            testing::HasSubstr("true\tfalse\tfalse\tfalse")
        )
    );
}

TEST(Audio, SetVoiceDistinguishesKeepAndClearPosition) {
    Fixture f;
    f.run("local v = Audio:Play(Audio:Load('x')) Audio:SetVoice(v, { Volume = 0.2 })");
    EXPECT_TRUE(f.fake.lastUpdate.volume);
    EXPECT_FALSE(f.fake.lastUpdate.position);

    f.run("local v = Audio:Play(Audio:Load('x')) Audio:SetVoice(v, { Position = false })");
    ASSERT_TRUE(f.fake.lastUpdate.position);
    EXPECT_FALSE(*f.fake.lastUpdate.position);

    f.run("local v = Audio:Play(Audio:Load('x')) Audio:SetVoice(v, { Position = vector.create(0, 0, -1) })");
    ASSERT_TRUE(f.fake.lastUpdate.position);
    ASSERT_TRUE(*f.fake.lastUpdate.position);
}

TEST(Audio, SetVoiceOnAGoneVoiceIsFalse) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(Audio:SetVoice(77, { Volume = 1 }))"),
        testing::HasSubstr("false")
    );
}

TEST(Audio, ListenerDefaultsForwardAndUp) {
    Fixture f;
    f.run("Audio:SetListener(vector.create(4, 5, 6))");
    EXPECT_EQ(f.fake.listener.position, (luau::object::Vec3{4, 5, 6}));
    EXPECT_EQ(f.fake.listener.forward, (luau::object::Vec3{0, 0, -1}));
    EXPECT_EQ(f.fake.listener.up, (luau::object::Vec3{0, 1, 0}));

    f.run("Audio:SetListener(vector.create(0, 0, 0), vector.create(1, 0, 0), vector.create(0, 0, 1))");
    EXPECT_EQ(f.fake.listener.forward, (luau::object::Vec3{1, 0, 0}));
    EXPECT_EQ(f.fake.listener.up, (luau::object::Vec3{0, 0, 1}));
}

TEST(Audio, MasterVolumeReadsAndWrites) {
    Fixture f;
    EXPECT_THAT(f.run("print(Audio.MasterVolume)"), testing::HasSubstr("1"));
    f.run("Audio.MasterVolume = 0.5");
    EXPECT_FLOAT_EQ(f.fake.master, 0.5f);
    EXPECT_NE(f.error("Audio.MasterVolume = -1"), "");
    EXPECT_FLOAT_EQ(f.fake.master, 0.5f);
}

TEST(Audio, AvailableIsReadOnly) {
    Fixture f;
    EXPECT_THAT(f.run("print(Audio.Available)"), testing::HasSubstr("true"));
    EXPECT_NE(f.error("Audio.Available = false"), "");
}

TEST(Audio, EndedFiresOncePerFinishedVoiceAfterPoll) {
    Fixture f;
    f.run("Audio.Ended:Connect(function(v) print('ended#' .. v) end)");
    f.fake.ended = {3, 5};
    f.audio.poll();
    std::string out = Fixture::pump();
    EXPECT_THAT(out, testing::HasSubstr("ended#3"));
    EXPECT_THAT(out, testing::HasSubstr("ended#5"));

    f.audio.poll();
    EXPECT_EQ(Fixture::pump(), "");
}

TEST(Audio, BusyFollowsFiniteVoices) {
    Fixture f;
    EXPECT_FALSE(f.audio.busy());
    f.run("Audio:Play(Audio:Load('x'))");
    EXPECT_TRUE(f.audio.busy());
}

TEST(Audio, ServiceNeedsTheAudioCapability) {
    Fixture f(luau::kDefaultCapabilities & ~luau::Capability::eAudio);
    EXPECT_THAT(
        f.error("print(1)"), testing::HasSubstr("permission: \"audio\"")
    );
}

TEST(Audio, AudioIsInTheDefaultBundle) {
    EXPECT_TRUE(
        luau::hasAll(luau::kDefaultCapabilities, luau::Capability::eAudio)
    );
}
