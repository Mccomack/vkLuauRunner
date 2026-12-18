export module profiler;

import std;

export namespace profiler {
    enum class Track : std::uint8_t { Cpu, Gpu };

    struct Span {
        // 정적 수명 문자열만: 복사가 잦음
        std::string_view name;
        std::int64_t startNs = 0;
        std::int64_t endNs = 0;
        std::uint16_t depth = 0;
        Track track = Track::Cpu;
        // 0은 메인 스레드. CPU 구간만
        std::uint8_t thread = 0;
        // Luau 스레드 재개 구간. 이름은 "청크:줄 함수"
        bool script = false;

        double ms() const { return (endNs - startNs) / 1e6; }
    };

    struct Frame {
        std::uint64_t number = 0;
        std::int64_t startNs = 0;
        std::int64_t endNs = 0;
        std::vector<Span> spans;

        double wallMs() const { return (endNs - startNs) / 1e6; }
        // 깊이 0 구간의 합. CPU는 메인 스레드만. 그 트랙 구간이 없으면 nullopt
        std::optional<double> trackMs(Track track) const;
    };

    struct LaneDepth {
        std::uint8_t thread = 0;
        std::uint16_t depth = 0;
    };

    struct Summary {
        std::uint64_t number = 0;
        double wallMs = 0;
        double cpuMs = 0;
        std::optional<double> gpuMs;
        std::int64_t startNs = 0;
        std::int64_t endNs = 0;
        // 구간이 있는 CPU 줄별 가장 깊은 깊이. 줄 순서 없음
        std::vector<LaneDepth> cpuLanes;
        // GPU 구간이 없으면 nullopt
        std::optional<std::uint16_t> gpuDepth;
    };

    std::int64_t nowNs();

    // 디버그 빌드는 기본 허용. 아니면 env가 1 이상이거나 설정이 켬
    bool allowed(bool debugBuild, const char* env, bool configured);

    constexpr std::size_t kDefaultCapacity = 600;
    // GPU 결과는 프레임 슬롯이 돌아와야 읽힘
    constexpr std::size_t kGpuLagFrames = 3;

    // 모든 멤버 함수가 스레드 안전. 일시정지는 보기만 고정하고 기록은 계속
    class Recorder {
        mutable std::mutex mutex;
        std::atomic<bool> on{false};
        std::size_t capacity;

        std::deque<Frame> live;
        void closeGapBefore(std::int64_t now);
        Frame current;
        // 일시정지 시점의 live 사본. 번호가 연속
        std::deque<Frame> frozen;
        bool isPaused = false;
        std::optional<std::uint64_t> selected;

        template <typename Frames>
        static auto findIn(Frames& frames, std::uint64_t number)
            -> decltype(&frames.front()) {
            if (frames.empty() || number < frames.front().number ||
                number > frames.back().number)
                return nullptr;
            return &frames[number - frames.front().number];
        }
        const std::deque<Frame>& viewLocked() const;

       public:
        explicit Recorder(std::size_t capacity = kDefaultCapacity);

        // 켤 때 이전 기록을 비우고 now부터 새 프레임. 켜는 스레드가 메인 스레드
        void setEnabled(bool enabled, std::int64_t now = nowNs());
        bool enabled() const { return on.load(std::memory_order_relaxed); }

        std::uint64_t currentFrame() const;
        std::int64_t currentStartNs() const;

        // 꺼져 있으면 무시
        void record(const Span& span);
        void endFrame(std::int64_t now = nowNs());
        // 진행 중인 프레임의 구간을 버리고 now부터 다시 시작
        void restartFrame(std::int64_t now = nowNs());
        // 늦게 도착한 GPU 구간. 링에서 이미 밀려난 프레임이면 버림
        void addGpu(std::uint64_t frame, std::span<const Span> spans);

        bool paused() const;
        void setPaused(bool paused);
        void togglePaused() { setPaused(!paused()); }
        // 일시정지 중에만. 고정한 보기를 지금 기록으로 바꾸고
        // 가장 최근 프레임 선택
        void refreeze();

