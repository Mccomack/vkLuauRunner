module;
#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

export module profilerWindow;
import window;
import graphic;
import profiler;
import profilerPause;
import profilerView;

import std;

// Lua 없이 엔진이 직접 그리는 프로파일러 창. 메인 스레드 전용
export class ProfilerWindow {
   public:
    // 앱 전체 일시정지. 보기 고정은 앱이 함께 맞춤
    struct Controls {
        std::function<profiler::PauseReason()> reason;
        std::function<void(bool)> setPaused;
        std::function<void()> step;
    };

   private:
    static constexpr auto kInterval = std::chrono::milliseconds(33);

    graphic::app& renderer;
    Controls controls;
    std::unique_ptr<Window> window;
    graphic::app::TargetId target;
    SDL_WindowID windowId;
    bool closeRequested = false;

    std::optional<glm::vec2> pointer;
    // 마지막 그리기의 막대 배치: 클릭 판정용
    profiler::view::Graph lastGraph;
    // 마지막 그리기의 타임라인과 그 프레임 사본: 판정과 툴팁용
    profiler::view::Timeline lastTimeline;
    std::vector<profiler::Frame> lastShown;
    profiler::view::Rect lastTimelineArea;
    profiler::view::View range;
    // 마지막 그리기의 기록 요약과 선택: 확대, 이동, 키 처리용
    std::vector<profiler::Summary> lastSummaries;
    std::optional<std::uint64_t> lastSelected;
    // 구간을 선택에 맞춘 마지막 선택: 바뀔 때만 다시 맞춤
    std::optional<std::uint64_t> followedSelection;
    bool dragging = false;
    // 일시정지에서 풀린 직후 최신 프레임 추적으로 복귀하기 위함
    bool wasPaused = false;
    std::chrono::steady_clock::time_point nextDraw{};

    struct Painter;
    void handleKey(SDL_Keycode key);
    void handleWheel(const SDL_MouseWheelEvent& w, float density);
    void zoomView(double anchor, double factor);
    profiler::view::Extent extent() const {
        return profiler::view::extentOf(lastSummaries);
    }

   public:
    ProfilerWindow(graphic::app& renderer, Controls controls);
    ~ProfilerWindow();

    ProfilerWindow(const ProfilerWindow&) = delete;
    ProfilerWindow& operator=(const ProfilerWindow&) = delete;

    // 이 창의 이벤트면 처리하고 true
    bool handleEvent(const SDL_Event& e);
    bool wantsClose() const { return closeRequested; }

    std::chrono::nanoseconds untilNextDraw() const;
    void drawIfDue();
    void redrawSoon() { nextDraw = {}; }
};

namespace {
    using profiler::view::Rect;

    constexpr glm::vec4 kBackground{0.08f, 0.08f, 0.09f, 1.0f};
    constexpr glm::vec4 kPanel{0.13f, 0.13f, 0.15f, 1.0f};
    constexpr glm::vec4 kText{0.92f, 0.92f, 0.92f, 1.0f};
    constexpr glm::vec4 kDim{0.6f, 0.6f, 0.65f, 1.0f};
    constexpr glm::vec4 kCpu{0.30f, 0.60f, 0.95f, 1.0f};
    constexpr glm::vec4 kGpu{0.35f, 0.80f, 0.45f, 1.0f};
    constexpr glm::vec4 kSelectedBand{1.0f, 0.80f, 0.25f, 0.12f};
    constexpr glm::vec4 kDivider{0.5f, 0.5f, 0.58f, 0.35f};
    constexpr glm::vec4 kSelected{1.0f, 0.80f, 0.25f, 1.0f};
    constexpr glm::vec4 kBudget{0.95f, 0.35f, 0.35f, 0.8f};
    constexpr glm::vec4 kPaused{1.0f, 0.55f, 0.2f, 1.0f};
    constexpr glm::vec4 kTooltip{0.0f, 0.0f, 0.0f, 0.85f};

    glm::vec4 shade(glm::vec4 base, int depth) {
        float k = 1.0f - 0.12f * static_cast<float>(depth % 5);
        return {base.r * k, base.g * k, base.b * k, base.a};
    }

    glm::vec4 scriptColor(float hue) {
        constexpr float kSaturation = 0.45f;
        constexpr float kValue = 0.85f;
        auto channel = [&](float offset) {
            float k = std::fmod(offset + hue * 6.0f, 6.0f);
            return kValue *
                   (1.0f - kSaturation * std::clamp(std::min(k, 4.0f - k), 0.0f, 1.0f));
        };
        return {channel(5.0f), channel(3.0f), channel(1.0f), 1.0f};
    }

