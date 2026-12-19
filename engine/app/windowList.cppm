module;
#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

export module windowList;
import window;
import graphic;
import frameDriver;
import lastResizeDraw;
import loopPolicy;
import luauWindowImpl;
import input;
import luau;
import menu;
import guiBridge;
import ui;
import profiler;
import profilerPause;

import logger;

import std;

// 창은 전부 스크립트가 만듦. 닫힌 창의 객체는 State가 끝날 때까지 남김:
// 스크립트가 핸들을 쥐고 있음. 그래서 app의 luaState보다 먼저 선언 (종료 훅).
// FrameDriver 콜백이 this를 잡아서 옮길 수 없음
export class WindowList {
   public:
    using Duration = std::chrono::steady_clock::duration;
    // 루프 자신이 게시한 작업으로 세도록 notify를 감쌈
    using PostFromLoop = std::function<void(const std::function<void()>&)>;
    // 지금 파괴해도 되면 true. 파일 대화상자가 아직 쥐고 있으면 false
    using ReleaseDialogs = std::function<bool(Window&)>;
    using ConfigureSurface = std::function<void(Window&)>;

   private:
    struct Entry {
        std::unique_ptr<Window> window;
        graphic::app::TargetId target;
        FrameDriver frames;
        LuauWindowImpl impl;
        luau::object::WindowObject object;
        SDL_WindowID id;
        // 타이머 스레드의 drawOverlay가 읽음
        std::atomic<bool> closing{false};
        app::LastResizeDraw lastResizeDraw;
        // 그리기를 멈췄고 대화상자가 돌아오길 기다리는 중
        bool detached = false;
        std::chrono::steady_clock::time_point lastRender =
            std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point fpsStart = lastRender;
        int fpsFrames = 0;

        Entry(
            WindowList& owner,
            std::unique_ptr<Window> win,
            graphic::app::TargetId targetId,
            input::handler& inputs,
            menu::Backend& menuBackend
        )
            : window(std::move(win)),
              target(targetId),
              frames([this, &owner] { return owner.drawEntry(*this); }),
              impl(*window, frames, inputs, menuBackend),
              object(impl),
              id(SDL_GetWindowID(*window)) {}
    };

    graphic::app& renderer;
    input::handler& inputs;
    // entries보다 오래 살아야 함
    menu::Backend& menus;
    profiler::Pause& pause;
    std::function<void()> windowOpened;
    ReleaseDialogs releaseDialogs;
    PostFromLoop postFromLoop;
    ConfigureSurface configureSurface;

    std::list<Entry> entries;
    // 크기 변경 감시자(OS 스레드)가 읽음
    std::mutex entriesMutex;

    bool drawEntry(Entry& entry);
    void drawOverlay(Entry& entry);
    Entry* liveEntryOf(SDL_WindowID id);

    static app::DrawSize drawSizeOf(const Window& window) {
        return {window.getPixelSize(), window.cachedSize()};
    }

   public:
    enum class FrameCaller { Loop, TrackingPump };

    WindowList(
        graphic::app& renderer,
        input::handler& inputs,
        menu::Backend& menus,
        profiler::Pause& pause,
        std::function<void()> windowOpened,
        ReleaseDialogs releaseDialogs,
        PostFromLoop postFromLoop,
        ConfigureSurface configureSurface
    )
        : renderer(renderer),
          inputs(inputs),
          menus(menus),
          pause(pause),
          windowOpened(std::move(windowOpened)),
          releaseDialogs(std::move(releaseDialogs)),
          postFromLoop(std::move(postFromLoop)),
          configureSurface(std::move(configureSurface)) {}

    WindowList(const WindowList&) = delete;
    WindowList& operator=(const WindowList&) = delete;

    // 락을 잡은 채로 f(Window&, WindowObject&) 호출. f 안에서 스크립트를 부르지
    // 말 것
    template <typename F>
    bool withWindow(SDL_WindowID id, F&& f) {
        std::scoped_lock lock(entriesMutex);

        for (Entry& s : entries) {
            if (s.window && !s.closing && s.id == id) {
                f(*s.window, s.object);
                return true;
            }
        }
        return false;
    }

