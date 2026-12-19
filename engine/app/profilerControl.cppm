module;
#include <SDL3/SDL.h>

export module profilerControl;
import graphic;
import loopPolicy;
import profiler;
import profilerPause;
import profilerWindow;

import logger;

import std;

// 앱 전체 일시정지와 프로파일러 창. 메인 스레드 전용.
// 창의 Controls가 this를 잡아서 옮길 수 없음
export class ProfilerControl {
   public:
    using Duration = std::chrono::steady_clock::duration;

   private:
    const bool allowed;
    graphic::app& renderer;
    // 프레임 간격과 예약 작업에서 정지한 시간을 뺌
    std::function<void(Duration)> shiftAppClocks;

    std::unique_ptr<ProfilerWindow> window;
    void open();
    // 앱이 정지해 있으면 재개: 정지를 풀 창이 없어짐
    void close();

    profiler::Pause pauseState;
    // 중단점을 부른 프레임. 기록 중이 아니었으면 비어 있음
    std::optional<std::uint64_t> breakFrame;
    void shiftClocks(Duration by);
    void finishTick();

   public:
    // allowed가 false면 F3, 창, 중단점을 모두 막음
    ProfilerControl(
        bool allowed,
        graphic::app& renderer,
        std::function<void(Duration)> shiftAppClocks
    )
        : allowed(allowed),
          renderer(renderer),
          shiftAppClocks(std::move(shiftAppClocks)) {}

    ProfilerControl(const ProfilerControl&) = delete;
    ProfilerControl& operator=(const ProfilerControl&) = delete;

    bool isAllowed() const { return allowed; }
    profiler::Pause& pause() { return pauseState; }

    void toggle();
    void draw();
    // 프로파일러 보기 고정과 함께 바꿈
    void setPaused(bool paused);
    void requestBreakpoint();
    // F3이나 프로파일러 창의 이벤트면 처리하고 true
    bool handleEvent(const SDL_Event& e);
    std::chrono::nanoseconds untilNextDraw() const;

    // 스텝 시작이면 워커 한 바퀴를 기다림
    void beginTick();
    // 루프 바퀴나 pump의 프레임 경계
    void endTick(bool drew);
};

void ProfilerControl::toggle() {
    if (window)
        close();
    else
        open();
}

void ProfilerControl::open() {
    if (window || !allowed)
        return;
    try {
        window = std::make_unique<ProfilerWindow>(
            renderer,
            ProfilerWindow::Controls{
                .reason = [this] { return pauseState.reason(); },
                .setPaused = [this](bool paused) { setPaused(paused); },
                .step = [this] { pauseState.requestStep(); },
            }
        );
    } catch (const std::exception& e) {
        Logger::Log(std::format("cannot open profiler: {}", e.what()), "Error");
    }
}

void ProfilerControl::close() {
    setPaused(false);
    window.reset();
}

// 프로파일러 실패로 앱을 끝내지 않음
void ProfilerControl::draw() {
    if (!window)
        return;
    try {
        window->drawIfDue();
    } catch (const std::exception& e) {
        Logger::Log(std::format("profiler closed: {}", e.what()), "Error");
        close();
    }
}

bool ProfilerControl::handleEvent(const SDL_Event& e) {
    if (allowed &&
        (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) &&
        e.key.key == SDLK_F3) {
        if (e.key.down && !e.key.repeat)
            toggle();
        return true;
    }
    if (window && window->handleEvent(e)) {
        if (window->wantsClose())
            close();
        return true;
    }
    return false;
}

std::chrono::nanoseconds ProfilerControl::untilNextDraw() const {
    std::chrono::nanoseconds wait =
        pauseState.paused() ? app::kPausedMaxIdle : app::kMaxIdle;
    if (window)
        wait = std::min(wait, window->untilNextDraw());
    return wait;
}

void ProfilerControl::setPaused(bool paused) {
    auto now = std::chrono::steady_clock::now();
    profiler::Recorder& rec = profiler::recorder();
    if (paused) {
        pauseState.pause(profiler::PauseReason::User, now);
        profiler::pauseGate().setPaused(true);
        rec.setPaused(true);
    } else if (pauseState.paused()) {
        shiftClocks(pauseState.resume(now));
        profiler::pauseGate().setPaused(false);
        breakFrame.reset();
        rec.setPaused(false);
        rec.restartFrame();
    }
    if (window)
        window->redrawSoon();
}

void ProfilerControl::requestBreakpoint() {
    if (!pauseState.running())
        return;
    pauseState.requestBreak();
    profiler::Recorder& rec = profiler::recorder();
    if (rec.enabled() && !breakFrame)
        breakFrame = rec.currentFrame();
}

void ProfilerControl::shiftClocks(Duration by) {
    shiftAppClocks(by);
    profiler::pauseGate().addShift(by);
}

void ProfilerControl::beginTick() {
    auto paused = pauseState.beginTick(std::chrono::steady_clock::now());
    if (!paused)
        return;
    shiftClocks(*paused);
    profiler::recorder().restartFrame();
    // 워커가 한 바퀴 돌고 메인 drain이 그 메시지를 받음
    profiler::pauseGate().beginStep();
    profiler::pauseGate().awaitStep(profiler::PauseGate::kStepWait);
}

void ProfilerControl::endTick(bool drew) {
    // 그리지 않는 동안에도 한 프레임이 끝없이 커지지 않게
    constexpr std::int64_t kMaxFrameNs = 250'000'000;
    profiler::Recorder& rec = profiler::recorder();
    if (pauseState.running() && rec.enabled() &&
        (drew || pauseState.stepping() ||
         profiler::nowNs() - rec.currentStartNs() > kMaxFrameNs))
        rec.endFrame();
    finishTick();
    draw();
}

void ProfilerControl::finishTick() {
    bool stepped = pauseState.stepping();
    if (stepped)
        profiler::pauseGate().endStep();
    if (!pauseState.endTick(std::chrono::steady_clock::now())) {
        if (stepped)
            profiler::recorder().refreeze();
        return;
    }

    profiler::Recorder& rec = profiler::recorder();
    if (breakFrame && rec.currentFrame() == *breakFrame)
        rec.endFrame();
    open();
    if (!window) {
        Logger::Log("debug.breakpoint: no profiler window, resuming", "Warn");
        setPaused(false);
        return;
    }
    Logger::Log("debug.breakpoint: paused. Space resumes, N steps", "Info");
    profiler::pauseGate().setPaused(true);
    rec.setPaused(true);
    rec.refreeze();
    if (breakFrame)
        rec.select(*breakFrame);
    breakFrame.reset();
    window->redrawSoon();
}