    // 폭에 맞게 뒤를 "..."로 줄임. UTF-8 중간은 안 자름. 안 들어가면 빈 문자열
    template <typename Width>
    std::string elide(std::string_view s, float maxWidth, Width width) {
        if (width(s) <= maxWidth)
            return std::string(s);
        for (std::size_t n = s.size(); n-- > 0;) {
            if ((static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
                continue;
            std::string cut = std::string(s.substr(0, n)) + "...";
            if (width(cut) <= maxWidth)
                return cut;
        }
        return {};
    }

    SDL_WindowID windowOf(const SDL_Event& e) {
        switch (e.type) {
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                return e.key.windowID;
            case SDL_EVENT_TEXT_INPUT:
                return e.text.windowID;
            case SDL_EVENT_MOUSE_MOTION:
                return e.motion.windowID;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                return e.button.windowID;
            case SDL_EVENT_MOUSE_WHEEL:
                return e.wheel.windowID;
            case SDL_EVENT_PINCH_BEGIN:
            case SDL_EVENT_PINCH_UPDATE:
            case SDL_EVENT_PINCH_END:
                return e.pinch.windowID;
            case SDL_EVENT_DROP_FILE:
                return e.drop.windowID;
            default:
                if (e.type >= SDL_EVENT_WINDOW_FIRST &&
                    e.type <= SDL_EVENT_WINDOW_LAST)
                    return e.window.windowID;
                return 0;
        }
    }
}

struct ProfilerWindow::Painter {
    graphic::app& renderer;
    graphic::app::TargetId target;
    float textSize;

    void rect(const Rect& r, glm::vec4 color) const {
        renderer.drawRect(target, {r.x, r.y}, {r.w, r.h}, color);
    }
    void text(std::string_view s, float x, float y, glm::vec4 color) const {
        renderer.drawText(target, s, {x, y}, textSize, color);
    }
    float width(std::string_view s) const {
        return renderer.measureText(s, textSize).x;
    }
    void clip(const Rect& r) const {
        renderer.setClip(target, glm::vec4(r.x, r.y, r.w, r.h));
    }
    void unclip() const { renderer.setClip(target, std::nullopt); }
};

ProfilerWindow::ProfilerWindow(graphic::app& renderer, Controls controls)
    : renderer(renderer),
      controls(std::move(controls)),
      window(std::make_unique<Window>(960, 600, true)) {
    window->setTitle("Profiler");
    target = renderer.addTarget(*window);
    windowId = SDL_GetWindowID(*window);
    profiler::recorder().setEnabled(true);
}

ProfilerWindow::~ProfilerWindow() {
    profiler::recorder().setEnabled(false);
    renderer.removeTarget(target);
}

bool ProfilerWindow::handleEvent(const SDL_Event& e) {
    SDL_WindowID target = windowOf(e);
    // macOS는 핀치의 windowID를 0으로 보냄(SDL_cocoawindow.m magnifyWithEvent)
    bool pinch = e.type == SDL_EVENT_PINCH_BEGIN ||
                 e.type == SDL_EVENT_PINCH_UPDATE ||
                 e.type == SDL_EVENT_PINCH_END;
    if (pinch && target == 0) {
        SDL_Window* focus = SDL_GetMouseFocus();
        target = focus ? SDL_GetWindowID(focus) : 0;
    }
    if (target != windowId)
        return false;

    float density = window->cachedDensity();
    switch (e.type) {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            closeRequested = true;
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            window->setPixelSize(e.window.data1, e.window.data2);
            window->refreshMetrics();
            break;
        case SDL_EVENT_WINDOW_RESIZED:
            window->setFinalSize(e.window.data1, e.window.data2);
            window->refreshMetrics();
            break;
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            window->refreshMetrics();
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_HIDDEN:
        case SDL_EVENT_WINDOW_OCCLUDED:
        case SDL_EVENT_WINDOW_EXPOSED:
            window->syncMinimizedFlag();
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            pointer.reset();
            break;
        case SDL_EVENT_MOUSE_MOTION:
            pointer = glm::vec2(e.motion.x, e.motion.y) * density;
            if (!(e.motion.state & SDL_BUTTON_LMASK))
                dragging = false;
            if (dragging && lastTimelineArea.w > 0)
                range = profiler::view::pan(
                    range, -e.motion.xrel * density / lastTimelineArea.w, extent()
                );
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button == SDL_BUTTON_LEFT)
                dragging = false;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            handleWheel(e.wheel, density);
            break;
        case SDL_EVENT_PINCH_UPDATE:
            // scale은 직전 갱신 대비 비율. focus_x는 모바일에서만 유효
            zoomView(
                pointer && lastTimelineArea.contains(pointer->x, pointer->y)
                    ? profiler::view::anchorAt(lastTimelineArea, pointer->x)
                    : 0.5,
                profiler::view::pinchZoomFactor(e.pinch.scale)
            );
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.button == SDL_BUTTON_LEFT) {
                float px = e.button.x * density;
                float py = e.button.y * density;
                dragging = lastTimelineArea.contains(px, py) &&
                           !profiler::view::blockAt(lastTimeline, px, py);
                auto frame = profiler::view::frameAt(lastGraph, px, py);
                if (!frame)
                    frame = profiler::view::frameLabelAt(lastTimeline, px, py);
                if (frame) {
                    if (controls.reason() == profiler::PauseReason::None)
                        controls.setPaused(true);
                    profiler::recorder().select(*frame);
                }
            }
            break;
        case SDL_EVENT_KEY_DOWN:
            handleKey(e.key.key);
            break;
    }
    nextDraw = {};
    return true;
}