    // 스크립트를 부를 수 있는 핸들러용: 창 포인터만 락 안에서 찾고 락 밖에서
    // 호출. 파괴는 메인 스레드의 reapClosed에서만 일어나서 안전
    template <typename F>
    void dispatch(SDL_WindowID id, F&& f) {
        Window* win = nullptr;
        luau::object::WindowObject* obj = nullptr;
        withWindow(id, [&](Window& w, auto& o) {
            win = &w;
            obj = &o;
        });
        if (win)
            f(*win, *obj);
    }

    luau::object::WindowObject& createWindow(
        const luau::object::WindowObject::Spec& spec
    );
    SDL_Window* sdlWindowOf(luau::object::WindowObject* object);
    void onMenuClick(SDL_WindowID window, int tag, std::uintptr_t generation);
    void onContextMenuClick(
        SDL_WindowID window,
        int tag,
        std::uintptr_t generation
    );
    void reapClosed();
    bool hasClosingWindow();
    bool hasLiveWindow();
    void requestCloseAll(bool force = false);
    void forceCloseAll() { requestCloseAll(true); }

    // 그린 창이 있으면 true. 추적 펌프는 감시자가 이미 그린 화면을 건너뜀
    bool drawFrames(FrameCaller caller);
    void forgetResizeDraws();
    void suspendVSync(SDL_WindowID id, bool suspended);
    std::chrono::nanoseconds untilNextFrame(std::chrono::nanoseconds atMost);
    void markLoopTick();
    void shiftClocks(Duration by);
    void stopFrames();
    void removeTargets();

    // SDL_AddEventWatch용. userdata는 WindowList*
    static bool resizingEventWatcher(void* userdata, SDL_Event* e);
};

luau::object::WindowObject& WindowList::createWindow(
    const luau::object::WindowObject::Spec& spec
) {
    auto win = std::make_unique<Window>(spec.width, spec.height, spec.visible);
    win->setTitle(spec.title);

    graphic::app::TargetId target = renderer.addTarget(*win);
    configureSurface(*win);

    std::scoped_lock lock(entriesMutex);
    Entry& s =
        entries.emplace_back(*this, std::move(win), target, inputs, menus);
    s.frames.setFpsLimit(app::kDefaultFpsLimit);
    s.frames.start();
    s.object.setOnClose([&s] { s.closing = true; });
    windowOpened();

    return s.object;
}

SDL_Window* WindowList::sdlWindowOf(luau::object::WindowObject* object) {
    std::scoped_lock lock(entriesMutex);
    for (Entry& s : entries)
        if (&s.object == object && s.window && !s.closing)
            return *s.window;
    return nullptr;
}

void WindowList::onMenuClick(
    SDL_WindowID window,
    int tag,
    std::uintptr_t generation
) {
    LuauWindowImpl* impl = nullptr;
    luau::object::WindowObject* obj = nullptr;
    {
        std::scoped_lock lock(entriesMutex);
        for (Entry& s : entries)
            if (s.window && !s.closing && s.id == window) {
                impl = &s.impl;
                obj = &s.object;
            }
    }
    if (!impl)
        return;

    if (auto click = impl->onMenuClick(tag, generation))
        obj->notifyMenuClicked(click->id, click->checked);
}

void WindowList::onContextMenuClick(
    SDL_WindowID window,
    int tag,
    std::uintptr_t generation
) {
    LuauWindowImpl* impl = nullptr;
    luau::object::WindowObject* obj = nullptr;
    {
        std::scoped_lock lock(entriesMutex);
        for (Entry& s : entries)
            if (s.window && !s.closing && s.id == window) {
                impl = &s.impl;
                obj = &s.object;
            }
    }
    if (!impl)
        return;
    if (auto click = impl->onContextMenuClick(tag, generation))
        obj->notifyContextMenuClicked(click->id, click->checked);
}

