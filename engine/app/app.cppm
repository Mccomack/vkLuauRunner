module;
#include <SDL3/SDL.h>

export module app;
import window;
import vfs;
import content;
import fsio;
import graphic;
import frameDriver;
import exitPolicy;
import loopPolicy;
import luauEngineImpl;
import luauGamepadImpl;
import eventRouter;
import input;
import luau;
import menu;
import globalshortcut;
import notify;
import appServices;
import desktopServices;
import sdlDialogBackend;
import profiler;
import profilerPause;
import profilerControl;
import windowList;
import resumePrompt;

import Config;
import logger;
import projinfo;

import std;

export namespace app {
    class app;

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

    // 렌더러가 창의 Vulkan 표면을 만든 직후 창마다 한 번. 메인 스레드
    class SurfaceHooks {
       public:
        virtual ~SurfaceHooks() = default;
        virtual void configure(SDL_Window*) {}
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
        // 비면 아무것도 안 함
        std::unique_ptr<SurfaceHooks> surface;
    };

    struct Options {
        // F3, 메뉴 항목, 기록, debug.breakpoint()를 모두 막음
        bool profilerAllowed = false;
    };

    // config에 profiler 키가 없으면 false로 써 넣음
    Options optionsFrom(Config& config);
}

class app::app {
   private:
    bool quit = false;
    static void beforeRender(app& obj);
    static void afterRender(app& obj);
    static inline std::atomic<app*> current{nullptr};

    VideoSystem video;
    // services보다 나중에 해제
    GamepadSystem gamepadSystem;

    graphic::app renderer;
    input::handler inputHandler;

    // renderer보다 먼저 해제
    ProfilerControl profilerControl;
    profiler::Pause& pause = profilerControl.pause();

    ExitPolicy exitPolicy;

    luau::TaskScheduler& tasks = luau::TaskScheduler::getInstance();

    // windows보다 오래 살아야 함
    std::unique_ptr<menu::Backend> menus;
    // luaState보다 오래 살아야 함
    AppServices services;
    std::unique_ptr<SurfaceHooks> surfaceHooks;

    // luaState보다 먼저 선언 (종료 훅). menus, renderer보다 먼저 해제
    WindowList windows;

    // luaState보다 먼저 선언: 트레이와 알림 객체가 State보다 오래 살아야 함
    DesktopServices desktop;

    void onMenuSignal(const SDL_Event& event);
    std::chrono::nanoseconds untilNextDraw();
    void waitForWork();
    bool pollEvent(SDL_Event& e);
    void drainTasks();
    void stepFrame();
    void renderFrames(WindowList::FrameCaller caller);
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

    bool quitRequested = false;
    LuauEngineImpl engineImpl;
    std::chrono::steady_clock::time_point lastTick =
        std::chrono::steady_clock::now();

    // luaState보다 오래 살아야 함
    luau::Host luaHost;
    // scripts 먼저, luaState 나중에 해제
    luau::State luaState{luau::kDefaultCapabilities};
    std::vector<luau::Environment> scripts;

