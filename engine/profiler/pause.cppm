export module profilerPause;

import std;

export namespace profiler {
    enum class PauseReason : std::uint8_t { None, User, Breakpoint };

    // 창 한 바퀴에서 할 일. Lua는 OnPreRender, OnRender, dt 갱신
    enum class WindowFrame : std::uint8_t { Skip, Draw, DrawWithLua };

    // Lua 실행만의 일시정지와 한 프레임 전진. 창 그리기는 계속
    // 메인 스레드 전용
    class Pause {
       public:
        using Clock = std::chrono::steady_clock;
        // 정지 중 Lua로 보낼 연속 입력(이동, 휠)의 상한. 넘으면 버림
        static constexpr std::size_t kContinuousInputLimit = 1024;

       private:
        PauseReason why = PauseReason::None;
        bool stepQueued = false;
        bool inStep = false;
        bool breakQueued = false;
        Clock::time_point since{};
        std::size_t continuousInputs = 0;

       public:
        bool paused() const { return why != PauseReason::None; }
        PauseReason reason() const { return why; }
        bool stepping() const { return inStep; }
        bool stepPending() const { return stepQueued; }
        // Lua 실행(drain, Frame, 렌더 이벤트)을 돌릴 차례인지
        bool running() const { return !paused() || inStep; }
        // 스텝은 FPS 제한과 무관하게 창마다 한 번
        WindowFrame windowFrame(bool frameDue) const;

        // 이미 정지 중이면 무시
        void pause(PauseReason reason, Clock::time_point now);
        // 정지해 있던 시간. 정지가 아니면 0
        Clock::duration resume(Clock::time_point now);

        // 정지 중에만
        void requestStep();
        // 루프 바퀴 시작. 스텝을 시작하면 시계를 미룰 정지 시간
        std::optional<Clock::duration> beginTick(Clock::time_point now);

        // 정지 중 스텝 밖에서는 무시
        void requestBreak();
        // 프레임 경계: 스텝을 끝내고 중단점 요청을 적용. 중단점에서 멈추면 true
        bool endTick(Clock::time_point now);

        // 정지 중에는 상한까지만 true
        bool admitContinuousInput();
    };
}

export namespace profiler {
    // 앱 정지를 워커 스레드에 전달하는 전역 관문. 모든 멤버 스레드 안전
    // 내부 락은 잎: 잠근 채로 다른 락을 잡지 않음. 정지가 아니면 acquire 읽기만
    class PauseGate {
       public:
        // 워커 스레드마다 하나. 그 스레드만 씀
        struct Seat {
            std::uint64_t seenStep = 0;
            std::int64_t appliedShiftNs = 0;
        };
        // 정지 대기에서 깨어날 이유(종료 요청)
        using Stop = std::function<bool()>;
        struct Turn {
            std::chrono::nanoseconds shift{};
            bool waited = false;
            // 이 스텝의 한 바퀴를 허가받아 깨어남
            bool stepped = false;
        };
        // 스텝 한 바퀴의 drain 횟수: Event 발사가 핸들러를 다음 drain으로 미룸
        static constexpr int kStepDrains = 2;
        // 앱이 스텝을 기다리는 시간 상한. 안 끝나는 워커는 넘김
        static constexpr std::chrono::milliseconds kStepWait{100};

       private:
        std::atomic<bool> isPaused{false};
        std::atomic<std::int64_t> shiftNs{0};
        std::mutex mutex;
        std::condition_variable workers;
        std::condition_variable stepDone;
        bool stepActive = false;
        std::uint64_t stepGen = 0;
        // 정지 대기 중인 좌석
        std::set<const Seat*> blocked;
        // 현재 스텝에서 한 바퀴를 마쳐야 할 좌석
        std::set<const Seat*> owed;

        std::chrono::nanoseconds takeShift(Seat& seat);
        bool takesStep(const Seat& seat, const Stop& stop) const;

       public:
        bool paused() const {
            // 재개 전 addShift한 shiftNs를 함께 보려면 acquire
            return isPaused.load(std::memory_order_acquire);
        }

        // 메인 스레드. 재개 전에 addShift로 정지한 시간을 먼저 알릴 것
        void setPaused(bool paused);
        // 워커 타이머를 미룰 시간 누적. 워커는 다음 관문에서 반영
        void addShift(std::chrono::nanoseconds by);

        // 정지 중 스텝: 대기 중인 워커를 한 바퀴씩 풀고 끝나길 기다림
        // 한 바퀴는 준비된 작업과 스텝 시점에 쌓인 메시지를 한 번 drain
        void beginStep();
        // 시간 안에 모두 끝났으면 true
        bool awaitStep(std::chrono::milliseconds timeout);
        void endStep();

        // 종료 요청 직후. 대기 중인 워커를 깨워 stop을 다시 보게 함
        void wake();

        // 한 바퀴 끝. 잠들기 전에 알려야 스텝이 끝나길 기다리는 쪽이 풀림
        void passDone(Seat& seat);

        void join(Seat& seat);
        void leave(Seat& seat);

        // 워커 루프 맨 위. 정지면 스텝 허가나 재개까지 대기
        Turn atLoop(Seat& seat, const Stop& stop);
        // 인터럽트 안. 스텝 중이 아니면 정지 동안 대기. 기다렸으면 true
        bool atSafepoint(Seat& seat, const Stop& stop);
    };