// 창마다 UI 트리, FPS 글자, 직접 그리는 메뉴를 한 목록으로 쌓아 그림.
// 논리 좌표를 swapchain 픽셀로 바꿈. 메뉴가 덮는 만큼 FPS 글자를 내림
void WindowList::drawOverlay(Entry& entry) {
    std::vector<menu::DrawCommand> commands;
    const std::string fpsText =
        std::format("vkLuauRunner\nFPS: {}", entry.frames.getFps());

    std::scoped_lock lock(entriesMutex);
    {
        if (!entry.window || entry.closing)
            return;

        float density = entry.window->cachedDensity();
        float inset = menus.topInset(*entry.window);
        auto [width, height] = entry.window->cachedSize();

        commands.clear();
        menus.collectDraw(
            *entry.window,
            {static_cast<float>(width), static_cast<float>(height), density},
            commands
        );

        auto measure = [&](std::string_view text, float size) {
            glm::vec2 m = renderer.measureText(text, size * density);
            return ui::Vec2{m.x / density, m.y / density};
        };

        // 렌더러 세대와 밀도가 같으면 측정값도 같음
        std::uint64_t measureKey = (renderer.measureGeneration() << 32) ^
                                   std::bit_cast<std::uint32_t>(density);

        ui::DrawList list;
        {
            luau::object::GuiTree& gui = entry.object.gui();
            std::scoped_lock guiLock(gui.mutex);
            list = guiBridge::compose(
                gui.tree,
                gui.pointer,
                ui::Vec2{static_cast<float>(width), static_cast<float>(height)},
                measure,
                fpsText,
                inset,
                commands,
                measureKey
            );
        }

        list = guiBridge::toPixels(std::move(list), density);
        for (const ui::DrawCmd& c : list) {
            glm::vec4 color(c.rgba[0], c.rgba[1], c.rgba[2], c.rgba[3]);
            glm::vec2 pos(c.rect.x, c.rect.y);
            glm::vec2 size(c.rect.w, c.rect.h);

            std::optional<glm::vec4> clip;
            if (c.clip)
                clip = glm::vec4(c.clip->x, c.clip->y, c.clip->w, c.clip->h);
            renderer.setClip(entry.target, clip);

            switch (c.kind) {
                case ui::DrawKind::Rect:
                    renderer.drawRoundedRect(
                        entry.target,
                        pos,
                        size,
                        color,
                        c.radius,
                        c.strokeWidth,
                        glm::vec4(
                            c.strokeRgba[0],
                            c.strokeRgba[1],
                            c.strokeRgba[2],
                            c.strokeRgba[3]
                        )
                    );
                    break;
                case ui::DrawKind::Image:
                    renderer.drawImage(
                        entry.target, c.image, pos, size, color, c.radius
                    );
                    break;
                case ui::DrawKind::Text:
                    renderer.drawText(
                        entry.target, c.text, pos, c.textSize, color
                    );
                    break;
            }
        }
        renderer.setClip(entry.target, std::nullopt);
    }
}

// 파일 대화상자가 열린 창은 대화상자를 끝내고 돌아온 뒤의 루프에서 파괴
void WindowList::reapClosed() {
    for (Entry& s : entries) {
        if (!s.closing || !s.window)
            continue;

        if (!s.detached) {
            s.frames.stop();
            renderer.removeTarget(s.target);
            s.impl.detach();
            s.frames.setFps(0);
            s.detached = true;
        }
        if (!releaseDialogs(*s.window))
            continue;

        std::scoped_lock lock(entriesMutex);
        s.window.reset();
    }
}

bool WindowList::hasClosingWindow() {
    return std::ranges::any_of(entries, [](const Entry& s) {
        return s.window && s.closing;
    });
}

bool WindowList::hasLiveWindow() {
    std::scoped_lock lock(entriesMutex);

    return std::ranges::any_of(entries, [](const Entry& s) {
        return s.window != nullptr;
    });
}

// requestClose가 스크립트를 부를 수 있어서 락 밖에서 호출
void WindowList::requestCloseAll(bool force) {
    std::vector<luau::object::WindowObject*> live;
    {
        std::scoped_lock lock(entriesMutex);
        for (Entry& s : entries)
            if (s.window)
                live.push_back(&s.object);
    }

    for (auto* obj : live)
        obj->requestClose(force);
}

bool WindowList::drawEntry(Entry& entry) {
    profiler::Scope scope("Draw");
    entry.fpsFrames++;
    auto now = std::chrono::steady_clock::now();
    if (now - entry.fpsStart >= std::chrono::seconds(1)) {
        entry.frames.setFps(entry.fpsFrames);
        Logger::Logf(Logger::Level::Trace, "FPS {}", entry.fpsFrames);
        entry.fpsFrames = 0;
        entry.fpsStart = now;
    }

    renderer.clearText(entry.target);
    {
        profiler::Scope ui("Build UI");
        drawOverlay(entry);
    }

    return renderer.drawFrame(entry.target, entry.frames.presentsWithVSync());
}

