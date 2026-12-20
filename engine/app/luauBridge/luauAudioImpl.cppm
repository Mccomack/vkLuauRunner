module;
#define AL_ALEXT_PROTOTYPES 1
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>

export module luauAudioImpl;
import luau;
import audioDecode;
import logger;

import std;

// 메인 스레드 전용. OpenAL 컨텍스트는 처음 쓸 때 엶
// OpenAL 이벤트는 깨우기 신호일 뿐: 링 버퍼가 차면 이벤트를 버리므로
// 끝난 보이스는 collectEnded가 소스 상태로 직접 찾음
export class LuauAudioImpl : public luau::object::AudioBackend {
   private:
    using SoundId = luau::object::SoundId;
    using VoiceId = luau::object::VoiceId;

    struct Sound {
        ALuint buffer = 0;
        luau::object::SoundInfo info;
    };

    struct Voice {
        ALuint source = 0;
        SoundId sound = 0;
        bool loop = false;
        bool paused = false;
    };

    ALCdevice* device = nullptr;
    ALCcontext* context = nullptr;
    bool opened = false;
    std::string failure;

    float master = 1.0f;
    luau::object::Listener listener;

    std::unordered_map<SoundId, Sound> sounds;
    std::unordered_map<VoiceId, Voice> voices;
    std::vector<VoiceId> stopped;

    // open 전에 정해 두고 이후 읽기만 함
    std::function<void()> notifier;
    SoundId lastSound = 0;
    VoiceId lastVoice = 0;

    static void applyPosition(
        ALuint source,
        const std::optional<luau::object::Vec3>& position
    ) {
        if (position) {
            alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
            alSource3f(
                source,
                AL_POSITION,
                (*position)[0],
                (*position)[1],
                (*position)[2]
            );
        } else {
            alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
            alSource3f(source, AL_POSITION, 0, 0, 0);
        }
    }

    void applyListener() {
        alListener3f(
            AL_POSITION,
            listener.position[0],
            listener.position[1],
            listener.position[2]
        );
        const ALfloat orientation[6] = {
            listener.forward[0], listener.forward[1], listener.forward[2],
            listener.up[0],      listener.up[1],      listener.up[2],
        };
        alListenerfv(AL_ORIENTATION, orientation);
    }

    // OpenAL 이벤트 스레드에서 불림: AL 함수 호출 금지
    static void AL_APIENTRY onEvent(
        ALenum type,
        ALuint,
        ALuint state,
        ALsizei,
        const ALchar*,
        void* user
    ) noexcept {
        if (type != AL_EVENT_TYPE_SOURCE_STATE_CHANGED_SOFT ||
            state != AL_STOPPED)
            return;
        auto* self = static_cast<LuauAudioImpl*>(user);
        try {
            if (self->notifier)
                self->notifier();
        } catch (...) {
        }
    }

    void open() {
        if (opened)
            return;
        opened = true;

        device = alcOpenDevice(nullptr);
        if (!device) {
            failure = "no audio output device";
            return;
        }
        context = alcCreateContext(device, nullptr);
        if (!context || !alcMakeContextCurrent(context)) {
            failure = "cannot create audio context";
            if (context)
                alcDestroyContext(context);
            context = nullptr;
            alcCloseDevice(device);
            device = nullptr;
            return;
        }
        if (!alIsExtensionPresent("AL_SOFT_events")) {
            failure = "OpenAL events are not supported";
            close();
            return;
        }
        alGetError();
        const ALenum stateChanged = AL_EVENT_TYPE_SOURCE_STATE_CHANGED_SOFT;
        alEventControlSOFT(1, &stateChanged, AL_TRUE);
        alEventCallbackSOFT(&LuauAudioImpl::onEvent, this);
        alListenerf(AL_GAIN, master);
        applyListener();
    }

    void release(VoiceId id, std::unordered_map<VoiceId, Voice>::iterator it) {
        alSourceStop(it->second.source);
        alDeleteSources(1, &it->second.source);
        voices.erase(it);
        stopped.push_back(id);
    }

   public:
    LuauAudioImpl() = default;

    ~LuauAudioImpl() { close(); }

    // 소스가 멈출 때 이벤트 스레드에서 불림: 오래 걸리거나 막히면 안 됨
    // 이벤트가 버려질 수 있으니 이것만 믿지 말 것. 장치를 열기 전에만
    void setEndedNotifier(std::function<void()> fn) { notifier = std::move(fn); }

    // 이후 notifier는 불리지 않음. 여러 번 불러도 됨
    void close() {
        if (!context)
            return;
        // 진행 중인 콜백이 끝나기를 기다림
        alEventCallbackSOFT(nullptr, nullptr);
        for (auto& [id, v] : voices) {
            alSourceStop(v.source);
            alDeleteSources(1, &v.source);
        }
        voices.clear();
        for (auto& [id, s] : sounds)
            alDeleteBuffers(1, &s.buffer);
        sounds.clear();
        alcMakeContextCurrent(nullptr);
        alcDestroyContext(context);
        alcCloseDevice(device);
        context = nullptr;
        device = nullptr;
    }

    LuauAudioImpl(const LuauAudioImpl&) = delete;
    LuauAudioImpl& operator=(const LuauAudioImpl&) = delete;

    bool available() override {
        open();
        return context != nullptr;
    }

    std::string unavailableReason() const override { return failure; }

