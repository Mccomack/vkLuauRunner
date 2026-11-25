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

    std::function<void()> drawFn;

    std::atomic<int64_t> frameIntervalNs{0};
    std::atomic<int64_t> lastFrameNs{0};
    std::atomic<int64_t> lastLoopTickNs{0};

    SDL_TimerID timer = 0;
    std::atomic<bool> timerStopping{false};
    std::atomic<bool> timerBusy{false};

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
    explicit FrameDriver(std::function<void()> draw)
        : drawFn(std::move(draw)) {}

    ~FrameDriver() { stop(); }

    FrameDriver(const FrameDriver&) = delete;
    FrameDriver& operator=(const FrameDriver&) = delete;

    void setFpsLimit(int fps) {
        frameIntervalNs = fps > 0 ? 1'000'000'000LL / fps : 0;
    }

    void start();
    void stop();

    void waitForNextFrame();

    bool isFrameDue();

    void draw();

    void markLoopTick();
};

void FrameDriver::start() {
    if (timer != 0)
        return;

    lastLoopTickNs = nowNs();
    timer = SDL_AddTimerNS(kTimerTickNs, timerCallback, this);
    if (timer == 0)
        Logger::Log(SDL_GetError(), "Error");
}

void FrameDriver::stop() {
    timerStopping = true;

    if (timer != 0) {
        SDL_RemoveTimer(timer);
        timer = 0;
    }

    while (timerBusy)
        std::this_thread::yield();
}

void FrameDriver::waitForNextFrame() {
    int64_t interval = frameIntervalNs;
    if (interval > 0)
        std::this_thread::sleep_until(
            std::chrono::steady_clock::time_point(
                std::chrono::nanoseconds(lastFrameNs + interval)
            )
        );

    lastFrameNs = nowNs();
}

bool FrameDriver::isFrameDue() {
    int64_t now = nowNs();
    if (now - lastFrameNs < frameIntervalNs)
        return false;

    lastFrameNs = now;
    return true;
}

void FrameDriver::draw() {
    std::scoped_lock lock(drawMutex);

    drawFn();
}

void FrameDriver::markLoopTick() {
    int64_t now = nowNs();
    if (now - lastLoopTickNs > kLoopGapTraceNs)
        Logger::Logf(
            Logger::Level::Trace,
            "LOOPGAP us={}",
            (now - lastLoopTickNs) / 1000
        );

    lastLoopTickNs = now;
}

uint64_t SDLCALL
FrameDriver::timerCallback(void* userdata, SDL_TimerID id, uint64_t interval) {
    auto* self = static_cast<FrameDriver*>(userdata);

    self->timerBusy = true;

    if (not self->timerStopping) {
        int64_t now = nowNs();

        if (now - self->lastLoopTickNs >= kLoopStallNs &&
            now - self->lastFrameNs >= self->frameIntervalNs - kTickSlackNs) {
            self->lastFrameNs = now;
            Logger::Logf(
                Logger::Level::Trace,
                "TICK stalled draw since_loop_us={}",
                (now - self->lastLoopTickNs) / 1000
            );

            try {
                self->draw();
            } catch (const std::exception& e) {
                Logger::Log(e.what(), "Error");
            }
        }
    }

    self->timerBusy = false;

    return interval;
}