WindowList::Entry* WindowList::liveEntryOf(SDL_WindowID id) {
    std::scoped_lock lock(entriesMutex);
    for (Entry& s : entries)
        if (s.window && !s.closing && s.id == id)
            return &s;
    return nullptr;
}

std::chrono::nanoseconds WindowList::untilNextFrame(
    std::chrono::nanoseconds atMost
) {
    for (Entry& s : entries)
        if (s.window && !s.closing && s.frames.getFpsLimit() != 0)
            atMost = std::min(atMost, s.frames.untilNextFrame());
    return atMost;
}

// 정지 중에는 Lua 이벤트 없이 그림: 서 있는 Lua 큐에 쌓이지 않게
bool WindowList::drawFrames(FrameCaller caller) {
    bool drew = false;
    for (Entry& s : entries) {
        if (!s.window || s.closing)
            continue;
        profiler::WindowFrame plan = pause.windowFrame(s.frames.isFrameDue());
        if (plan == profiler::WindowFrame::Skip)
            continue;
        bool lua = plan == profiler::WindowFrame::DrawWithLua;

        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - s.lastRender).count();
        if (lua) {
            {
                profiler::Scope render("Render (Lua)");
                postFromLoop([&] { s.object.notifyPreRender(dt); });
            }
            s.lastRender = now;
            // OnPreRender 핸들러 안의 Close()
            if (s.closing)
                continue;
        }
        bool pumping = caller == FrameCaller::TrackingPump;
        app::DrawSize size = drawSizeOf(*s.window);
        if (pumping && !s.frames.isVSyncSuspended() &&
            s.lastResizeDraw.covers(size)) {
            Logger::Logf(
                Logger::Level::Trace,
                "PUMP skip same size {}x{}",
                size.pixel.first,
                size.pixel.second
            );
            continue;
        }
        if (pumping)
            Logger::Logf(
                Logger::Level::Trace,
                "PUMP draw {}x{}",
                size.pixel.first,
                size.pixel.second
            );
        bool presented = s.frames.draw();
        s.lastResizeDraw.forget();
        drew = true;
        if (presented && lua)
            postFromLoop([&] { s.object.notifyRender(dt); });
    }
    return drew;
}

void WindowList::forgetResizeDraws() {
    for (Entry& s : entries)
        s.lastResizeDraw.forget();
}

void WindowList::suspendVSync(SDL_WindowID id, bool suspended) {
    if (Entry* entry = liveEntryOf(id))
        entry->frames.setVSyncSuspended(suspended);
}

void WindowList::markLoopTick() {
    for (Entry& s : entries)
        if (s.window)
            s.frames.markLoopTick();
}

void WindowList::shiftClocks(Duration by) {
    for (Entry& s : entries)
        s.lastRender += by;
}

void WindowList::stopFrames() {
    for (Entry& s : entries)
        s.frames.stop();
}

void WindowList::removeTargets() {
    for (Entry& s : entries)
        if (s.window && !s.detached)
            renderer.removeTarget(s.target);
}

bool WindowList::resizingEventWatcher(void* userdata, SDL_Event* e) {
    auto* self = static_cast<WindowList*>(userdata);

    switch (e->type) {
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
            bool found =
                self->withWindow(e->window.windowID, [&](Window& win, auto&) {
                    win.setPixelSize(e->window.data1, e->window.data2);
                    win.refreshMetrics();
                });
            if (!found)
                break;

            Logger::Logf(
                Logger::Level::Trace,
                "EV pixel {}x{} draw",
                e->window.data1,
                e->window.data2
            );
            // 예외의 SDL C 프레임 통과 금지
            try {
                Entry* entry = self->liveEntryOf(e->window.windowID);
                if (entry && entry->frames.drawNow())
                    entry->lastResizeDraw.record(drawSizeOf(*entry->window));
            } catch (const std::exception& ex) {
                Logger::Log(ex.what(), "Error");
            } catch (...) {
                Logger::Log("unknown exception while drawing", "Error");
            }
            break;
        }
        case SDL_EVENT_WINDOW_RESIZED:
            self->withWindow(e->window.windowID, [&](Window& win, auto&) {
                win.setFinalSize(e->window.data1, e->window.data2);
                win.refreshMetrics();
            });
            break;
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            self->withWindow(e->window.windowID, [](Window& win, auto&) {
                win.refreshMetrics();
            });
            break;
    }

    return true;
}