   public:
    app(
        const content::Launch& launch,
        const content::Manifest& manifest,
        Options options,
        Backends backends = {}
    )
        : renderer(launch.root),
          profilerControl(
              options.profilerAllowed,
              renderer,
              [this](std::chrono::steady_clock::duration by) {
                  lastTick += by;
                  windows.shiftClocks(by);
                  tasks.shiftTimers(by);
              }
          ),
          menus(
              backends.menu ? std::move(backends.menu)
                            : std::make_unique<menu::NullBackend>()
          ),
          services(
              tasks,
              std::move(backends.dialogs),
              [this](auto* object) { return windows.sdlWindowOf(object); },
              std::move(backends.dialogDismisser),
              std::move(backends.shortcuts)
          ),
          surfaceHooks(
              backends.surface ? std::move(backends.surface)
                               : std::make_unique<SurfaceHooks>()
          ),
          windows(
              renderer,
              inputHandler,
              *menus,
              pause,
              [this] { exitPolicy.windowOpened(); },
              [this](Window& window) {
                  SdlDialogBackend* sdl = services.sdlDialogs();
                  return !sdl || sdl->release(window);
              },
              [this](const std::function<void()>& notify) {
                  postFromLoop(notify);
              },
              [this](Window& window) { surfaceHooks->configure(window); }
          ),
          desktop(std::move(backends.notify)),
          trackingTimer(std::move(backends.trackingTimer)),
          engineImpl(launch.args, [this] { quitRequested = true; }) {
        if (profilerControl.isAllowed()) {
            menus->addProfilerItem();
            engineImpl.onBreakpoint = [this] {
                profilerControl.requestBreakpoint();
            };
        }
        menus->setTextMeasure([this](std::string_view text, float size) {
            return renderer.measureText(text, size).x;
        });
        engineImpl.setAboutMenu = [this](const std::optional<std::string>& t) {
            if (t)
                menu::requireValidTitle(*t);
            return menus->setAboutItem(t);
        };

        SDL_AddEventWatch(WindowList::resizingEventWatcher, &windows);

        luaHost.keepRunning = askToKeepRunning;
        luau::limitResumeTime(*luaState, luaHost, kResumeLimit);
        luau::global::registerDefaultFunctions(*luaState);
        const content::Hidden hidden = content::hiddenInContent(launch.root);
        luau::library::FsRoots fsRoots{
            launch.root, content::dataDir(manifest), hidden.fromApp
        };
        if (manifest.id)
            fsRoots.claimData = [id = *manifest.id, root = launch.root] {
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
        services.install(*luaState);
        desktop.install(*luaState);

        luau::object::registerInstanceLibrary(*luaState);
        luaHost.windowFactory = [this](const auto& spec) -> auto& {
            return windows.createWindow(spec);
        };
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
            VFS vfs(launch.root, hidden.fromVfs);

            const std::optional<std::string> resolvedMain =
                vfs.resolve(manifest.main);
            if (!resolvedMain)
                throw std::runtime_error(
                    std::format(
                        "app.json: cannot resolve main \"{}\" inside {}",
                        manifest.main,
                        launch.root.string()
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

        app* none = nullptr;
        current.compare_exchange_strong(none, this);
    };

    ~app() {
        app* self = this;
        current.compare_exchange_strong(self, nullptr);

        trackingTimer.reset();

        services.closeAudio();

        windows.stopFrames();

        luaHost.windowFactory = {};

        windows.removeTargets();

        SDL_RemoveEventWatch(WindowList::resizingEventWatcher, &windows);
    }

    app(const app&) = delete;
    app& operator=(const app&) = delete;

    // 가장 먼저 만들어진 살아 있는 app. 소유는 호출한 쪽: 생성 전과 소멸 후는
    // std::logic_error. 서비스는 이것 대신 생성자 인자로 받을 것
    static app& getInstance() {
        app* a = current.load();
        if (a == nullptr)
            throw std::logic_error("app::app does not exist");
        return *a;
    }

    void run();
};

app::Options app::optionsFrom(Config& config) {
    return {.profilerAllowed = profiler::allowed(
                project::isDebugBuild,
                std::getenv("VKLR_PROFILER"),
                config.Get<bool>("profiler", false)
            )};
}

void app::app::onMenuSignal(const SDL_Event& event) {
    const SDL_UserEvent& e = event.user;
    switch (menu::signalOf(event)) {
        case menu::Signal::AboutClick:
            luau::object::engine(*luaState).notifyAboutMenuClicked();
            return;
        case menu::Signal::ProfilerClick:
            profilerControl.toggle();
            return;
        case menu::Signal::ContextClick:
            windows.onContextMenuClick(
                e.windowID, e.code, menu::generationOf(event)
            );
            return;
        case menu::Signal::ContextClosed:
            windows.dispatch(e.windowID, [](Window&, auto& obj) {
                obj.notifyContextMenuClosed();
            });
            return;
        case menu::Signal::Click:
            windows.onMenuClick(e.windowID, e.code, menu::generationOf(event));
            return;
    }
}

std::chrono::nanoseconds app::app::untilNextDraw() {
    return windows.untilNextFrame(profilerControl.untilNextDraw());
}

// 다른 스레드의 post는 wakeEventType 이벤트로 깨움
// 정지 중에는 쌓인 작업과 예약 작업을 보지 않음: 깨어나도 그리기만
void app::app::waitForWork() {
    // Frame, Render 핸들러만 남았으면 스스로 깨우지 않게 쉼
    bool hasOutsideWork = tasks.readyCount() > postedByLoop;
    if (pause.paused() ? pause.stepPending() : hasOutsideWork)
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
    std::size_t ran = tasks.drain();
    // 스텝은 워커 메시지의 Event 핸들러까지 같은 스텝에 닿게 한 번 더
    if (pause.stepping() && tasks.hasReady())
        ran += tasks.drain();
    if (ran > 0)
        windows.forgetResizeDraws();
}

// 다른 스레드가 이 사이 post해도 waker의 SDL 이벤트가 대기를 깨움
template <typename F>
void app::app::postFromLoop(F&& notify) {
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

void app::app::renderFrames(WindowList::FrameCaller caller) {
    // 끝나지 않는 정지 프레임에 구간이 쌓이지 않게
    std::optional<profiler::Ignore> pausedDraw;
    if (!pause.running())
        pausedDraw.emplace();

    // 렌더러가 다음 프레임에 복구: 앱 종료 대신 기록만
    bool drew = false;
    try {
        drew = windows.drawFrames(caller);
    } catch (const std::exception& ex) {
        Logger::Log(ex.what(), "Error");
    }
    profilerControl.endTick(drew);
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
                profilerControl.draw();
            } else {
                if (pause.running()) {
                    drainTasks();
                    stepFrame();
                }
                renderFrames(WindowList::FrameCaller::TrackingPump);
            }
        }
        windows.markLoopTick();
    } catch (const std::exception& ex) {
        Logger::Log(ex.what(), "Error");
    } catch (...) {
        Logger::Log("unknown exception while pumping frame", "Error");
    }
    pumpAllowed = true;
}

void app::app::beforeRender(app& obj) {
    // TODO: impl
}

void app::app::afterRender(app& obj) {
    // TODO: impl
}

namespace {
    Uint32 wakeEventType() {
        static const Uint32 type = SDL_RegisterEvents(1);
        return type;
    }