        // 오래된 것부터
        std::vector<Summary> summaries() const;
        // 일시정지가 아니면 GPU 구간이 도착한 가장 최근 프레임. 최근
        // kGpuLagFrames 안에 없으면 가장 최근 프레임
        std::optional<Frame> selectedFrame() const;
        // 번호가 first 이상 last 이하인 보기 속 프레임 사본. 오래된 것부터
        std::vector<Frame> frames(std::uint64_t first, std::uint64_t last) const;

        // 일시정지하고 고름. 보기에 없는 번호면 선택은 그대로
        void select(std::uint64_t frame);
        // 일시정지 중에만. 보기 범위로 자름
        void step(int delta);
        void selectLatest();
    };

    Recorder& recorder();

    // 켜져 있고 이 스레드가 Ignore 안이 아님
    bool recording();

    // 이름 붙은 CPU 줄 번호. 같은 이름은 같은 번호, 번호가 모자라면 255 공유
    std::uint8_t registerTrack(std::string_view name);
    // 없는 번호면 빈 문자열
    std::string trackName(std::uint8_t thread);
    // 이 스레드의 이후 구간을 그 줄에 기록
    void bindThreadTrack(std::uint8_t thread);
    // 이 스레드가 정지 대기를 했음. 대기를 건너 열려 있던 Scope는 기록 안 함
    void noteIdle();

    // 생성 시 recording()이면 소멸 시 CPU 구간 기록. 깊이는 스레드별
    class Scope {
        std::string_view name;
        std::int64_t startNs = 0;
        std::uint16_t depth = 0;
        std::uint32_t idleAtStart = 0;
        bool active = false;
        bool script = false;

       public:
        explicit Scope(std::string_view name, bool script = false);
        ~Scope();

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    };

    // 이 스레드의 구간 기록 중단: 프로파일러 창 자신의 그리기용
    class Ignore {
       public:
        Ignore();
        ~Ignore();

        Ignore(const Ignore&) = delete;
        Ignore& operator=(const Ignore&) = delete;
    };
}

namespace {
    thread_local int ignoreDepth = 0;
    thread_local std::uint16_t scopeDepth = 0;
    thread_local std::uint32_t idleCount = 0;

    std::atomic<std::thread::id> mainThread;
    std::atomic<std::uint32_t> nextThreadLane{1};
    thread_local std::optional<std::uint8_t> boundLane;

    std::uint8_t allocateLane() {
        return static_cast<std::uint8_t>(
            std::min<std::uint32_t>(nextThreadLane++, 255)
        );
    }

    std::uint8_t threadLane() {
        if (boundLane)
            return *boundLane;
        if (std::this_thread::get_id() == mainThread.load())
            return 0;
        thread_local std::uint8_t lane = allocateLane();
        return lane;
    }

    struct TrackNames {
        std::mutex mutex;
        std::map<std::string, std::uint8_t, std::less<>> byName;
        std::map<std::uint8_t, std::string> byLane;
    };

    void noteCpuDepth(
        std::vector<profiler::LaneDepth>& lanes,
        const profiler::Span& s
    ) {
        auto it = std::ranges::find(lanes, s.thread, &profiler::LaneDepth::thread);
        if (it == lanes.end())
            lanes.push_back({s.thread, s.depth});
        else
            it->depth = std::max(it->depth, s.depth);
    }

    TrackNames& trackNames() {
        static TrackNames t;
        return t;
    }
}

std::int64_t profiler::nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch()
    )
        .count();
}

bool profiler::allowed(bool debugBuild, const char* env, bool configured) {
    return debugBuild || configured || (env && std::atoi(env) >= 1);
}

std::optional<double> profiler::Frame::trackMs(Track track) const {
    std::optional<double> total;
    for (const Span& s : spans)
        if (s.track == track && s.depth == 0 &&
            (track != Track::Cpu || s.thread == 0))
            total = total.value_or(0) + s.ms();
    return total;
}

