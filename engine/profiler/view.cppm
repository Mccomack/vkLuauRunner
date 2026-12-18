export module profilerView;
import profiler;

import std;

// 프로파일러 창의 배치와 적중 판정. 좌표는 swapchain 픽셀
export namespace profiler::view {
    struct Rect {
        float x = 0;
        float y = 0;
        float w = 0;
        float h = 0;

        float right() const { return x + w; }
        float bottom() const { return y + h; }
        bool contains(float px, float py) const {
            return px >= x && px < right() && py >= y && py < bottom();
        }
        bool operator==(const Rect&) const = default;
    };

    constexpr double kBudgetMs = 1000.0 / 60.0;

    struct Metrics {
        float padding;
        float textSize;
        float statusHeight;
        float graphHeight;
        float rowHeight;
        float minBarWidth;
    };
    Metrics metrics(float pixelDensity);

    struct Layout {
        Rect status;
        Rect graph;
        Rect timeline;
    };
    Layout layout(float width, float height, const Metrics& m);

    struct Bar {
        std::uint64_t frame = 0;
        Rect slot;
        Rect cpu;
        std::optional<Rect> gpu;
        bool selected = false;
    };

    struct Graph {
        Rect cpuRow;
        Rect gpuRow;
        double msPerRowHeight = 0;
        float cpuBudgetY = 0;
        float gpuBudgetY = 0;
        std::vector<Bar> bars;
    };
    // 최근 프레임을 오른쪽 끝에 맞춰 들어가는 만큼만
    Graph graph(
        const Rect& area,
        std::span<const Summary> frames,
        std::optional<std::uint64_t> selected,
        float minBarWidth
    );
    std::optional<std::uint64_t> frameAt(const Graph& g, float x, float y);

    // 기록된 전체 시간 범위. 첫 프레임 시작부터 마지막 프레임 끝
    struct Extent {
        double startNs = 0;
        double endNs = 0;

        double length() const { return endNs - startNs; }
    };
    Extent extentOf(std::span<const Summary> frames);

    // 모든 레인이 공유하는 절대 시간축의 보이는 구간
    struct View {
        double startNs = 0;
        double endNs = 0;
        // 기본 구간(fit)을 최신 프레임에 맞춰 따라감. 확대나 이동하면 꺼짐
        bool follow = true;

        double length() const { return endNs - startNs; }
        bool empty() const { return endNs <= startNs; }
    };
    constexpr double kMinVisibleNs = 10'000;
    constexpr std::size_t kFitFrames = 8;
    constexpr double kFitMaxNs = 200e6;
    // 선택 프레임과 그 앞 프레임. 최대 kFitFrames개, 합이 kFitMaxNs 이하
    View fit(std::span<const Summary> frames, std::optional<std::uint64_t> selected);
    // anchor: 보이는 구간 안의 위치(0~1). 그 시각은 고정. factor > 1이면 확대
    View zoomAbout(View v, double anchor, double factor, const Extent& extent);
    // 보이는 구간 너비 대비 비율만큼 이동
    View pan(View v, double viewFractions, const Extent& extent);
    // 휠 한 칸이 보이는 구간의 이만큼 이동
    constexpr double kTickPanFraction = 0.05;
    // ticks > 0이면 시간 증가 방향
    View panTicks(View v, double ticks, const Extent& extent);
    // SDL 휠 x > 0은 오른쪽 스크롤 = 시간 증가. 수직 휠(Shift)은 반대
    double wheelPanTicks(double x, double y, bool shift);
    // 핀치 한 번의 변화량(직전 갱신 대비 비율)을 확대 배율로. 비정상 값은 1
    constexpr double kMinPinchFactor = 0.5;
    constexpr double kMaxPinchFactor = 2.0;
    double pinchZoomFactor(double scale);
    // live && follow면 최신 프레임 기준 fit. 아니면 기록 범위로 자르고,
    // live가 아니고 selectionChanged일 때만 선택 프레임이 구간에서
    // 벗어나면 구간을 옮김: 사용자가 옮긴 구간을 매 그리기마다 되돌리지 않음
    View followFrames(
        View v,
        std::span<const Summary> frames,
        std::optional<std::uint64_t> selected,
        bool live,
        bool selectionChanged = false
    );
    // 보이는 길이와 follow는 그대로, 기록의 끝으로 옮김
    View toEnd(View v, std::span<const Summary> frames);
    double anchorAt(const Rect& area, float x);