    std::expected<SoundId, std::string> load(
        std::string_view bytes,
        std::size_t maxBytes
    ) override {
        if (!available())
            return std::unexpected(failure);

        auto pcm = audio::decode(bytes, maxBytes);
        if (!pcm)
            return std::unexpected(pcm.error());
        if (pcm->channels > 2)
            return std::unexpected("only mono and stereo audio is supported");

        ALuint buffer = 0;
        alGetError();
        alGenBuffers(1, &buffer);
        alBufferData(
            buffer,
            pcm->channels == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16,
            pcm->samples.data(),
            static_cast<ALsizei>(pcm->samples.size() * sizeof(std::int16_t)),
            pcm->sampleRate
        );
        if (alGetError() != AL_NO_ERROR) {
            alDeleteBuffers(1, &buffer);
            return std::unexpected("cannot upload audio");
        }

        SoundId id = ++lastSound;
        sounds[id] = Sound{
            buffer,
            {static_cast<double>(pcm->frames()) / pcm->sampleRate,
             pcm->channels,
             pcm->sampleRate},
        };
        return id;
    }

    std::optional<luau::object::SoundInfo> soundInfo(SoundId id) const override {
        auto it = sounds.find(id);
        if (it == sounds.end())
            return std::nullopt;
        return it->second.info;
    }

    bool unload(SoundId id) override {
        auto it = sounds.find(id);
        if (it == sounds.end())
            return false;
        for (auto v = voices.begin(); v != voices.end();) {
            auto next = std::next(v);
            if (v->second.sound == id)
                release(v->first, v);
            v = next;
        }
        alDeleteBuffers(1, &it->second.buffer);
        sounds.erase(it);
        return true;
    }

    std::expected<VoiceId, std::string> play(
        SoundId id,
        const luau::object::PlayOptions& options
    ) override {
        auto sound = sounds.find(id);
        if (sound == sounds.end())
            return std::unexpected("unknown sound");
        if (voices.size() >= luau::object::kMaxVoices)
            return std::unexpected("too many voices");

        ALuint source = 0;
        alGetError();
        alGenSources(1, &source);
        if (alGetError() != AL_NO_ERROR)
            return std::unexpected("too many voices");

        alSourcei(source, AL_BUFFER, static_cast<ALint>(sound->second.buffer));
        alSourcef(source, AL_MIN_GAIN, options.minGain.value_or(0.0f));
        alSourcef(source, AL_MAX_GAIN, options.maxGain.value_or(1.0f));
        alSourcef(source, AL_GAIN, options.volume);
        alSourcef(source, AL_PITCH, options.speed);
        alSourcei(source, AL_LOOPING, options.loop ? AL_TRUE : AL_FALSE);
        applyPosition(source, options.position);
        alSourcePlay(source);
        if (alGetError() != AL_NO_ERROR) {
            alDeleteSources(1, &source);
            return std::unexpected("cannot play audio");
        }

        VoiceId voice = ++lastVoice;
        voices[voice] = Voice{source, id, options.loop, false};
        return voice;
    }

    bool stop(VoiceId id) override {
        auto it = voices.find(id);
        if (it == voices.end())
            return false;
        release(id, it);
        return true;
    }

    bool pause(VoiceId id) override {
        auto it = voices.find(id);
        if (it == voices.end())
            return false;
        // 멈춘 소스의 alSourcePause는 무시됨: paused를 세우면 정리에서 빠짐
        ALint state = AL_STOPPED;
        alGetSourcei(it->second.source, AL_SOURCE_STATE, &state);
        if (state == AL_STOPPED)
            return false;
        alSourcePause(it->second.source);
        it->second.paused = true;
        return true;
    }

    bool resume(VoiceId id) override {
        auto it = voices.find(id);
        if (it == voices.end())
            return false;
        if (it->second.paused) {
            alSourcePlay(it->second.source);
            it->second.paused = false;
        }
        return true;
    }

    bool isPlaying(VoiceId id) const override {
        auto it = voices.find(id);
        if (it == voices.end())
            return false;
        ALint state = AL_STOPPED;
        alGetSourcei(it->second.source, AL_SOURCE_STATE, &state);
        return state == AL_PLAYING;
    }

    bool update(VoiceId id, const luau::object::VoiceUpdate& u) override {
        auto it = voices.find(id);
        if (it == voices.end())
            return false;
        ALuint source = it->second.source;
        if (u.volume)
            alSourcef(source, AL_GAIN, *u.volume);
        if (u.speed)
            alSourcef(source, AL_PITCH, *u.speed);
        if (u.minGain)
            alSourcef(source, AL_MIN_GAIN, *u.minGain);
        if (u.maxGain)
            alSourcef(source, AL_MAX_GAIN, *u.maxGain);
        if (u.loop) {
            alSourcei(source, AL_LOOPING, *u.loop ? AL_TRUE : AL_FALSE);
            it->second.loop = *u.loop;
        }
        if (u.position)
            applyPosition(source, *u.position);
        return true;
    }

    void setMasterVolume(float volume) override {
        master = volume;
        if (context)
            alListenerf(AL_GAIN, master);
    }

    float masterVolume() const override { return master; }

    void setListener(const luau::object::Listener& l) override {
        listener = l;
        if (context)
            applyListener();
    }

    std::vector<VoiceId> collectEnded() override {
        std::vector<VoiceId> out = std::move(stopped);
        stopped.clear();
        for (auto it = voices.begin(); it != voices.end();) {
            auto next = std::next(it);
            ALint state = AL_PLAYING;
            alGetSourcei(it->second.source, AL_SOURCE_STATE, &state);
            if (!it->second.paused && state == AL_STOPPED) {
                alDeleteSources(1, &it->second.source);
                out.push_back(it->first);
                voices.erase(it);
            }
            it = next;
        }
        return out;
    }

    std::size_t finiteVoices() const override {
        std::size_t n = 0;
        for (const auto& [id, v] : voices)
            if (!v.loop && !v.paused)
                n++;
        return n;
    }
};