void ProfilerWindow::zoomView(double anchor, double factor) {
    range = profiler::view::zoomAbout(range, anchor, factor, extent());
}

void ProfilerWindow::handleWheel(const SDL_MouseWheelEvent& w, float density) {
    float px = w.mouse_x * density;
    float py = w.mouse_y * density;
    if (!lastTimelineArea.contains(px, py))
        return;
    constexpr double kWheelZoom = 1.2;
    // direction은 표시일 뿐: 값에 시스템 스크롤 방향이 이미 반영됨
    double wx = w.x;
    double wy = w.y;
    SDL_Keymod mods = SDL_GetModState();
    bool zoomModifier = mods & (SDL_KMOD_CTRL | SDL_KMOD_GUI);
    bool shift = mods & SDL_KMOD_SHIFT;
    if (zoomModifier) {
        double amount = wy != 0 ? wy : wx;
        if (amount != 0)
            zoomView(
                profiler::view::anchorAt(lastTimelineArea, px),
                std::pow(kWheelZoom, amount)
            );
        return;
    }
    double horizontal = profiler::view::wheelPanTicks(wx, wy, shift);
    if (horizontal != 0)
        range = profiler::view::panTicks(range, horizontal, extent());
    else if (wy != 0)
        zoomView(
            profiler::view::anchorAt(lastTimelineArea, px),
            std::pow(kWheelZoom, wy)
        );
}

void ProfilerWindow::handleKey(SDL_Keycode key) {
    profiler::Recorder& r = profiler::recorder();
    constexpr double kKeyZoom = 1.25;
    switch (key) {
        case SDLK_PLUS:
        case SDLK_EQUALS:
        case SDLK_KP_PLUS:
            zoomView(0.5, kKeyZoom);
            break;
        case SDLK_MINUS:
        case SDLK_KP_MINUS:
            zoomView(0.5, 1 / kKeyZoom);
            break;
        case SDLK_0:
        case SDLK_KP_0:
            range = profiler::view::fit(lastSummaries, lastSelected);
            break;
        case SDLK_SPACE:
            controls.setPaused(controls.reason() == profiler::PauseReason::None);
            break;
        case SDLK_N:
        case SDLK_F10:
            controls.step();
            break;
        case SDLK_LEFT:
            r.step(-1);
            break;
        case SDLK_RIGHT:
            r.step(1);
            break;
        case SDLK_END:
            r.selectLatest();
            if (!lastSummaries.empty())
                range = profiler::view::fit(
                    lastSummaries, lastSummaries.back().number
                );
            break;
    }
}

std::chrono::nanoseconds ProfilerWindow::untilNextDraw() const {
    auto left = nextDraw - std::chrono::steady_clock::now();
    // 이미지가 준비되면 깨우기 이벤트가 와서 간격은 상한일 뿐
    if (left <= left.zero() && !renderer.readyToDraw(target, true))
        return kInterval;
    return std::max<std::chrono::nanoseconds>(left, {});
}

