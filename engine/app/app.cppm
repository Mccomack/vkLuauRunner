module;
#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

export module app;
import window;
import vfs;
import content;
import fsio;
import graphic;
import frameDriver;
import luauWindowImpl;
import luauEngineImpl;
import luauGamepadImpl;
import pointerRouter;
import input;
import luau;
import menu;
import globalshortcut;
import luauClipboardImpl;
import luauAudioImpl;
import luauGlobalShortcutImpl;
import luauPowerImpl;
import notify;
import desktopServices;
import guiBridge;
import sdlDialogBackend;
import ui;
import profiler;
import profilerPause;
import profilerWindow;
import projinfo;

import osinfo;
import logger;
import Config;

import std;

export namespace app {
    class app;

    bool shouldExit(bool liveWindow, bool everHadWindow, bool pendingTasks) {
        return !liveWindow && (everHadWindow || !pendingTasks);
    }

    constexpr std::chrono::nanoseconds kMaxIdle = std::chrono::milliseconds(10);
    constexpr std::chrono::nanoseconds kPausedMaxIdle = std::chrono::seconds(1);

    bool isContinuousInput(const SDL_Event& e) {
        switch (e.type) {
            case SDL_EVENT_MOUSE_MOTION:
            case SDL_EVENT_MOUSE_WHEEL:
            case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_PEN_MOTION:
                return true;
            default:
                return false;
        }
    }

    // 정상 루프가 이번에 깨어났을 시점인지
    bool trackingStepDue(
        std::chrono::nanoseconds untilNextDraw,
        std::chrono::nanoseconds sinceLastTick
    ) {
        return untilNextDraw <= std::chrono::nanoseconds::zero() ||
               sinceLastTick >= kMaxIdle;
    }

    // Frame, Render 핸들러만 남았으면 스스로 깨우지 않게 쉼
    bool hasOutsideWork(std::size_t ready, std::size_t postedByLoop) {
        return ready > postedByLoop;
    }

    // OS가 메인 스레드를 자기 루프에 가둔 동안(창 끌기, 크기 조절)에도
    // 메인 스레드에서 도는 주기 타이머
    class TrackingTimer {
       public:
        virtual ~TrackingTimer() = default;
        // 메인 스레드. tick은 정상 이벤트 처리 밖의 OS 루프 안에서만 불림
        virtual void start(
            std::chrono::nanoseconds interval,
            std::function<void()> tick
        ) = 0;
    };

    struct Backends {
        std::unique_ptr<menu::Backend> menu;
        std::unique_ptr<notify::Backend> notify;
        std::unique_ptr<globalshortcut::Backend> shortcuts;
        // 비면 SDL 구현
        std::unique_ptr<luau::object::DialogBackend> dialogs;
        // SDL 구현이 부모 창을 닫을 때 씀. 비면 창을 숨기고 기다림
        std::unique_ptr<DialogDismisser> dialogDismisser;
        // 비면 OS가 메인 스레드를 가둔 동안 갱신이 멈춤
        std::unique_ptr<TrackingTimer> trackingTimer;
    };
}

class app::app {
   private:
    bool quit = false;
    static void beforeRender(app& obj);
    static void afterRender(app& obj);

    // 모든 창보다 먼저 만들고 나중에 해제
    struct Video {
        Video() { Window::initVideo(); }
        ~Video() { Window::quitVideo(); }
    } video;

    // 실패해도 게임패드 없이 계속. gamepadImpl보다 나중에 해제
    struct GamepadSystem {
        GamepadSystem() {
            if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
                Logger::Log(
                    std::string("gamepad init failed: ") + SDL_GetError(),
                    "Warn"
                );
        }
        ~GamepadSystem() { SDL_QuitSubSystem(SDL_INIT_GAMEPAD); }
    } gamepadSystem;

    graphic::app renderer;
    input::handler inputHandler;

    int defaultFpsLimit = 60;

    // F3, 메뉴 항목, 기록, debug.breakpoint()를 모두 막음
    const bool profilerAllowed = profiler::allowed(
        project::isDebugBuild,
        std::getenv("VKLR_PROFILER"),
        Config::getInstance().Get<bool>("profiler", false)
    );
    // renderer보다 먼저 해제
    std::unique_ptr<ProfilerWindow> profilerWindow;
    void toggleProfiler();
    void openProfiler();
    // 앱이 정지해 있으면 재개: 정지를 풀 창이 없어짐
    void closeProfiler();
    void drawProfiler();

    profiler::Pause pause;
    // 중단점을 부른 프레임. 기록 중이 아니었으면 비어 있음
    std::optional<std::uint64_t> breakFrame;
    // 프로파일러 보기 고정과 함께 바꿈
    void setPaused(bool paused);
    void requestBreakpoint();
    // 프레임 간격과 예약 작업에서 정지한 시간을 뺌
    void shiftClocks(std::chrono::steady_clock::duration by);
    // 루프 바퀴나 pump의 프레임 경계
    void finishTick();

    bool everHadWindow = false;

    // entries보다 오래 살아야 함
    std::unique_ptr<menu::Backend> menus;
    // luaState보다 오래 살아야 함
    std::unique_ptr<luau::object::DialogBackend> dialogs;
    // dialogs가 SDL 구현일 때만
    SdlDialogBackend* sdlDialogs = nullptr;
    luau::service::Lazy<luau::service::DialogService> dialogService{[this] {
        return std::make_unique<luau::service::DialogService>(dialogs.get());
    }};