    // 시간순 프레임에서 [startNs, endNs)와 겹치는 인덱스 구간 [first, last).
    // margin: 앞쪽에 더 포함할 프레임 수
    std::pair<std::size_t, std::size_t> visibleFrames(
        std::span<const Summary> frames,
        double startNs,
        double endNs,
        std::size_t margin = 0
    );

    struct Block {
        Rect rect;
        // timeline에 넘긴 frames의 인덱스와 그 프레임 spans의 인덱스
        std::size_t frame = 0;
        std::size_t span = 0;
    };

    struct ThreadLane {
        std::uint8_t thread = 0;
        Rect header;
    };

    struct Divider {
        std::uint64_t frame = 0;
        float x = 0;
    };
    // 보이는 부분으로 자른 프레임 구간: 번호표용
    struct Segment {
        std::uint64_t frame = 0;
        double ms = 0;
        Rect rect;
    };

    struct Timeline {
        View view;
        // 프레임 번호표 줄
        Rect ruler;
        Rect mainCpuHeader;
        // 메인 밖 스레드의 CPU. 스레드 번호순
        std::vector<ThreadLane> threads;
        Rect gpuHeader;
        // 선택 프레임 배경띠. 보이는 부분만
        std::optional<Rect> selectedBand;
        // 보이는 경계만, 직전 경계와 kMinDividerGap 미만이면 제외
        std::vector<Divider> dividers;
        std::vector<Segment> segments;
        // 보이는 구간과 겹치는 구간만. 1px 미만 구간은 1px로 키우되
        // 같은 줄에서 앞 블록 안에 들어가면 생략
        std::vector<Block> blocks;
    };
    constexpr float kMinDividerGap = 2;

    // 줄별 가장 깊은 깊이. 메인 CPU 줄과 GPU 줄은 비어도 자리를 가짐
    struct LaneDepths {
        std::map<std::uint8_t, int> cpu{{0, 0}};
        int gpu = 0;
    };
    LaneDepths laneDepths(std::span<const Summary> frames);

    // frames: 시간순. lanes가 null이면 넘긴 프레임 전체의 깊이로 줄을 배치.
    // 팬, 줌에 줄이 흔들리지 않게 하려면 기록 전체의 laneDepths를 넘김
    Timeline timeline(
        const Rect& area,
        std::span<const Frame> frames,
        const View& view,
        float rowHeight,
        std::optional<std::uint64_t> selected = std::nullopt,
        const LaneDepths* lanes = nullptr
    );
    std::optional<Block> blockAt(const Timeline& t, float x, float y);
    std::optional<std::uint64_t> frameLabelAt(
        const Timeline& t,
        float x,
        float y
    );

    std::string label(const Span& span);

    // 0 이상 1 미만. 이름에서 첫 ':' 앞(청크)만 해시: 같은 스크립트는 같은 색
    float scriptHue(std::string_view name);
    // 기록 범위보다 좁을 때만 보이는 구간과 배율. 아니면 전체 길이
    std::string rangeLabel(const View& v, const Extent& extent);
    // 최근 sampleCount 프레임의 벽시계 평균 기준
    double fps(std::span<const Summary> frames, std::size_t sampleCount = 60);
}

profiler::view::Metrics profiler::view::metrics(float pixelDensity) {
    pixelDensity = std::max(pixelDensity, 0.5f);
    return {
        .padding = 8 * pixelDensity,
        .textSize = 13 * pixelDensity,
        .statusHeight = 44 * pixelDensity,
        .graphHeight = 160 * pixelDensity,
        .rowHeight = 20 * pixelDensity,
        .minBarWidth = 4 * pixelDensity,
    };
}

profiler::view::Layout profiler::view::layout(
    float width,
    float height,
    const Metrics& m
) {
    float innerW = std::max(width - 2 * m.padding, 0.0f);
    Rect status{m.padding, m.padding, innerW, m.statusHeight};
    float graphH =
        std::clamp(height - status.bottom() - 3 * m.padding, 0.0f, m.graphHeight);
    Rect graph{m.padding, status.bottom() + m.padding, innerW, graphH};
    float top = graph.bottom() + m.padding;
    Rect timeline{
        m.padding, top, innerW, std::max(height - top - m.padding, 0.0f)
    };
    return {status, graph, timeline};
}