    PauseGate& pauseGate();
}

using profiler::Pause;

void Pause::pause(PauseReason reason, Clock::time_point now) {
    if (paused() || reason == PauseReason::None)
        return;
    why = reason;
    since = now;
    stepQueued = false;
    continuousInputs = 0;
}

Pause::Clock::duration Pause::resume(Clock::time_point now) {
    if (!paused())
        return {};
    why = PauseReason::None;
    stepQueued = false;
    inStep = false;
    breakQueued = false;
    continuousInputs = 0;
    return now - since;
}

void Pause::requestStep() {
    if (paused())
        stepQueued = true;
}

std::optional<Pause::Clock::duration> Pause::beginTick(Clock::time_point now) {
    if (!stepQueued || !paused())
        return std::nullopt;
    stepQueued = false;
    inStep = true;
    continuousInputs = 0;
    return now - since;
}

profiler::WindowFrame Pause::windowFrame(bool frameDue) const {
    if (inStep)
        return WindowFrame::DrawWithLua;
    if (!frameDue)
        return WindowFrame::Skip;
    return paused() ? WindowFrame::Draw : WindowFrame::DrawWithLua;
}

void Pause::requestBreak() {
    if (running())
        breakQueued = true;
}

bool Pause::endTick(Clock::time_point now) {
    if (inStep) {
        inStep = false;
        since = now;
    }
    if (!breakQueued)
        return false;
    breakQueued = false;
    why = PauseReason::Breakpoint;
    since = now;
    stepQueued = false;
    continuousInputs = 0;
    return true;
}

bool Pause::admitContinuousInput() {
    if (running())
        return true;
    if (continuousInputs >= kContinuousInputLimit)
        return false;
    continuousInputs++;
    return true;
}

profiler::PauseGate& profiler::pauseGate() {
    static PauseGate gate;
    return gate;
}

using profiler::PauseGate;

std::chrono::nanoseconds PauseGate::takeShift(Seat& seat) {
    std::int64_t total = shiftNs.load(std::memory_order_relaxed);
    std::int64_t delta = total - seat.appliedShiftNs;
    seat.appliedShiftNs = total;
    return std::chrono::nanoseconds(delta);
}

bool PauseGate::takesStep(const Seat& seat, const Stop& stop) const {
    return isPaused && !stop() && stepActive && seat.seenStep != stepGen;
}

void PauseGate::setPaused(bool paused) {
    {
        std::scoped_lock lock(mutex);
        isPaused.store(paused, std::memory_order_release);
        if (!paused) {
            stepActive = false;
            owed.clear();
        }
    }
    workers.notify_all();
    stepDone.notify_all();
}

void PauseGate::addShift(std::chrono::nanoseconds by) {
    shiftNs.fetch_add(by.count());
}

void PauseGate::beginStep() {
    {
        std::scoped_lock lock(mutex);
        if (!isPaused)
            return;
        stepActive = true;
        stepGen++;
        owed = blocked;
    }
    workers.notify_all();
}

bool PauseGate::awaitStep(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex);
    return stepDone.wait_for(lock, timeout, [&] { return owed.empty(); });
}

void PauseGate::endStep() {
    std::scoped_lock lock(mutex);
    stepActive = false;
    owed.clear();
}

void PauseGate::wake() {
    { std::scoped_lock lock(mutex); }
    workers.notify_all();
}

void PauseGate::join(Seat& seat) {
    std::scoped_lock lock(mutex);
    seat.seenStep = stepGen;
    seat.appliedShiftNs = shiftNs.load();
}

void PauseGate::passDone(Seat& seat) {
    {
        std::scoped_lock lock(mutex);
        owed.erase(&seat);
        if (!owed.empty())
            return;
    }
    stepDone.notify_all();
}

void PauseGate::leave(Seat& seat) {
    {
        std::scoped_lock lock(mutex);
        blocked.erase(&seat);
        owed.erase(&seat);
    }
    stepDone.notify_all();
}

PauseGate::Turn PauseGate::atLoop(Seat& seat, const Stop& stop) {
    if (!paused())
        return {takeShift(seat), false, false};

    std::unique_lock lock(mutex);
    // 이 좌석의 한 바퀴가 끝남
    owed.erase(&seat);
    if (owed.empty())
        stepDone.notify_all();
    blocked.insert(&seat);
    workers.wait(lock, [&] {
        return !isPaused || stop() ||
               (stepActive && seat.seenStep != stepGen);
    });
    blocked.erase(&seat);
    bool stepped = takesStep(seat, stop);
    if (stepped) {
        seat.seenStep = stepGen;
        owed.insert(&seat);
    }
    return {takeShift(seat), true, stepped};
}

bool PauseGate::atSafepoint(Seat& seat, const Stop& stop) {
    std::unique_lock lock(mutex);
    if (!isPaused || stepActive)
        return false;
    blocked.insert(&seat);
    workers.wait(lock, [&] { return !isPaused || stop() || stepActive; });
    blocked.erase(&seat);
    // 진행 중이던 바퀴가 이 스텝의 몫: 루프 맨 위에서 또 허가받지 않음
    if (takesStep(seat, stop)) {
        seat.seenStep = stepGen;
        owed.insert(&seat);
    }
    return true;
}
