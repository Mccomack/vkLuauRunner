module;
#include <SDL3/SDL.h>

export module frameDriver;
import logger;

import std;

export class FrameDriver {
    static constexpr int64_t kLoopStallNs = 33'000'000;
    static constexpr int64_t kLoopGapTraceNs = 25'000'000;
    static constexpr int64_t kTimerTickNs = 2'000'000;
    static constexpr int64_t kTickSlackNs = 1'250'000;
    static constexpr auto kPausedSleep = std::chrono::milliseconds(10);

    std::function<bool()> drawFn;

    std::atomic<int> fpsLimit{-1};
    std::atomic<bool> vsync{true};
    std::atomic<bool> vsyncSuspended{false};
    std::atomic<int64_t> frameIntervalNs{0};
    std::atomic<int64_t> lastFrameNs{0};
    std::atomic<int64_t> lastLoopTickNs{0};
    std::atomic<int> measuredFps{0};

    static constexpr auto kStopReleaseWait = std::chrono::milliseconds(100);

    struct TimerState {
        std::mutex mutex;
        std::condition_variable releasedCv;
        bool released = false;
        std::atomic<FrameDriver*> driver = nullptr;
        std::atomic<std::thread::id> callbackThread;
    };
    static inline std::atomic<int> liveHolders{0};
    // 타이머 userdata는 힙의 shared_ptr 복사본, 콜백이 해제
    std::shared_ptr<TimerState> timerState;

    std::mutex drawMutex;

    static int64_t nowNs() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch()
        )
            .count();
    }

    static uint64_t SDLCALL
    timerCallback(void* userdata, SDL_TimerID id, uint64_t interval);

   public:
    explicit FrameDriver(std::function<bool()> draw)
        : drawFn(std::move(draw)) {}

    ~FrameDriver() { stop(); }

    FrameDriver(const FrameDriver&) = delete;
    FrameDriver& operator=(const FrameDriver&) = delete;

    // 음수는 -1(제한 없음), 0은 그리지 않음
    void setFpsLimit(int fps) {
        fpsLimit = fps < 0 ? -1 : fps;
        frameIntervalNs = fps > 0 ? 1'000'000'000LL / fps : 0;
    }

    int getFpsLimit() const { return fpsLimit; }

    void setVSync(bool enabled) { vsync = enabled; }
    bool getVSync() const { return vsync; }

    // 켜진 동안 VSync 설정을 무시하고 같은 크기도 다시 그림
    void setVSyncSuspended(bool suspended) { vsyncSuspended = suspended; }
    bool isVSyncSuspended() const { return vsyncSuspended; }
    bool presentsWithVSync() const { return vsync && !vsyncSuspended; }

    // 마지막 1초간 그린 프레임 수
    void setFps(int fps) { measuredFps = fps; }
    int getFps() const { return measuredFps; }

    void start();
    void stop();

    // 제한 없음은 0, 정지(0fps)는 kPausedSleep
    std::chrono::nanoseconds untilNextFrame() const;

    bool isFrameDue();

    // 루프 밖(OS 리사이즈 루프의 이벤트)에서 그림. 간격 전이면 건너뜀: 프레임이
    // 예정으로 남아 다음 루프나 타이머 틱이 최신 상태로 그림. 그렸으면 true
    bool drawNow();

    // 실제로 그렸으면 true
    bool draw();

    void markLoopTick();

    static int liveTimerStatesForTest() { return liveHolders; }
};

void FrameDriver::start() {
    if (timerState)
        return;

    lastLoopTickNs = nowNs();
    auto state = std::make_shared<TimerState>();
    state->driver = this;
    auto* holder = new std::shared_ptr<TimerState>(state);
    liveHolders++;
    if (SDL_AddTimerNS(kTimerTickNs, timerCallback, holder) == 0) {
        Logger::Log(SDL_GetError(), "Error");
        delete holder;
        liveHolders--;
        return;
    }
    timerState = std::move(state);
}

// SDL_RemoveTimer 미사용: 실행 중인 콜백을 기다리지 않음
// 콜백 스레드에서는 표시만: 콜백이 drawFn 뒤 해제
// 타이머 스레드가 이미 없으면 상한 뒤 반환(상태 하나 누수)
void FrameDriver::stop() {
    if (!timerState)
        return;

    auto state = std::move(timerState);
    state->driver = nullptr;
    if (state->callbackThread == std::this_thread::get_id())
        return;

    std::unique_lock lock(state->mutex);
    state->releasedCv.wait_for(lock, kStopReleaseWait, [&] {
        return state->released;
    });
}

std::chrono::nanoseconds FrameDriver::untilNextFrame() const {
    if (fpsLimit == 0)
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            kPausedSleep
        );

    int64_t left = lastFrameNs + frameIntervalNs - nowNs();
    return std::chrono::nanoseconds(left > 0 ? left : 0);
}

bool FrameDriver::isFrameDue() {
    if (fpsLimit == 0)
        return false;

    int64_t now = nowNs();
    int64_t interval = frameIntervalNs;
    int64_t due = lastFrameNs + interval;
    if (now < due)
        return false;

    // 예정 시각 기준: 깨어남 지연 누적 방지. 한 간격 넘게 밀리면 now
    lastFrameNs = now - due < interval ? due : now;
    return true;
}

// 그렸을 때만 루프 틱 갱신: 타이머 스레드가 중복해서 그리지 않게
bool FrameDriver::drawNow() {
    if (!isFrameDue())
        return false;

    lastLoopTickNs = nowNs();
    return draw();
}

bool FrameDriver::draw() {
    if (fpsLimit == 0)
        return false;

    std::scoped_lock lock(drawMutex);

    return drawFn();
}

void FrameDriver::markLoopTick() {
    int64_t now = nowNs();
    if (now - lastLoopTickNs > kLoopGapTraceNs)
        Logger::Logf(
            Logger::Level::Trace, "LOOPGAP us={}", (now - lastLoopTickNs) / 1000
        );

    lastLoopTickNs = now;
}

// drawMutex는 try_lock: draw() 안의 stop()과 락 순서 역전 방지
uint64_t SDLCALL
FrameDriver::timerCallback(void* userdata, SDL_TimerID id, uint64_t interval) {
    auto* holder = static_cast<std::shared_ptr<TimerState>*>(userdata);
    std::shared_ptr<TimerState> state = *holder;

    std::unique_lock lock(state->mutex);
    state->callbackThread = std::this_thread::get_id();

    auto release = [&]() -> uint64_t {
        delete holder;
        liveHolders--;
        state->released = true;
        lock.unlock();
        state->releasedCv.notify_all();
        return 0;
    };

    FrameDriver* self = state->driver;
    if (self == nullptr)
        return release();

    int64_t now = nowNs();

    if (self->fpsLimit != 0 && now - self->lastLoopTickNs >= kLoopStallNs &&
        now - self->lastFrameNs >= self->frameIntervalNs - kTickSlackNs) {
        std::unique_lock drawLock(self->drawMutex, std::try_to_lock);
        if (drawLock.owns_lock()) {
            self->lastFrameNs = now;
            Logger::Logf(
                Logger::Level::Trace,
                "TICK stalled draw since_loop_us={}",
                (now - self->lastLoopTickNs) / 1000
            );

            try {
                self->drawFn();
            } catch (const std::exception& e) {
                Logger::Log(e.what(), "Error");
            }
        }
    }

    if (state->driver == nullptr)
        return release();

    return interval;
}