profiler::view::Graph profiler::view::graph(
    const Rect& area,
    std::span<const Summary> frames,
    std::optional<std::uint64_t> selected,
    float minBarWidth
) {
    Graph g;
    float half = area.h / 2;
    float gap = std::min(4.0f, half / 4);
    g.cpuRow = {area.x, area.y, area.w, half - gap / 2};
    g.gpuRow = {area.x, area.y + half + gap / 2, area.w, half - gap / 2};

    auto slots = static_cast<std::size_t>(
        std::max(1.0f, std::floor(area.w / std::max(minBarWidth, 1.0f)))
    );
    std::size_t visible = std::min(frames.size(), slots);
    auto shown = frames.last(visible);

    double peak = 0;
    for (const Summary& s : shown)
        peak = std::max({peak, s.cpuMs, s.gpuMs.value_or(0)});
    g.msPerRowHeight = std::clamp(peak * 1.1, 2 * kBudgetMs, 100.0);

    auto heightOf = [&](double ms, const Rect& row) {
        return static_cast<float>(std::min(ms / g.msPerRowHeight, 1.0)) * row.h;
    };
    g.cpuBudgetY = g.cpuRow.bottom() - heightOf(kBudgetMs, g.cpuRow);
    g.gpuBudgetY = g.gpuRow.bottom() - heightOf(kBudgetMs, g.gpuRow);
    // 0이 아닌 값은 최소 1px로 보임
    auto barHeight = [&](double ms, const Rect& row) {
        float h = heightOf(ms, row);
        return ms > 0 ? std::max(h, std::min(1.0f, row.h)) : h;
    };

    float slotW = area.w / static_cast<float>(slots);
    float barW = slotW >= 3 ? slotW - 1 : slotW;
    g.bars.reserve(visible);
    for (std::size_t i = 0; i < visible; i++) {
        const Summary& s = shown[i];
        float x = area.right() - static_cast<float>(visible - i) * slotW;
        Bar bar{
            .frame = s.number,
            .slot = {x, area.y, slotW, area.h},
            .selected = selected && *selected == s.number,
        };
        float ch = barHeight(s.cpuMs, g.cpuRow);
        bar.cpu = {x, g.cpuRow.bottom() - ch, barW, ch};
        if (s.gpuMs) {
            float gh = barHeight(*s.gpuMs, g.gpuRow);
            bar.gpu = Rect{x, g.gpuRow.bottom() - gh, barW, gh};
        }
        g.bars.push_back(bar);
    }
    return g;
}

std::optional<std::uint64_t> profiler::view::frameAt(
    const Graph& g,
    float x,
    float y
) {
    for (const Bar& bar : g.bars)
        if (bar.slot.contains(x, y))
            return bar.frame;
    return std::nullopt;
}

profiler::view::Extent profiler::view::extentOf(
    std::span<const Summary> frames
) {
    if (frames.empty())
        return {};
    return {
        static_cast<double>(frames.front().startNs),
        static_cast<double>(frames.back().endNs),
    };
}

namespace {
    using profiler::view::Extent;
    using profiler::view::View;

    // length는 extent 안에 들어가게 줄이고 start는 범위 안으로
    View placed(View v, double start, double length, const Extent& extent) {
        length = std::min(length, extent.length());
        start = std::clamp(start, extent.startNs, extent.endNs - length);
        v.startNs = start;
        v.endNs = start + length;
        return v;
    }

    const profiler::Summary* find(
        std::span<const profiler::Summary> frames,
        std::uint64_t number
    ) {
        auto it = std::ranges::lower_bound(
            frames, number, {}, &profiler::Summary::number
        );
        return it != frames.end() && it->number == number ? &*it : nullptr;
    }
}

profiler::view::View profiler::view::fit(
    std::span<const Summary> frames,
    std::optional<std::uint64_t> selected
) {
    if (frames.empty())
        return {};
    const Summary* pick = selected ? find(frames, *selected) : nullptr;
    std::size_t last = pick ? static_cast<std::size_t>(pick - frames.data())
                            : frames.size() - 1;
    std::size_t first = last;
    while (first > 0 && last + 1 - first < kFitFrames &&
           static_cast<double>(frames[last].endNs - frames[first - 1].startNs) <=
               kFitMaxNs)
        first--;
    double start = static_cast<double>(frames[first].startNs);
    double end = static_cast<double>(frames[last].endNs);
    return {start, std::max(end, start + kMinVisibleNs), true};
}