profiler::Recorder::Recorder(std::size_t capacity)
    : capacity(std::max<std::size_t>(capacity, 1)) {}

const std::deque<profiler::Frame>& profiler::Recorder::viewLocked() const {
    return isPaused ? frozen : live;
}

void profiler::Recorder::setEnabled(bool enabled, std::int64_t now) {
    std::scoped_lock lock(mutex);
    if (enabled && !on) {
        mainThread = std::this_thread::get_id();
        live.clear();
        frozen.clear();
        isPaused = false;
        selected.reset();
        current = Frame{.number = current.number + 1, .startNs = now};
    }
    on = enabled;
}

std::uint64_t profiler::Recorder::currentFrame() const {
    std::scoped_lock lock(mutex);
    return current.number;
}

std::int64_t profiler::Recorder::currentStartNs() const {
    std::scoped_lock lock(mutex);
    return current.startNs;
}

void profiler::Recorder::record(const Span& span) {
    if (!enabled())
        return;
    std::scoped_lock lock(mutex);
    current.spans.push_back(span);
}

void profiler::Recorder::endFrame(std::int64_t now) {
    if (!enabled())
        return;
    std::scoped_lock lock(mutex);
    current.endNs = now;
    std::uint64_t next = current.number + 1;
    live.push_back(std::move(current));
    while (live.size() > capacity)
        live.pop_front();
    current = Frame{.number = next, .startNs = now};
}

void profiler::Recorder::restartFrame(std::int64_t now) {
    if (!enabled())
        return;
    std::scoped_lock lock(mutex);
    current.spans.clear();
    current.startNs = now;
    closeGapBefore(now);
}

// 정지로 생긴 빈 시간: 기존 프레임을 뒤로 밀어 새 프레임에 맞붙임.
// 아직 안 온 GPU 구간은 밀리지 않음
void profiler::Recorder::closeGapBefore(std::int64_t now) {
    if (live.empty() || live.back().endNs >= now)
        return;
    std::int64_t gap = now - live.back().endNs;
    for (Frame& f : live) {
        f.startNs += gap;
        f.endNs += gap;
        for (Span& span : f.spans) {
            span.startNs += gap;
            span.endNs += gap;
        }
    }
}

void profiler::Recorder::addGpu(
    std::uint64_t frame,
    std::span<const Span> spans
) {
    if (!enabled())
        return;
    std::scoped_lock lock(mutex);

    auto append = [&](Frame* target) {
        if (target)
            target->spans.insert(target->spans.end(), spans.begin(), spans.end());
    };
    if (frame == current.number) {
        append(&current);
        return;
    }
    append(findIn(live, frame));
    append(findIn(frozen, frame));
}

bool profiler::Recorder::paused() const {
    std::scoped_lock lock(mutex);
    return isPaused;
}

void profiler::Recorder::setPaused(bool paused) {
    std::scoped_lock lock(mutex);
    if (paused == isPaused)
        return;
    isPaused = paused;
    if (paused) {
        frozen = live;
        if (!frozen.empty())
            selected = frozen.back().number;
    } else {
        frozen.clear();
        selected.reset();
    }
}

void profiler::Recorder::refreeze() {
    std::scoped_lock lock(mutex);
    if (!isPaused)
        return;
    frozen = live;
    selected = frozen.empty() ? std::nullopt
                              : std::optional(frozen.back().number);
}