void ProfilerWindow::drawIfDue() {
    auto now = std::chrono::steady_clock::now();
    if (now < nextDraw || !renderer.readyToDraw(target, true))
        return;
    nextDraw = now + kInterval;

    profiler::Ignore ignore;
    namespace view = profiler::view;

    float density = window->cachedDensity();
    auto [lw, lh] = window->cachedSize();
    float width = static_cast<float>(lw) * density;
    float height = static_cast<float>(lh) * density;

    view::Metrics m = view::metrics(density);
    view::Layout layout = view::layout(width, height, m);
    Painter paint{renderer, target, m.textSize};
    profiler::Recorder& rec = profiler::recorder();

    std::vector<profiler::Summary> frames = rec.summaries();
    std::optional<profiler::Frame> frame = rec.selectedFrame();
    profiler::PauseReason pause = controls.reason();
    bool gpuSupported = renderer.gpuTimestampsSupported();

    renderer.clearText(target);
    paint.rect({0, 0, width, height}, kBackground);

    std::string status = "Waiting for frames";
    if (frame) {
        std::optional<double> gpu = frame->trackMs(profiler::Track::Gpu);
        status = std::format(
            "Frame {}   CPU {:.2f} ms   GPU {}   Wall {:.2f} ms   FPS {:.0f}",
            frame->number,
            frame->trackMs(profiler::Track::Cpu).value_or(0),
            gpu ? std::format("{:.2f} ms", *gpu) : std::string("-"),
            frame->wallMs(),
            view::fps(frames)
        );
    }
    paint.text(status, layout.status.x, layout.status.y, kText);
    if (pause != profiler::PauseReason::None) {
        std::string_view label = pause == profiler::PauseReason::Breakpoint
                                     ? "PAUSED: Breakpoint"
                                     : "PAUSED";
        paint.text(
            label,
            layout.status.right() - paint.width(label),
            layout.status.y,
            kPaused
        );
    }
    paint.text(
        "F3 close   Space pause   N/F10 next frame   Left/Right frame   "
        "End newest   Wheel/pinch/Ctrl+wheel zoom, horizontal scroll/Shift+wheel/drag pan   0 fit",
        layout.status.x,
        layout.status.y + m.textSize * 1.6f,
        kDim
    );

    lastGraph = view::graph(
        layout.graph,
        frames,
        frame ? std::optional(frame->number) : std::nullopt,
        m.minBarWidth
    );
    paint.rect(lastGraph.cpuRow, kPanel);
    paint.rect(lastGraph.gpuRow, kPanel);
    for (const view::Bar& bar : lastGraph.bars) {
        paint.rect(bar.cpu, bar.selected ? kSelected : kCpu);
        if (bar.gpu)
            paint.rect(*bar.gpu, bar.selected ? kSelected : kGpu);
        if (bar.selected)
            paint.rect({bar.slot.x, bar.slot.y, bar.slot.w, 2 * density}, kSelected);
    }
    float line = std::max(1.0f, density);
    paint.rect(
        {layout.graph.x, lastGraph.cpuBudgetY, layout.graph.w, line}, kBudget
    );
    paint.rect(
        {layout.graph.x, lastGraph.gpuBudgetY, layout.graph.w, line}, kBudget
    );
    paint.text(
        std::format(
            "CPU  (scale {:.0f} ms, line 16.7 ms)", lastGraph.msPerRowHeight
        ),
        lastGraph.cpuRow.x + m.padding / 2,
        lastGraph.cpuRow.y + m.padding / 2,
        kDim
    );
    paint.text(
        gpuSupported ? "GPU" : "GPU timestamps unsupported",
        lastGraph.gpuRow.x + m.padding / 2,
        lastGraph.gpuRow.y + m.padding / 2,
        kDim
    );

    std::optional<std::string> tooltip;
    if (pointer)
        if (auto hovered =
                view::frameAt(lastGraph, pointer->x, pointer->y)) {
            for (const profiler::Summary& s : frames)
                if (s.number == *hovered)
                    tooltip = std::format(
                        "Frame {}  CPU {:.2f} ms  GPU {}",
                        s.number,
                        s.cpuMs,
                        s.gpuMs ? std::format("{:.2f} ms", *s.gpuMs)
                                : std::string("-")
                    );
        }

    lastTimelineArea = {};
    lastShown.clear();
    lastSelected = frame ? std::optional(frame->number) : std::nullopt;
    if (frame && !frames.empty()) {
        bool selectionChanged = lastSelected != followedSelection;
        followedSelection = lastSelected;
        bool live = pause == profiler::PauseReason::None;
        if (live && wasPaused) {
            range = view::toEnd(range, frames);
            range.follow = true;
        }
        range = view::followFrames(
            range,
            frames,
            lastSelected,
            live,
            selectionChanged
        );
        wasPaused = !live;
        auto [first, last] =
            view::visibleFrames(frames, range.startNs, range.endNs, 1);
        if (first < last)
            lastShown = rec.frames(frames[first].number, frames[last - 1].number);
        view::LaneDepths lanes = view::laneDepths(frames);
        view::Timeline tl = view::timeline(
            layout.timeline, lastShown, range, m.rowHeight, lastSelected, &lanes
        );
        lastTimelineArea = layout.timeline;

        paint.clip(layout.timeline);
        if (tl.selectedBand)
            paint.rect(*tl.selectedBand, kSelectedBand);
        float lineTop = tl.ruler.y;
        float lineHeight = layout.timeline.bottom() - lineTop;
        for (const view::Divider& d : tl.dividers)
            paint.rect({d.x, lineTop, line, lineHeight}, kDivider);
        for (const view::Segment& seg : tl.segments) {
            if (seg.rect.w < m.textSize)
                continue;
            std::string full = std::format("#{} {:.1f} ms", seg.frame, seg.ms);
            std::string shortText = std::format("#{}", seg.frame);
            float pad = 3 * density;
            const std::string& text =
                paint.width(full) + pad <= seg.rect.w ? full : shortText;
            if (paint.width(text) + pad <= seg.rect.w)
                paint.text(text, seg.rect.x + pad, seg.rect.y, kDim);
        }

        paint.text("CPU", tl.mainCpuHeader.x, tl.mainCpuHeader.y, kDim);
        for (const view::ThreadLane& lane : tl.threads)
            paint.text(
                [&] {
                    std::string name = profiler::trackName(lane.thread);
                    return name.empty()
                               ? std::format("CPU thread {}", lane.thread)
                               : std::format("CPU {}", name);
                }(),
                lane.header.x,
                lane.header.y,
                kDim
            );
        paint.text(
            gpuSupported ? "GPU (aligned to submit)" : "GPU timestamps unsupported",
            tl.gpuHeader.x,
            tl.gpuHeader.y,
            kDim
        );
        std::string rangeText = view::rangeLabel(range, view::extentOf(frames));
        paint.text(
            rangeText,
            layout.timeline.right() - paint.width(rangeText),
            tl.mainCpuHeader.y,
            kDim
        );

        for (const view::Block& b : tl.blocks) {
            const profiler::Span& s = lastShown[b.frame].spans[b.span];
            glm::vec4 base = s.track == profiler::Track::Cpu ? kCpu : kGpu;
            if (s.script)
                base = scriptColor(view::scriptHue(s.name));
            paint.rect(b.rect, shade(base, s.depth));

            float pad = 3 * density;
            if (b.rect.w < m.textSize * 3)
                continue;
            std::string text = elide(
                view::label(s),
                b.rect.w - 2 * pad,
                [&](std::string_view t) { return paint.width(t); }
            );
            if (!text.empty())
                paint.text(text, b.rect.x + pad, b.rect.y + pad, kBackground);
        }
        paint.unclip();
        lastTimeline = std::move(tl);

        if (pointer)
            if (auto hovered = view::blockAt(lastTimeline, pointer->x, pointer->y)) {
                const profiler::Frame& owner = lastShown[hovered->frame];
                const profiler::Span& s = owner.spans[hovered->span];
                tooltip = std::format(
                    "{}  {:.3f} ms  (frame {}, +{:.3f} ms)",
                    s.name,
                    s.ms(),
                    owner.number,
                    (s.startNs - owner.startNs) / 1e6
                );
            }
    }
    lastSummaries = std::move(frames);

    if (tooltip && pointer) {
        float pad = 4 * density;
        float w = paint.width(*tooltip) + 2 * pad;
        float h = m.textSize + 2 * pad;
        float x = std::min(pointer->x + 12 * density, width - w);
        float y = std::min(pointer->y + 16 * density, height - h);
        paint.rect({x, y, w, h}, kTooltip);
        paint.text(*tooltip, x + pad, y + pad, kText);
    }

    renderer.drawFrame(target, true);
}