profiler::view::View profiler::view::zoomAbout(
    View v,
    double anchor,
    double factor,
    const Extent& extent
) {
    if (extent.length() <= 0 || factor <= 0 || v.empty())
        return v;
    anchor = std::clamp(anchor, 0.0, 1.0);
    double shortest = std::min(kMinVisibleNs, extent.length());
    double length = std::clamp(v.length() / factor, shortest, extent.length());
    double start = v.startNs + anchor * (v.length() - length);
    v = placed(v, start, length, extent);
    v.follow = false;
    return v;
}

profiler::view::View profiler::view::pan(
    View v,
    double viewFractions,
    const Extent& extent
) {
    if (extent.length() <= 0 || v.empty())
        return v;
    v = placed(v, v.startNs + viewFractions * v.length(), v.length(), extent);
    v.follow = false;
    return v;
}

profiler::view::View profiler::view::panTicks(
    View v,
    double ticks,
    const Extent& extent
) {
    return pan(v, ticks * kTickPanFraction, extent);
}

double profiler::view::wheelPanTicks(double x, double y, bool shift) {
    return x != 0 ? x : (shift ? -y : 0);
}

double profiler::view::pinchZoomFactor(double scale) {
    if (!std::isfinite(scale) || scale <= 0)
        return 1;
    return std::clamp(scale, kMinPinchFactor, kMaxPinchFactor);
}

profiler::view::View profiler::view::followFrames(
    View v,
    std::span<const Summary> frames,
    std::optional<std::uint64_t> selected,
    bool live,
    bool selectionChanged
) {
    if (frames.empty())
        return v;
    if (v.empty() || (live && v.follow))
        return fit(frames, live ? std::optional(frames.back().number) : selected);

    Extent extent = extentOf(frames);
    v = placed(v, v.startNs, v.length(), extent);
    const Summary* pick =
        selected && !live && selectionChanged ? find(frames, *selected) : nullptr;
    if (!pick)
        return v;
    auto start = static_cast<double>(pick->startNs);
    auto end = static_cast<double>(pick->endNs);
    if (end <= v.startNs)
        return placed(v, start, v.length(), extent);
    if (start >= v.endNs)
        return placed(v, end - v.length(), v.length(), extent);
    return v;
}

profiler::view::View profiler::view::toEnd(
    View v,
    std::span<const Summary> frames
) {
    if (frames.empty() || v.empty())
        return v;
    Extent extent = extentOf(frames);
    return placed(v, extent.endNs - v.length(), v.length(), extent);
}

double profiler::view::anchorAt(const Rect& area, float x) {
    if (area.w <= 0)
        return 0.5;
    return std::clamp(static_cast<double>(x - area.x) / area.w, 0.0, 1.0);
}

std::pair<std::size_t, std::size_t> profiler::view::visibleFrames(
    std::span<const Summary> frames,
    double startNs,
    double endNs,
    std::size_t margin
) {
    auto first = std::ranges::partition_point(frames, [&](const Summary& s) {
        return static_cast<double>(s.endNs) <= startNs;
    });
    auto last = std::ranges::partition_point(frames, [&](const Summary& s) {
        return static_cast<double>(s.startNs) < endNs;
    });
    auto a = static_cast<std::size_t>(first - frames.begin());
    auto b = static_cast<std::size_t>(last - frames.begin());
    b = std::max(a, b);
    return {a - std::min(a, margin), b};
}

profiler::view::LaneDepths profiler::view::laneDepths(
    std::span<const Summary> frames
) {
    LaneDepths out;
    for (const Summary& f : frames) {
        for (const LaneDepth& lane : f.cpuLanes) {
            int& deepest = out.cpu[lane.thread];
            deepest = std::max<int>(deepest, lane.depth);
        }
        out.gpu = std::max<int>(out.gpu, f.gpuDepth.value_or(0));
    }
    return out;
}