    // 창은 전부 스크립트가 만듦. 닫힌 창의 객체는 State가 끝날 때까지 남김:
    // 스크립트가 핸들을 쥐고 있음. luaState보다 먼저 선언 (종료 훅)
    struct Entry {
        std::unique_ptr<Window> window;
        graphic::app::TargetId target;
        FrameDriver frames;
        LuauWindowImpl impl;
        luau::object::WindowObject object;
        SDL_WindowID id;
        // 타이머 스레드의 drawOverlay가 읽음
        std::atomic<bool> closing{false};
        // 그리기를 멈췄고 대화상자가 돌아오길 기다리는 중
        bool detached = false;
        std::chrono::steady_clock::time_point lastRender =
            std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point fpsStart = lastRender;
        int fpsFrames = 0;

        Entry(
            app& owner,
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
    std::list<Entry> entries;
    // 크기 변경 감시자(OS 스레드)가 읽음
    std::mutex entriesMutex;

    // luaState보다 먼저 선언: 트레이와 알림 객체가 State보다 오래 살아야 함
    DesktopServices desktop;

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

    SDL_Window* sdlWindowOf(luau::object::WindowObject* object);
    luau::object::WindowObject& createWindow(
        const luau::object::WindowObject::Spec& spec
    );
    void reapClosed();
    bool hasClosingWindow();
    void onMenuClick(SDL_WindowID window, int tag, std::uintptr_t generation);
    void onMenuSignal(const SDL_Event& event);
    bool drawEntry(Entry& entry);
    void drawOverlay(Entry& entry);
    std::chrono::nanoseconds untilNextDraw();
    void waitForWork();
    bool pollEvent(SDL_Event& e);
    void drainTasks();
    void stepFrame();
    void renderFrames();
    void pumpFrame();
    template <typename F>
    void postFromLoop(F&& notify);

    // 마지막 drain 뒤 루프 자신의 이벤트가 게시한 작업 수. 메인 스레드 전용
    std::size_t postedByLoop = 0;

    // 메인 스레드 전용. 이벤트를 기다리는 동안만 true: Lua 실행 중이나
    // 그 안의 모달 루프에서 타이머가 발화해도 건너뜀
    bool pumpAllowed = false;
    // pumpFrame이 끊고 pollEvent가 돌아온 뒤 다시 엶: OS 루프에 갇힌
    // 시간은 대기라 CPU 구간에서 뺌
    std::optional<profiler::Scope> eventsScope;
    bool eventsCut = false;
    std::unique_ptr<TrackingTimer> trackingTimer;
    FrameDriver* frameDriverOf(SDL_WindowID id);
    bool hasLiveWindow();
    void requestCloseAll(bool force = false);
    void forceCloseAll() { requestCloseAll(true); }

    bool quitRequested = false;
    LuauEngineImpl engineImpl{[this] { quitRequested = true; }};
    // 서비스는 처음 허용된 GetService에서 만듦. 없으면 알림을 건너뜀
    LuauGamepadImpl gamepadImpl;
    luau::service::Lazy<luau::object::GamepadObject> gamepadService{[this] {
        return std::make_unique<luau::object::GamepadObject>(gamepadImpl);
    }};
    // shortcutImpl보다 오래 살아야 함
    std::unique_ptr<globalshortcut::Backend> shortcutBackend;
    LuauGlobalShortcutImpl shortcutImpl{*shortcutBackend, os::os == os::macOS};
    luau::service::Lazy<luau::object::GlobalShortcutObject> shortcutService{
        [this] {
            return std::make_unique<luau::object::GlobalShortcutObject>(
                shortcutImpl
            );
        }
    };
    LuauClipboardImpl clipboardImpl;
    luau::service::Lazy<luau::object::ClipboardObject> clipboardService{[this] {
        return std::make_unique<luau::object::ClipboardObject>(clipboardImpl);
    }};
    LuauAudioImpl audioImpl;
    luau::service::Lazy<luau::object::AudioObject> audioService{[this] {
        return std::make_unique<luau::object::AudioObject>(audioImpl);
    }};
    // 보이스가 멈출 때마다 메인 스레드 작업을 하나만 올림
    std::atomic<bool> audioWakeQueued{false};
    void notifyAudioEnded() {
        if (audioWakeQueued.exchange(true))
            return;
        luau::TaskScheduler::getInstance().post(
            [this] {
                audioWakeQueued = false;
                if (auto* a = audioService.find())
                    a->poll();
            },
            &audioImpl
        );
    }
    // OpenAL이 이벤트를 버려도 Ended가 늦을 뿐 사라지지 않게: 재생 중에만
    // 느리게 확인. 재생 중인 보이스가 없으면 아무것도 예약하지 않음
    static constexpr std::chrono::milliseconds kAudioSweepInterval{500};
    bool audioSweepArmed = false;
    void armAudioSweep() {
        if (audioSweepArmed || !audioBusy())
            return;
        audioSweepArmed = true;
        luau::TaskScheduler::getInstance().postDelayed(
            kAudioSweepInterval,
            [this] {
                audioSweepArmed = false;
                if (auto* a = audioService.find())
                    a->poll();
            },
            &audioImpl
        );
    }
    bool audioBusy() const {
        auto* a = audioService.find();
        return a && a->busy();
    }
    LuauPowerImpl powerImpl;
    luau::service::Lazy<luau::object::PowerObject> powerService{[this] {
        return std::make_unique<luau::object::PowerObject>(powerImpl);
    }};
    std::chrono::steady_clock::time_point lastPowerPoll =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point lastTick =
        std::chrono::steady_clock::now();

    static constexpr auto kResumeLimit = std::chrono::seconds(5);
    static bool askToKeepRunning(std::chrono::milliseconds ran);
    // luaState보다 오래 살아야 함
    luau::Host luaHost;
    // scripts 먼저, luaState 나중에 해제
    luau::State luaState{luau::kDefaultCapabilities};
    std::vector<luau::Environment> scripts;

   public:
    explicit app(const content::Manifest& manifest, Backends backends = {})
        : menus(
              backends.menu ? std::move(backends.menu)
                            : std::make_unique<menu::NullBackend>()
          ),
          dialogs(std::move(backends.dialogs)),
          shortcutBackend(
              backends.shortcuts
                  ? std::move(backends.shortcuts)
                  : std::make_unique<globalshortcut::NullBackend>()
          ),
          desktop(std::move(backends.notify)),
          trackingTimer(std::move(backends.trackingTimer)) {
        if (!dialogs) {
            auto sdl = std::make_unique<SdlDialogBackend>(
                [this](auto* object) { return sdlWindowOf(object); },
                std::move(backends.dialogDismisser)
            );
            sdlDialogs = sdl.get();
            dialogs = std::move(sdl);
        }

        if (profilerAllowed) {
            menus->addProfilerItem();
            engineImpl.onBreakpoint = [this] { requestBreakpoint(); };
        }
        menus->setTextMeasure([this](std::string_view text, float size) {
            return renderer.measureText(text, size).x;
        });
        engineImpl.setAboutMenu = [this](const std::optional<std::string>& t) {
            if (t)
                menu::requireValidTitle(*t);
            return menus->setAboutItem(t);
        };

        SDL_AddEventWatch(resizingEventWatcher, this);

        luaHost.keepRunning = askToKeepRunning;
        luau::limitResumeTime(*luaState, luaHost, kResumeLimit);
        luau::global::registerDefaultFunctions(*luaState);
        const content::Hidden hidden =
            content::hiddenInContent(content::root());
        luau::library::FsRoots fsRoots{
            content::root(), content::dataDir(manifest), hidden.fromApp
        };
        if (manifest.id)
            fsRoots.claimData = [id = *manifest.id, root = content::root()] {
                using Refused = luau::library::FsRoots::Refused;
                auto refused = content::claimData(id, root);
                return refused ? std::optional(
                                     Refused{refused->message, refused->detail}
                                 )
                               : std::nullopt;
            };
        luau::library::setFsRoots(std::move(fsRoots));
        luau::library::registerDefaultLibraries(*luaState);
        luau::object::engine(*luaState).setBackend(&engineImpl);
        luau::object::registerDefaultObjects(*luaState);
        auto* L = *luaState;
        luau::object::addService(L, "Gamepad", gamepadService.factory());
        luau::object::addService(
            L, "GlobalShortcut", shortcutService.factory()
        );
        luau::object::addService(L, "Clipboard", clipboardService.factory());
        luau::object::addService(L, "Audio", audioService.factory());
        audioImpl.setEndedNotifier([this] { notifyAudioEnded(); });
        luau::object::addService(L, "Power", powerService.factory());
        luau::object::addService(L, "Dialog", dialogService.factory());
        desktop.install(*luaState);

        luau::object::registerInstanceLibrary(*luaState);
        luau::object::WindowObject::setFactory(
            [this](const auto& spec) -> auto& { return createWindow(spec); }
        );
        luau::sandbox(luaState);

        scripts.reserve(1);
        luau::Environment& script = scripts.emplace_back(luaState);
        luau::sandbox(script);

        std::vector<std::string> unknown;
        script.envData->capabilities =
            luau::kDefaultCapabilities |
            luau::capabilitiesFromNames(manifest.permissions, unknown);
        for (const std::string& name : unknown)
            Logger::Log(
                std::format(
                    "app.json: unknown permission \"{}\" ignored", name
                ),
                "Warn"
            );

        try {
            VFS vfs(content::root(), hidden.fromVfs);

            const std::optional<std::string> resolvedMain =
                vfs.resolve(manifest.main);
            if (!resolvedMain)
                throw std::runtime_error(
                    std::format(
                        "app.json: cannot resolve main \"{}\" inside {}",
                        manifest.main,
                        content::root().string()
                    )
                );
            const std::string& mainPath = *resolvedMain;
            vfs.moveTo(
                std::filesystem::path(mainPath).parent_path().generic_string()
            );
            script.envData->vfs = std::make_shared<VFS>(vfs);

            auto source = vfs.readFile(mainPath);
            if (!source)
                throw std::runtime_error("cannot read " + mainPath);

            luau::run::runLuau(*script, *source, "@" + mainPath.substr(1));
        } catch (const std::exception& e) {
            Logger::Log(e.what(), "Error");
        }

        // 120fps 창의 간격보다 촘촘하게
        constexpr auto kPumpInterval = std::chrono::milliseconds(4);
        if (trackingTimer)
            trackingTimer->start(kPumpInterval, [this] { pumpFrame(); });
    };

    ~app() {
        trackingTimer.reset();

        // 콜백이 더 불리지 않게 한 뒤 올려 둔 작업을 지움
        audioImpl.close();
        luau::TaskScheduler::getInstance().cancelOwner(&audioImpl);

        for (Entry& s : entries)
            s.frames.stop();

        luau::object::WindowObject::setFactory({});

        for (Entry& s : entries)
            if (s.window && !s.detached)
                renderer.removeTarget(s.target);

        SDL_RemoveEventWatch(resizingEventWatcher, this);
    }

    app(const app&) = delete;
    app& operator=(const app&) = delete;

    static bool resizingEventWatcher(void* userdata, SDL_Event* e);

    void run();
};

// 대화상자를 띄우지 못하면 중단
bool app::app::askToKeepRunning(std::chrono::milliseconds ran) {
    constexpr int kWait = 0;
    constexpr int kStop = 1;
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT |
             SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT,
         kWait,
         "Wait"},
        {0, kStop, "Stop script"},
    };