    // 큐에 깨우기 이벤트가 하나만 있도록
    std::atomic<bool> wakePending{false};

    void pushWakeEvent() {
        if (wakePending.exchange(true))
            return;
        SDL_Event e{};
        e.type = wakeEventType();
        if (!SDL_PushEvent(&e))
            wakePending = false;
    }

    // 메인 스레드의 post는 건너뜀: 다음 반복에서 어차피 처리
    void installWaker(luau::TaskScheduler& tasks) {
        tasks.setWaker([main = std::this_thread::get_id()] {
            if (std::this_thread::get_id() != main)
                pushWakeEvent();
        });
    }
}

void app::app::run() {
    SDL_Event e;
    installWaker(tasks);
    renderer.setImageReadyWaker(pushWakeEvent);

    EventRouter router(
        {
            .dispatch = [this](SDL_WindowID id, const WindowVisit& visit) {
                windows.dispatch(id, visit);
            },
            .menus = *menus,
            .input = inputHandler,
        },
        {
            .gamepadImpl = services.gamepadImpl(),
            .gamepad = services.gamepadLazy(),
            .clipboard = services.clipboardLazy(),
            .power = services.powerLazy(),
            .shortcutImpl = services.shortcutImpl(),
            .shortcut = services.shortcutLazy(),
            .desktop = desktop,
            .themeChanged =
                [this] {
                    luau::object::engine(*luaState).notifyThemeChanged(
                        engineImpl.theme()
                    );
                },
            .menuSignal = [this](const SDL_Event& e) { onMenuSignal(e); },
            .menuClick =
                [this](SDL_WindowID window, int tag, std::uintptr_t gen) {
                    windows.onMenuClick(window, tag, gen);
                },
        },
        {
            .hasLiveWindow = [this] { return windows.hasLiveWindow(); },
            .requestCloseAll = [this] { windows.requestCloseAll(); },
            .quit = [this] { quit = true; },
        }
    );

    while (!quit) {
        beforeRender(*this);

        profilerControl.beginTick();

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
            if (profilerControl.handleEvent(e))
                continue;

            // 닫기 처리기가 Lua를 부름: 정지한 채 막지 않음
            if (e.type == SDL_EVENT_QUIT ||
                e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                profilerControl.setPaused(false);

            inputHandler.process(e);
            // 상한을 넘은 이동도 호버는 갱신: 호버 신호는 바뀔 때만
            bool toLua =
                !input::isContinuousInput(e) || pause.admitContinuousInput();
            if (!toLua && e.type != SDL_EVENT_MOUSE_MOTION)
                continue;

            router.handle(e, toLua);
        }

        eventsScope.reset();

        services.pollPower(std::chrono::steady_clock::now());
        if (pause.running())
            stepFrame();

        if (quitRequested) {
            windows.forceCloseAll();
            quit = true;
        }

        windows.reapClosed();
        services.armAudioSweep();

        if (exitPolicy.update(
                windows.hasLiveWindow(),
                tasks.hasPending() || services.audioBusy()
            ))
            quit = true;

        renderFrames(WindowList::FrameCaller::Loop);

        afterRender(*this);

        windows.markLoopTick();
        waitForWork();
    }

    // 창이 다 닫힌 뒤의 대화상자 표시 방지
    if (SdlDialogBackend* sdl = services.sdlDialogs())
        tasks.cancelOwner(sdl);

    // 대화상자를 끝내는 중인 창. 끝낼 수 없는 OS에서도 상한까지만 기다림
    constexpr auto kQuitWait = std::chrono::seconds(5);
    const auto quitDeadline = std::chrono::steady_clock::now() + kQuitWait;
    while (windows.hasClosingWindow() &&
           std::chrono::steady_clock::now() < quitDeadline) {
        SDL_PumpEvents();
        windows.reapClosed();
        if (windows.hasClosingWindow())
            SDL_Delay(10);
    }
    if (windows.hasClosingWindow())
        Logger::Log("file dialog still open at exit", "Warn");

    tasks.setWaker({});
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
    tasks.drain();
}