profiler::view::Timeline profiler::view::timeline(
    const Rect& area,
    std::span<const Frame> frames,
    const View& view,
    float rowHeight,
    std::optional<std::uint64_t> selected,
    const LaneDepths* lanes
) {
    Timeline t{.view = view};
    t.ruler = {area.x, area.y, area.w, rowHeight};
    LaneDepths own;
    if (!lanes) {
        for (const Frame& f : frames)
            for (const Span& s : f.spans) {
                int& deepest = s.track == Track::Cpu ? own.cpu[s.thread] : own.gpu;
                deepest = std::max<int>(deepest, s.depth);
            }
        lanes = &own;
    }

    std::map<std::uint8_t, float> firstRow;
    float y = t.ruler.bottom();
    for (auto [thread, depth] : lanes->cpu) {
        Rect header{area.x, y, area.w, rowHeight};
        if (thread == 0)
            t.mainCpuHeader = header;
        else
            t.threads.push_back({thread, header});
        firstRow[thread] = header.bottom();
        y = header.bottom() + rowHeight * static_cast<float>(depth + 1) +
            rowHeight / 2;
    }
    t.gpuHeader = {area.x, y, area.w, rowHeight};

    double viewLength = std::max(view.length(), 1.0);
    auto xOf = [&](std::int64_t ns) {
        double offset = static_cast<double>(ns) - view.startNs;
        return area.x + static_cast<float>(offset / viewLength) * area.w;
    };
    auto inView = [&](const Span& s) {
        return static_cast<double>(s.startNs) < view.endNs &&
               static_cast<double>(std::max(s.endNs, s.startNs + 1)) >
                   view.startNs;
    };

    float bandTop = t.ruler.y;
    float lastDivider = -kMinDividerGap;
    std::map<float, float> rowEnd;
    for (std::size_t fi = 0; fi < frames.size(); fi++) {
        const Frame& f = frames[fi];
        float fx0 = xOf(f.startNs);
        float fx1 = xOf(f.endNs);
        float cx0 = std::max(fx0, area.x);
        float cx1 = std::min(fx1, area.right());
        if (cx1 > cx0) {
            if (selected && *selected == f.number)
                t.selectedBand = Rect{cx0, bandTop, cx1 - cx0, area.bottom() - bandTop};
            if (cx1 - cx0 >= kMinDividerGap)
                t.segments.push_back(
                    {f.number, f.wallMs(), {cx0, area.y, cx1 - cx0, rowHeight}}
                );
        }
        if (fx0 >= area.x && fx0 < area.right() &&
            fx0 - lastDivider >= kMinDividerGap - 1e-3f) {
            t.dividers.push_back({f.number, fx0});
            lastDivider = fx0;
        }

        for (std::size_t i = 0; i < f.spans.size(); i++) {
            const Span& s = f.spans[i];
            if (!inView(s))
                continue;
            float top = s.track == Track::Cpu ? firstRow[s.thread]
                                              : t.gpuHeader.bottom();
            float y0 = top + rowHeight * static_cast<float>(s.depth);
            float x0 = std::max(xOf(s.startNs), area.x);
            float x1 = std::min(xOf(s.endNs), area.right());
            if (x1 - x0 < 1) {
                auto [it, fresh] = rowEnd.try_emplace(y0, x0);
                if (!fresh && x0 < it->second)
                    continue;
                x1 = std::max(x1, x0 + 1);
                it->second = x1;
            }
            t.blocks.push_back({{x0, y0, x1 - x0, rowHeight - 1}, fi, i});
        }
    }
    return t;
}

std::optional<profiler::view::Block> profiler::view::blockAt(
    const Timeline& t,
    float x,
    float y
) {
    for (const Block& b : t.blocks)
        if (b.rect.contains(x, y))
            return b;
    return std::nullopt;
}

std::optional<std::uint64_t> profiler::view::frameLabelAt(
    const Timeline& t,
    float x,
    float y
) {
    for (const Segment& s : t.segments)
        if (s.rect.contains(x, y))
            return s.frame;
    return std::nullopt;
}

std::string profiler::view::label(const Span& span) {
    return std::format("{} {:.2f} ms", span.name, span.ms());
}

float profiler::view::scriptHue(std::string_view name) {
    std::uint32_t h = 2166136261u;
    for (char c : name.substr(0, name.find(':'))) {
        h ^= static_cast<unsigned char>(c);
        h *= 16777619u;
    }
    return static_cast<float>(h % 360u) / 360.0f;
}

std::string profiler::view::rangeLabel(const View& v, const Extent& extent) {
    double total = extent.length();
    if (v.length() >= total)
        return std::format("{:.2f} ms", total / 1e6);
    return std::format(
        "{:.3f} to {:.3f} ms of {:.2f} ms  x{:.1f}",
        (v.startNs - extent.startNs) / 1e6,
        (v.endNs - extent.startNs) / 1e6,
        total / 1e6,
        total / v.length()
    );
}

double profiler::view::fps(
    std::span<const Summary> frames,
    std::size_t sampleCount
) {
    auto recent = frames.last(std::min(frames.size(), sampleCount));
    double total = 0;
    for (const Summary& s : recent)
        total += s.wallMs;
    return total > 0 ? 1000.0 * static_cast<double>(recent.size()) / total : 0;
}