    const std::string message = std::format(
        "A script has been running for {} seconds without yielding. "
        "It may be stuck in an infinite loop.",
        std::chrono::duration_cast<std::chrono::seconds>(ran).count()
    );
    const SDL_MessageBoxData box{
        SDL_MESSAGEBOX_WARNING,
        nullptr,
        "Script not responding",
        message.c_str(),
        static_cast<int>(std::size(buttons)),
        buttons,
        nullptr
    };

    int chosen = kStop;
    if (!SDL_ShowMessageBox(&box, &chosen)) {
        Logger::Log(
            std::string("cannot ask about a stuck script: ") + SDL_GetError(),
            "Warn"
        );
        return false;
    }
    return chosen == kWait;
}

luau::object::WindowObject& app::app::createWindow(
    const luau::object::WindowObject::Spec& spec
) {
    auto win = std::make_unique<Window>(spec.width, spec.height, spec.visible);
    win->setTitle(spec.title);

    graphic::app::TargetId target = renderer.addTarget(*win);

    std::scoped_lock lock(entriesMutex);
    Entry& s = entries.emplace_back(
        *this, std::move(win), target, inputHandler, *menus
    );
    s.frames.setFpsLimit(defaultFpsLimit);
    s.frames.start();
    s.object.setOnClose([&s] { s.closing = true; });
    everHadWindow = true;

    return s.object;
}

