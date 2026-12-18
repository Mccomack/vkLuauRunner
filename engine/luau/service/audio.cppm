export module luau:service.audio;
import signal_safe;

import std;

export namespace luau::object {
    // 0은 없는 id. 한 번 쓴 id는 다시 쓰지 않음
    using SoundId = int;
    using VoiceId = int;
    using Vec3 = std::array<float, 3>;

    constexpr float kMinSpeed = 0.1f;
    constexpr float kMaxSpeed = 10.0f;
    constexpr std::size_t kMaxVoices = 64;
    // 디코딩한 PCM 크기 기본 상한
    constexpr std::size_t kDefaultMaxSoundBytes = 256u * 1024 * 1024;
    // 소리 하나의 절대 상한: OpenAL이 버퍼 크기를 32비트 정수로 받음
    constexpr std::size_t kMaxSoundBytes = 0x7fffffff;

    struct SoundInfo {
        double duration = 0;
        int channels = 0;
        int sampleRate = 0;
    };

    struct PlayOptions {
        float volume = 1.0f;
        float speed = 1.0f;
        bool loop = false;
        // 거리 감쇠까지 거친 최종 gain의 하한과 상한. 비면 0과 1
        std::optional<float> minGain;
        std::optional<float> maxGain;
        // 모노 소리만 위치가 먹음
        std::optional<Vec3> position;
    };

    struct VoiceUpdate {
        std::optional<float> volume;
        std::optional<float> speed;
        std::optional<bool> loop;
        std::optional<float> minGain;
        std::optional<float> maxGain;
        // 바깥 nullopt는 그대로, 안쪽 nullopt는 위치 해제
        std::optional<std::optional<Vec3>> position;
    };

    struct Listener {
        Vec3 position{0, 0, 0};
        Vec3 forward{0, 0, -1};
        Vec3 up{0, 1, 0};
    };

    // 규칙에 어긋나면 std::invalid_argument
    float checkVolume(double v);
    // name은 오류 문구용
    float checkGainLimit(double v, std::string_view name);
    float checkSpeed(double v);

    // 메인 스레드에서만 부름
    class AudioBackend {
       public:
        virtual ~AudioBackend() = default;

        // 처음 부를 때 장치를 엶. 실패는 이유를 남기고 false
        virtual bool available() = 0;
        virtual std::string unavailableReason() const = 0;

        // maxBytes는 kMaxSoundBytes 이하
        // 실패(알 수 없는 형식, 디코딩 결과가 maxBytes 초과, 3채널 이상)는
        // 이유 문자열
        virtual std::expected<SoundId, std::string> load(
            std::string_view bytes,
            std::size_t maxBytes
        ) = 0;
        virtual std::optional<SoundInfo> soundInfo(SoundId id) const = 0;
        // 그 소리를 쓰는 보이스도 멈춤
        virtual bool unload(SoundId id) = 0;

        virtual std::expected<VoiceId, std::string> play(
            SoundId id,
            const PlayOptions& options
        ) = 0;
        virtual bool stop(VoiceId id) = 0;
        virtual bool pause(VoiceId id) = 0;
        virtual bool resume(VoiceId id) = 0;
        virtual bool isPlaying(VoiceId id) const = 0;
        virtual bool update(VoiceId id, const VoiceUpdate& update) = 0;

        virtual void setMasterVolume(float volume) = 0;
        virtual float masterVolume() const = 0;
        virtual void setListener(const Listener& listener) = 0;

        // 끝나거나 멈춘 보이스를 정리하고 id를 한 번씩만 돌려줌
        virtual std::vector<VoiceId> collectEnded() = 0;
        // 재생 중이고 루프가 아닌 보이스 수
        virtual std::size_t finiteVoices() const = 0;
    };

    class Audio {
       protected:
        AudioBackend& audio;

       public:
        SafeSignal<VoiceId> voiceEnded;

        explicit Audio(AudioBackend& backend)
            : audio(backend) {}

        Audio(const Audio&) = delete;
        Audio& operator=(const Audio&) = delete;

        // 메인 루프가 부름
        void poll() {
            for (VoiceId id : audio.collectEnded())
                voiceEnded.fire(id);
        }

        // 창 없는 앱이 소리가 끝나기 전에 끝나지 않게
        bool busy() const { return audio.finiteVoices() > 0; }
    };
}

float luau::object::checkVolume(double v) {
    float gain = static_cast<float>(v);
    if (!(v >= 0 && std::isfinite(gain)))
        throw std::invalid_argument("Volume must be a finite number, 0 or more");
    return gain;
}

float luau::object::checkSpeed(double v) {
    if (!(v >= kMinSpeed && v <= kMaxSpeed))
        throw std::invalid_argument(
            std::format(
                "Speed must be a number between {} and {}", kMinSpeed, kMaxSpeed
            )
        );
    return static_cast<float>(v);
}

float luau::object::checkGainLimit(double v, std::string_view name) {
    float gain = static_cast<float>(v);
    if (!(v >= 0 && std::isfinite(gain)))
        throw std::invalid_argument(
            std::format("{} must be a finite number, 0 or more", name)
        );
    return gain;
}