std::vector<profiler::Summary> profiler::Recorder::summaries() const {
    std::scoped_lock lock(mutex);
    std::vector<Summary> out;
    const std::deque<Frame>& view = viewLocked();
    out.reserve(view.size());
    for (const Frame& f : view) {
        Summary s{
            .number = f.number,
            .wallMs = f.wallMs(),
            .cpuMs = f.trackMs(Track::Cpu).value_or(0),
            .gpuMs = f.trackMs(Track::Gpu),
            .startNs = f.startNs,
            .endNs = f.endNs,
        };
        for (const Span& span : f.spans) {
            if (span.track == Track::Cpu)
                noteCpuDepth(s.cpuLanes, span);
            else
                s.gpuDepth = std::max(s.gpuDepth.value_or(0), span.depth);
        }
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<profiler::Frame> profiler::Recorder::selectedFrame() const {
    std::scoped_lock lock(mutex);
    if (!isPaused) {
        if (live.empty())
            return std::nullopt;
        auto recent = std::views::reverse(live) |
                      std::views::take(kGpuLagFrames + 1);
        auto withGpu = std::ranges::find_if(recent, [](const Frame& f) {
            return f.trackMs(Track::Gpu).has_value();
        });
        return withGpu != recent.end() ? *withGpu : live.back();
    }
    if (!selected)
        return std::nullopt;
    const Frame* f = findIn(frozen, *selected);
    return f ? std::optional(*f) : std::nullopt;
}

std::vector<profiler::Frame> profiler::Recorder::frames(
    std::uint64_t first,
    std::uint64_t last
) const {
    std::scoped_lock lock(mutex);
    const std::deque<Frame>& view = viewLocked();
    std::vector<Frame> out;
    if (view.empty() || first > last)
        return out;
    first = std::max(first, view.front().number);
    last = std::min(last, view.back().number);
    for (std::uint64_t n = first; n <= last; n++)
        out.push_back(view[n - view.front().number]);
    return out;
}

void profiler::Recorder::select(std::uint64_t frame) {
    setPaused(true);
    std::scoped_lock lock(mutex);
    if (findIn(frozen, frame))
        selected = frame;
}

void profiler::Recorder::step(int delta) {
    std::scoped_lock lock(mutex);
    if (!isPaused || frozen.empty() || !selected)
        return;
    auto first = static_cast<std::int64_t>(frozen.front().number);
    auto last = static_cast<std::int64_t>(frozen.back().number);
    selected = static_cast<std::uint64_t>(std::clamp(
        static_cast<std::int64_t>(*selected) + delta, first, last
    ));
}

void profiler::Recorder::selectLatest() {
    std::scoped_lock lock(mutex);
    if (isPaused && !frozen.empty())
        selected = frozen.back().number;
}

profiler::Recorder& profiler::recorder() {
    static Recorder instance;
    return instance;
}

bool profiler::recording() {
    return ignoreDepth == 0 && recorder().enabled();
}

profiler::Scope::Scope(std::string_view name, bool script)
    : name(name), script(script) {
    if (!recording())
        return;
    active = true;
    depth = scopeDepth++;
    idleAtStart = idleCount;
    startNs = nowNs();
}

profiler::Scope::~Scope() {
    if (!active)
        return;
    scopeDepth--;
    if (idleCount != idleAtStart)
        return;
    recorder().record({
        .name = name,
        .startNs = startNs,
        .endNs = nowNs(),
        .depth = depth,
        .track = Track::Cpu,
        .thread = threadLane(),
        .script = script,
    });
}

profiler::Ignore::Ignore() {
    ignoreDepth++;
}

profiler::Ignore::~Ignore() {
    ignoreDepth--;
}

std::uint8_t profiler::registerTrack(std::string_view name) {
    TrackNames& t = trackNames();
    std::scoped_lock lock(t.mutex);
    if (auto it = t.byName.find(name); it != t.byName.end())
        return it->second;
    std::uint8_t lane = allocateLane();
    t.byName.emplace(std::string(name), lane);
    t.byLane.try_emplace(lane, name);
    return lane;
}

std::string profiler::trackName(std::uint8_t thread) {
    TrackNames& t = trackNames();
    std::scoped_lock lock(t.mutex);
    auto it = t.byLane.find(thread);
    return it != t.byLane.end() ? it->second : std::string();
}

void profiler::bindThreadTrack(std::uint8_t thread) {
    boundLane = thread;
}

void profiler::noteIdle() {
    idleCount++;
}