SDL_Window* app::app::sdlWindowOf(luau::object::WindowObject* object) {
    std::scoped_lock lock(entriesMutex);
    for (Entry& s : entries)
        if (&s.object == object && s.window && !s.closing)
            return *s.window;
    return nullptr;
}

void app::app::onMenuClick(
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

void app::app::onMenuSignal(const SDL_Event& event) {
    const SDL_UserEvent& e = event.user;
    switch (menu::signalOf(event)) {
        case menu::Signal::AboutClick:
            luau::object::engine(*luaState).notifyAboutMenuClicked();
            return;
        case menu::Signal::ProfilerClick:
            toggleProfiler();
            return;
        case menu::Signal::ContextClick: {
            LuauWindowImpl* impl = nullptr;
            luau::object::WindowObject* obj = nullptr;
            {
                std::scoped_lock lock(entriesMutex);
                for (Entry& s : entries)
                    if (s.window && !s.closing && s.id == e.windowID) {
                        impl = &s.impl;
                        obj = &s.object;
                    }
            }
            if (!impl)
                return;
            if (auto click =
                    impl->onContextMenuClick(e.code, menu::generationOf(event)))
                obj->notifyContextMenuClicked(click->id, click->checked);
            return;
        }
        case menu::Signal::ContextClosed:
            dispatch(e.windowID, [](Window&, auto& obj) {
                obj.notifyContextMenuClosed();
            });
            return;
        case menu::Signal::Click:
            onMenuClick(e.windowID, e.code, menu::generationOf(event));
            return;
    }
}

// 창마다 UI 트리, FPS 글자, 직접 그리는 메뉴를 한 목록으로 쌓아 그림.
// 논리 좌표를 swapchain 픽셀로 바꿈. 메뉴가 덮는 만큼 FPS 글자를 내림
void app::app::drawOverlay(Entry& entry) {
    std::vector<menu::DrawCommand> commands;
    const std::string fpsText =
        std::format("vkLuauRunner\nFPS: {}", entry.frames.getFps());

    std::scoped_lock lock(entriesMutex);
    {
        if (!entry.window || entry.closing)
            return;

        float density = entry.window->cachedDensity();
        float inset = menus->topInset(*entry.window);
        auto [width, height] = entry.window->cachedSize();

        commands.clear();
        menus->collectDraw(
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
void app::app::reapClosed() {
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
        if (sdlDialogs && !sdlDialogs->release(*s.window))
            continue;

        std::scoped_lock lock(entriesMutex);
        s.window.reset();
    }
}

bool app::app::hasClosingWindow() {
    return std::ranges::any_of(entries, [](const Entry& s) {
        return s.window && s.closing;
    });
}

bool app::app::hasLiveWindow() {
    std::scoped_lock lock(entriesMutex);

    return std::ranges::any_of(entries, [](const Entry& s) {
        return s.window != nullptr;
    });
}

// requestClose가 스크립트를 부를 수 있어서 락 밖에서 호출
void app::app::requestCloseAll(bool force) {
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

bool app::app::drawEntry(Entry& entry) {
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

    return renderer.drawFrame(entry.target);
}

FrameDriver* app::app::frameDriverOf(SDL_WindowID id) {
    std::scoped_lock lock(entriesMutex);
    for (Entry& s : entries)
        if (s.window && !s.closing && s.id == id)
            return &s.frames;
    return nullptr;
}

std::chrono::nanoseconds app::app::untilNextDraw() {
    std::chrono::nanoseconds wait = pause.paused() ? kPausedMaxIdle : kMaxIdle;
    if (profilerWindow)
        wait = std::min(wait, profilerWindow->untilNextDraw());
    for (Entry& s : entries)
        if (s.window && !s.closing && s.frames.getFpsLimit() != 0)
            wait = std::min(wait, s.frames.untilNextFrame());
    return wait;
}

// 다른 스레드의 post는 wakeEventType 이벤트로 깨움
// 정지 중에는 쌓인 작업과 예약 작업을 보지 않음: 깨어나도 그리기만
void app::app::waitForWork() {
    luau::TaskScheduler& tasks = luau::TaskScheduler::getInstance();
    if (pause.paused() ? pause.stepPending()
                       : hasOutsideWork(tasks.readyCount(), postedByLoop))
        return;

    std::chrono::nanoseconds wait = untilNextDraw();
    auto due = pause.paused() ? std::nullopt : tasks.nextDue();
    if (due) {
        auto left = *due - std::chrono::steady_clock::now();
        wait = std::min<std::chrono::nanoseconds>(wait, left);
    }
    if (wait <= std::chrono::nanoseconds::zero())
        return;

    auto ms = std::chrono::ceil<std::chrono::milliseconds>(wait).count();
    pumpAllowed = true;
    SDL_WaitEventTimeout(nullptr, static_cast<Sint32>(ms));
    pumpAllowed = false;
}

// OS가 이 호출 안에서 메인 스레드를 가둘 수 있음
bool app::app::pollEvent(SDL_Event& e) {
    pumpAllowed = true;
    bool got = SDL_PollEvent(&e);
    pumpAllowed = false;
    if (eventsCut) {
        eventsCut = false;
        eventsScope.emplace("Events");
    }
    return got;
}

void app::app::drainTasks() {
    profiler::Scope scope("Tasks");
    postedByLoop = 0;
    luau::TaskScheduler& tasks = luau::TaskScheduler::getInstance();
    tasks.drain();
    // 스텝은 워커 메시지의 Event 핸들러까지 같은 스텝에 닿게 한 번 더
    if (pause.stepping() && tasks.hasReady())
        tasks.drain();
}

// 다른 스레드가 이 사이 post해도 waker의 SDL 이벤트가 대기를 깨움
template <typename F>
void app::app::postFromLoop(F&& notify) {
    luau::TaskScheduler& tasks = luau::TaskScheduler::getInstance();
    std::size_t before = tasks.readyCount();
    notify();
    std::size_t after = tasks.readyCount();
    if (after > before)
        postedByLoop += after - before;
}

void app::app::stepFrame() {
    auto tick = std::chrono::steady_clock::now();
    engineImpl.lastDelta =
        std::chrono::duration<double>(tick - lastTick).count();
    lastTick = tick;

    profiler::Scope frame("Frame (Lua)");
    postFromLoop([&] {
        luau::object::engine(*luaState).notifyFrame(engineImpl.lastDelta);
    });
}

// 정지 중에는 Lua 이벤트 없이 그림: 서 있는 Lua 큐에 쌓이지 않게
void app::app::renderFrames() {
    // 끝나지 않는 정지 프레임에 구간이 쌓이지 않게
    std::optional<profiler::Ignore> pausedDraw;
    if (!pause.running())
        pausedDraw.emplace();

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
        bool presented = s.frames.draw();
        drew = true;
        if (presented && lua)
            postFromLoop([&] { s.object.notifyRender(dt); });
    }

    // 그리지 않는 동안에도 한 프레임이 끝없이 커지지 않게
    constexpr std::int64_t kMaxFrameNs = 250'000'000;
    profiler::Recorder& rec = profiler::recorder();
    if (pause.running() && rec.enabled() &&
        (drew || pause.stepping() ||
         profiler::nowNs() - rec.currentStartNs() > kMaxFrameNs))
        rec.endFrame();
    finishTick();
    drawProfiler();
}

// 이벤트 폴링과 창 정리는 정상 루프로 미룸. Lua 핸들러는 drain에서 실행
void app::app::pumpFrame() {
    if (!pumpAllowed)
        return;
    pumpAllowed = false;

    if (eventsScope) {
        eventsScope.reset();
        eventsCut = true;
    }
    try {
        auto sinceTick = std::chrono::steady_clock::now() - lastTick;
        if (trackingStepDue(untilNextDraw(), sinceTick)) {
            // 스텝은 정상 루프 한 바퀴로만
            if (pause.stepping()) {
                drawProfiler();
            } else {
                if (pause.running()) {
                    drainTasks();
                    stepFrame();
                }
                renderFrames();
            }
        }
        for (Entry& s : entries)
            if (s.window)
                s.frames.markLoopTick();
    } catch (const std::exception& ex) {
        Logger::Log(ex.what(), "Error");
    } catch (...) {
        Logger::Log("unknown exception while pumping frame", "Error");
    }
    pumpAllowed = true;
}

void app::app::toggleProfiler() {
    if (profilerWindow)
        closeProfiler();
    else
        openProfiler();
}

void app::app::openProfiler() {
    if (profilerWindow || !profilerAllowed)
        return;
    try {
        profilerWindow = std::make_unique<ProfilerWindow>(
            renderer,
            ProfilerWindow::Controls{
                .reason = [this] { return pause.reason(); },
                .setPaused = [this](bool paused) { setPaused(paused); },
                .step = [this] { pause.requestStep(); },
            }
        );
    } catch (const std::exception& e) {
        Logger::Log(std::format("cannot open profiler: {}", e.what()), "Error");
    }
}

void app::app::closeProfiler() {
    setPaused(false);
    profilerWindow.reset();
}

// 프로파일러 실패로 앱을 끝내지 않음
void app::app::drawProfiler() {
    if (!profilerWindow)
        return;
    try {
        profilerWindow->drawIfDue();
    } catch (const std::exception& e) {
        Logger::Log(std::format("profiler closed: {}", e.what()), "Error");
        closeProfiler();
    }
}

void app::app::setPaused(bool paused) {
    auto now = std::chrono::steady_clock::now();
    profiler::Recorder& rec = profiler::recorder();
    if (paused) {
        pause.pause(profiler::PauseReason::User, now);
        profiler::pauseGate().setPaused(true);
        rec.setPaused(true);
    } else if (pause.paused()) {
        shiftClocks(pause.resume(now));
        profiler::pauseGate().setPaused(false);
        breakFrame.reset();
        rec.setPaused(false);
        rec.restartFrame();
    }
    if (profilerWindow)
        profilerWindow->redrawSoon();
}

void app::app::requestBreakpoint() {
    if (!pause.running())
        return;
    pause.requestBreak();
    profiler::Recorder& rec = profiler::recorder();
    if (rec.enabled() && !breakFrame)
        breakFrame = rec.currentFrame();
}

void app::app::shiftClocks(std::chrono::steady_clock::duration by) {
    lastTick += by;
    for (Entry& s : entries)
        s.lastRender += by;
    luau::TaskScheduler::getInstance().shiftTimers(by);
    profiler::pauseGate().addShift(by);
}

void app::app::finishTick() {
    bool stepped = pause.stepping();
    if (stepped)
        profiler::pauseGate().endStep();
    if (!pause.endTick(std::chrono::steady_clock::now())) {
        if (stepped)
            profiler::recorder().refreeze();
        return;
    }

    profiler::Recorder& rec = profiler::recorder();
    if (breakFrame && rec.currentFrame() == *breakFrame)
        rec.endFrame();
    openProfiler();
    if (!profilerWindow) {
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
    profilerWindow->redrawSoon();
}

void app::app::beforeRender(app& obj) {
    // TODO: impl
}

void app::app::afterRender(app& obj) {
    // TODO: impl
}

bool app::app::resizingEventWatcher(void* userdata, SDL_Event* e) {
    auto* self = static_cast<class app::app*>(userdata);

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
                if (FrameDriver* f = self->frameDriverOf(e->window.windowID))
                    f->drawNow();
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

namespace {
    Uint32 wakeEventType() {
        static const Uint32 type = SDL_RegisterEvents(1);
        return type;
    }

    // 큐에 깨우기 이벤트가 하나만 있도록
    std::atomic<bool> wakePending{false};

    // 메인 스레드의 post는 건너뜀: 다음 반복에서 어차피 처리
    void installWaker() {
        luau::TaskScheduler::getInstance().setWaker(
            [main = std::this_thread::get_id()] {
                if (std::this_thread::get_id() == main ||
                    wakePending.exchange(true))
                    return;
                SDL_Event e{};
                e.type = wakeEventType();
                if (!SDL_PushEvent(&e))
                    wakePending = false;
            }
        );
    }
}

void app::app::run() {
    SDL_Event e;
    installWaker();

    while (!quit) {
        beforeRender(*this);

        if (auto paused = pause.beginTick(std::chrono::steady_clock::now())) {
            shiftClocks(*paused);
            profiler::recorder().restartFrame();
            // 워커가 한 바퀴 돌고 메인 drain이 그 메시지를 받음
            profiler::pauseGate().beginStep();
            profiler::pauseGate().awaitStep(profiler::PauseGate::kStepWait);
        }

        if (pause.running())
            drainTasks();

        // 직전 프레임의 눌림과 뗌 표시를 지우고 이번 이벤트를 모음. 정지
        // 중에는 재개 뒤 Lua가 보도록 쌓아 둠
        if (pause.running())
            inputHandler.beginFrame();
        eventsScope.emplace("Events");
        while (pollEvent(e)) {
            if (e.type == wakeEventType()) {
                wakePending = false;
                continue;
            }

            // 직접 그리는 메뉴가 쓴 입력은 스크립트와 입력 상태에 알리지 않음
            if (menus->handleEvent(e))
                continue;

            // 엔진 단축키: 스크립트에 전달하지 않음
            if (profilerAllowed &&
                (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) &&
                e.key.key == SDLK_F3) {
                if (e.key.down && !e.key.repeat)
                    toggleProfiler();
                continue;
            }
            if (profilerWindow && profilerWindow->handleEvent(e)) {
                if (profilerWindow->wantsClose())
                    closeProfiler();
                continue;
            }

            // 닫기 처리기가 Lua를 부름: 정지한 채 막지 않음
            if (e.type == SDL_EVENT_QUIT ||
                e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                setPaused(false);

            inputHandler.process(e);
            // 상한을 넘은 이동도 호버는 갱신: 호버 신호는 바뀔 때만
            bool toLua = !isContinuousInput(e) || pause.admitContinuousInput();
            if (!toLua && e.type != SDL_EVENT_MOUSE_MOTION)
                continue;

            switch (e.type) {
                // SDL 자동 종료 대신 직접 처리 (BindOnClose 취소용)
                case SDL_EVENT_QUIT:
                    if (hasLiveWindow())
                        requestCloseAll();
                    else
                        quit = true;
                    break;
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    dispatch(e.window.windowID, [](Window&, auto& obj) {
                        obj.requestClose();
                    });
                    break;
                case SDL_EVENT_WINDOW_RESIZED:
                    dispatch(e.window.windowID, [&](Window& win, auto& obj) {
                        win.setFinalSize(e.window.data1, e.window.data2);
                        obj.notifyResized(e.window.data1, e.window.data2);
                    });
                    break;
                case SDL_EVENT_WINDOW_MOVED:
                    dispatch(e.window.windowID, [&](Window&, auto& obj) {
                        obj.notifyMoved(e.window.data1, e.window.data2);
                    });
                    break;
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                    dispatch(e.window.windowID, [&](Window& win, auto& obj) {
                        menus->windowActivated(win);
                        obj.notifyFocusChanged(true);
                    });
                    break;
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    dispatch(e.window.windowID, [](Window&, auto& obj) {
                        obj.notifyFocusChanged(false);
                    });
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    dispatch(e.window.windowID, [&](Window& win, auto&) {
                        win.setPixelSize(e.window.data1, e.window.data2);
                    });
                    break;
                case SDL_EVENT_WINDOW_MINIMIZED:
                case SDL_EVENT_WINDOW_MAXIMIZED:
                case SDL_EVENT_WINDOW_RESTORED:
                case SDL_EVENT_WINDOW_SHOWN:
                case SDL_EVENT_WINDOW_HIDDEN:
                case SDL_EVENT_WINDOW_OCCLUDED:
                case SDL_EVENT_WINDOW_EXPOSED:
                    dispatch(e.window.windowID, [](Window& win, auto&) {
                        win.syncMinimizedFlag();
                    });
                    break;
                case SDL_EVENT_KEY_DOWN:
                case SDL_EVENT_KEY_UP: {
                    input::keyboard key = input::fromScancode(e.key.scancode);
                    std::string mods = input::modifierNames(e.key.mod);
                    dispatch(e.key.windowID, [&](Window&, auto& obj) {
                        if (e.key.down)
                            obj.notifyKeyDown(key, e.key.repeat, mods);
                        else
                            obj.notifyKeyUp(key, mods);
                    });
                    break;
                }
                case SDL_EVENT_TEXT_INPUT:
                    dispatch(e.text.windowID, [&](Window&, auto& obj) {
                        obj.notifyTextInput(e.text.text);
                    });
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    dispatch(e.motion.windowID, [&](Window&, auto& obj) {
                        if (toLua)
                            obj.notifyMouseMoved(
                                e.motion.x,
                                e.motion.y,
                                e.motion.xrel,
                                e.motion.yrel
                            );
                        guiBridge::routePointer(e, obj);
                    });
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_UP: {
                    auto button = input::mouseButtonFromSDL(e.button.button);
                    if (!button)
                        break;
                    dispatch(e.button.windowID, [&](Window&, auto& obj) {
                        if (e.button.down)
                            obj.notifyMouseDown(
                                *button, e.button.x, e.button.y
                            );
                        else
                            obj.notifyMouseUp(*button, e.button.x, e.button.y);
                        guiBridge::routePointer(e, obj);
                    });
                    break;
                }
                case SDL_EVENT_MOUSE_WHEEL: {
                    // 방향이 뒤집힌 장치(자연 스크롤)도 SDL이 보정한 값
                    float dx = e.wheel.x;
                    float dy = e.wheel.y;
                    dispatch(e.wheel.windowID, [&](Window&, auto& obj) {
                        obj.notifyMouseWheel(dx, dy);
                    });
                    break;
                }
                case SDL_EVENT_WINDOW_MOUSE_ENTER:
                    dispatch(e.window.windowID, [](Window&, auto& obj) {
                        obj.notifyMouseEntered();
                    });
                    break;
                case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                    dispatch(e.window.windowID, [&](Window&, auto& obj) {
                        obj.notifyMouseLeft();
                        guiBridge::routePointer(e, obj);
                    });
                    break;
                case SDL_EVENT_SYSTEM_THEME_CHANGED:
                    luau::object::engine(*luaState).notifyThemeChanged(
                        engineImpl.theme()
                    );
                    break;
                case SDL_EVENT_DROP_FILE:
                    if (e.drop.data)
                        dispatch(e.drop.windowID, [&](Window&, auto& obj) {
                            obj.notifyFileDropped(
                                e.drop.data, e.drop.x, e.drop.y
                            );
                        });
                    break;
                case SDL_EVENT_GAMEPAD_ADDED:
                case SDL_EVENT_GAMEPAD_REMOVED:
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                case SDL_EVENT_GAMEPAD_BUTTON_UP:
                case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                    gamepadImpl.process(e, gamepadService.find());
                    break;
                // 게임패드와 함께 오는 조이스틱 이벤트, 쓰지 않는 게임패드
                // 이벤트
                case SDL_EVENT_JOYSTICK_AXIS_MOTION:
                case SDL_EVENT_JOYSTICK_BALL_MOTION:
                case SDL_EVENT_JOYSTICK_HAT_MOTION:
                case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
                case SDL_EVENT_JOYSTICK_BUTTON_UP:
                case SDL_EVENT_JOYSTICK_ADDED:
                case SDL_EVENT_JOYSTICK_REMOVED:
                case SDL_EVENT_JOYSTICK_BATTERY_UPDATED:
                case SDL_EVENT_JOYSTICK_UPDATE_COMPLETE:
                case SDL_EVENT_GAMEPAD_REMAPPED:
                case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
                case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
                case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
                case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
                case SDL_EVENT_GAMEPAD_UPDATE_COMPLETE:
                case SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED:
                case SDL_EVENT_PEN_PROXIMITY_IN:
                case SDL_EVENT_PEN_PROXIMITY_OUT:
                case SDL_EVENT_PEN_AXIS:
                case SDL_EVENT_PEN_BUTTON_DOWN:
                case SDL_EVENT_PEN_BUTTON_UP:
                    break;
                case SDL_EVENT_FINGER_DOWN:
                case SDL_EVENT_FINGER_MOTION:
                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED:
                case SDL_EVENT_PEN_DOWN:
                case SDL_EVENT_PEN_UP:
                case SDL_EVENT_PEN_MOTION:
                    dispatch(pointer::windowOf(e), [&](Window& win, auto& obj) {
                        pointer::route(e, win.size(), inputHandler, obj);
                    });
                    break;
                case SDL_EVENT_CLIPBOARD_UPDATE:
                    if (auto* c = clipboardService.find())
                        c->notifyChanged();
                    break;
                default:
                    if (e.type == menu::eventType() &&
                        menu::signalOf(e) != menu::Signal::Click) {
                        onMenuSignal(e);
                        break;
                    }
                    if (e.type == menu::eventType()) {
                        onMenuClick(
                            e.user.windowID, e.user.code, menu::generationOf(e)
                        );
                        break;
                    }
                    if (e.type == globalshortcut::eventType()) {
                        auto* s = shortcutService.find();
                        auto a = shortcutImpl.acceleratorFor(e.user.code);
                        if (s && a)
                            s->notifyTriggered(*a);
                        break;
                    }
                    if (e.type == power::eventType()) {
                        if (auto* p = powerService.find()) {
                            if (e.user.code == power::kSuspend)
                                p->notifySuspend();
                            else
                                p->notifyResume();
                        }
                        break;
                    }
                    if (desktop.handleEvent(e))
                        break;
                    Logger::Debugf(
                        "SDL Event didn't handled. event type: {}", e.type
                    );
                    break;
            }
        }

        eventsScope.reset();

        auto tick = std::chrono::steady_clock::now();
        if (tick - lastPowerPoll >= luau::object::kPowerPollInterval) {
            lastPowerPoll = tick;
            if (auto* p = powerService.find())
                p->poll();
        }
        if (pause.running())
            stepFrame();

        if (quitRequested) {
            forceCloseAll();
            quit = true;
        }

        reapClosed();
        armAudioSweep();

        if (hasLiveWindow())
            everHadWindow = true;
        else if (
            shouldExit(
                false,
                everHadWindow,
                luau::TaskScheduler::getInstance().hasPending() || audioBusy()
            )
        )
            quit = true;

        renderFrames();

        afterRender(*this);

        for (Entry& s : entries)
            if (s.window)
                s.frames.markLoopTick();
        waitForWork();
    }

    // 창이 다 닫힌 뒤의 대화상자 표시 방지
    if (sdlDialogs)
        luau::TaskScheduler::getInstance().cancelOwner(sdlDialogs);

    // 대화상자를 끝내는 중인 창. 끝낼 수 없는 OS에서도 상한까지만 기다림
    constexpr auto kQuitWait = std::chrono::seconds(5);
    const auto quitDeadline = std::chrono::steady_clock::now() + kQuitWait;
    while (hasClosingWindow() &&
           std::chrono::steady_clock::now() < quitDeadline) {
        SDL_PumpEvents();
        reapClosed();
        if (hasClosingWindow())
            SDL_Delay(10);
    }
    if (hasClosingWindow())
        Logger::Log("file dialog still open at exit", "Warn");

    luau::TaskScheduler::getInstance().setWaker({});
    // 워커가 계속 넣는 작업, 멈춘 마운트의 작업 때문에 무한정 기다리지 않음
    luau::worker::closeWorkers(*luaState);
    constexpr auto kFsWait = std::chrono::seconds(5);
    if (std::size_t abandoned = fsio::shutdown(kFsWait))
        Logger::Log(
            std::format(
                "{} file operations did not finish within {} s and were "
                "abandoned",
                abandoned,
                kFsWait.count()
            ),
            "Warn"
        );
    luau::TaskScheduler::getInstance().drain();
}
