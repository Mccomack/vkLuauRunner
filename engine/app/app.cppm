module;
#include <SDL3/SDL.h>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

export module app;
import window;
import vfs;
import content;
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
import luauGlobalShortcutImpl;
import luauPowerImpl;
import notify;
import desktopServices;
import guiBridge;
import sdlDialogBackend;
import ui;

import osinfo;
import logger;
import Config;

import std;

export namespace app {
    class app;

    // 창이 열린 적 있으면 마지막 창과 함께 끝냄. 없으면 예약 작업을 기다림
    bool shouldExit(bool liveWindow, bool everHadWindow, bool pendingTasks) {
        return !liveWindow && (everHadWindow || !pendingTasks);
    }

    // OS별 구현(platform/). 비어 있으면 그 기능을 쓸 수 없음
    struct Backends {
        std::unique_ptr<menu::Backend> menu;
        std::unique_ptr<notify::Backend> notify;
        std::unique_ptr<globalshortcut::Backend> shortcuts;
        // 비면 SDL 구현
        std::unique_ptr<luau::object::DialogBackend> dialogs;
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
                    std::string("gamepad init failed: ") + SDL_GetError(), "Warn"
                );
        }
        ~GamepadSystem() { SDL_QuitSubSystem(SDL_INIT_GAMEPAD); }
    } gamepadSystem;

    graphic::app renderer;
    input::handler inputHandler;

    int defaultFpsLimit = 60;

    bool everHadWindow = false;

    // entries보다 오래 살아야 함
    std::unique_ptr<menu::Backend> menus;
    // luaState보다 오래 살아야 함
    std::unique_ptr<luau::object::DialogBackend> dialogs;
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
        bool closing = false;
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
              frames([this, &owner] { owner.drawEntry(*this); }),
              impl(*window, frames, inputs, menuBackend),
              object(impl),
              id(SDL_GetWindowID(*window)) {}
    };
    std::list<Entry> entries;
    // 크기 변경 감시자(OS 스레드)가 읽음
    std::mutex entriesMutex;

    // luaState보다 먼저 선언: 트레이와 알림 객체가 State보다 오래 살아야 함
    DesktopServices desktop;

    // 락을 잡은 채로 f(Window&, WindowObject&) 호출. f 안에서 스크립트를 부르지 말 것
    template <typename F>
    bool withWindow(SDL_WindowID id, F&& f) {
        std::scoped_lock lock(entriesMutex);

        for (Entry& s : entries) {
            if (s.window && s.id == id) {
                f(*s.window, s.object);
                return true;
            }
        }
        return false;
    }

    // 스크립트를 부를 수 있는 핸들러용: 창 포인터만 락 안에서 찾고 락 밖에서 호출.
    // 파괴는 메인 스레드의 reapClosed에서만 일어나서 안전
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
    void onMenuClick(SDL_WindowID window, int tag);
    void onMenuSignal(const SDL_Event& event);
    void drawEntry(Entry& entry);
    void drawOverlay(Entry& entry);
    void waitForWork();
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
    LuauPowerImpl powerImpl;
    luau::service::Lazy<luau::object::PowerObject> powerService{[this] {
        return std::make_unique<luau::object::PowerObject>(powerImpl);
    }};
    std::chrono::steady_clock::time_point lastPowerPoll =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point lastTick =
        std::chrono::steady_clock::now();

    // scripts 먼저, luaState 나중에 해제
    luau::State luaState{luau::SecurityType::eDefault};
    std::vector<luau::Environment> scripts;


   public:
    explicit app(const content::Manifest& manifest, Backends backends = {})
        : menus(
              backends.menu ? std::move(backends.menu)
                            : std::make_unique<menu::NullBackend>()
          ),
          dialogs(
              backends.dialogs
                  ? std::move(backends.dialogs)
                  : std::make_unique<SdlDialogBackend>([this](auto* object) {
                        return sdlWindowOf(object);
                    })
          ),
          shortcutBackend(
              backends.shortcuts
                  ? std::move(backends.shortcuts)
                  : std::make_unique<globalshortcut::NullBackend>()
          ),
          desktop(std::move(backends.notify)) {
        defaultFpsLimit = Config::getInstance().Get<int>("fpsLimit", 60);

        menus->setTextMeasure([this](std::string_view text, float size) {
            return renderer.measureText(text, size).x;
        });
        engineImpl.setAboutMenu = [this](const std::optional<std::string>& t) {
            return menus->setAboutItem(t);
        };

        SDL_AddEventWatch(resizingEventWatcher, this);

        luau::global::registerDefaultFunctions(*luaState);
        luau::library::registerDefaultLibraries(*luaState);
        luau::object::engine(*luaState).setBackend(&engineImpl);
        luau::object::registerDefaultObjects(*luaState);
        auto* L = *luaState;
        luau::object::addService(L, "Gamepad", gamepadService.factory());
        luau::object::addService(
            L, "GlobalShortcut", shortcutService.factory()
        );
        luau::object::addService(L, "Clipboard", clipboardService.factory());
        luau::object::addService(L, "Power", powerService.factory());
        luau::object::addService(L, "Dialog", dialogService.factory());
        desktop.install(*luaState);

        luau::object::registerInstanceLibrary(*luaState);
        luau::object::WindowObject::setFactory([this](const auto& spec) -> auto& {
            return createWindow(spec);
        });
        luau::sandbox(luaState);

        scripts.reserve(1);
        luau::Environment& script = scripts.emplace_back(luaState);
        luau::sandbox(script);

        std::vector<std::string> unknown;
        script.envData->capabilities =
            luau::capabilitiesFromNames(manifest.permissions, unknown);
        for (const std::string& name : unknown)
            Logger::Log(
                std::format(
                    "app.json: unknown permission \"{}\" ignored", name
                ),
                "Warn"
            );

        try {
            VFS vfs(content::root());

            const std::string mainPath = vfs.resolve(manifest.main).value();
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
    };

    ~app() {
        for (Entry& s : entries)
            s.frames.stop();

        luau::object::WindowObject::setFactory({});

        for (Entry& s : entries)
            if (s.window)
                renderer.removeTarget(s.target);

        SDL_RemoveEventWatch(resizingEventWatcher, this);
    }

    app(const app&) = delete;
    app& operator=(const app&) = delete;

    static bool resizingEventWatcher(void* userdata, SDL_Event* e);

    void run();
};

luau::object::WindowObject& app::app::createWindow(
    const luau::object::WindowObject::Spec& spec
) {
    auto win =
        std::make_unique<Window>(spec.width, spec.height, spec.visible);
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

void app::app::onMenuClick(SDL_WindowID window, int tag) {
    LuauWindowImpl* impl = nullptr;
    luau::object::WindowObject* obj = nullptr;
    {
        std::scoped_lock lock(entriesMutex);
        for (Entry& s : entries)
            if (s.window && s.id == window) {
                impl = &s.impl;
                obj = &s.object;
            }
    }
    if (!impl)
        return;

    if (auto click = impl->onMenuClick(tag))
        obj->notifyMenuClicked(click->id, click->checked);
}

void app::app::onMenuSignal(const SDL_Event& event) {
    const SDL_UserEvent& e = event.user;
    switch (menu::signalOf(event)) {
        case menu::Signal::AboutClick:
            luau::object::engine(*luaState).notifyAboutMenuClicked();
            return;
        case menu::Signal::ContextClick: {
            LuauWindowImpl* impl = nullptr;
            luau::object::WindowObject* obj = nullptr;
            {
                std::scoped_lock lock(entriesMutex);
                for (Entry& s : entries)
                    if (s.window && s.id == e.windowID) {
                        impl = &s.impl;
                        obj = &s.object;
                    }
            }
            if (!impl)
                return;
            if (auto click = impl->onContextMenuClick(e.code))
                obj->notifyContextMenuClicked(click->id, click->checked);
            return;
        }
        case menu::Signal::ContextClosed:
            dispatch(e.windowID, [](Window&, auto& obj) {
                obj.notifyContextMenuClosed();
            });
            return;
        case menu::Signal::Click:
            onMenuClick(e.windowID, e.code);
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

        float density = SDL_GetWindowPixelDensity(*entry.window);
        if (!(density > 0.0f))
            density = 1.0f;
        float inset = menus->topInset(*entry.window);
        auto [width, height] = entry.window->size();

        commands.clear();
        menus->collectDraw(*entry.window, commands);

        auto measure = [&](std::string_view text, float size) {
            glm::vec2 m = renderer.measureText(text, size * density);
            return ui::Vec2{m.x / density, m.y / density};
        };

        ui::DrawList list;
        {
            luau::object::GuiTree& gui = entry.object.gui();
            std::scoped_lock guiLock(gui.mutex);
            list = guiBridge::compose(
                gui.tree,
                ui::Vec2{static_cast<float>(width), static_cast<float>(height)},
                measure,
                fpsText,
                inset,
                commands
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

void app::app::reapClosed() {
    for (Entry& s : entries) {
        if (!s.closing || !s.window)
            continue;

        s.frames.stop();
        renderer.removeTarget(s.target);
        s.impl.detach();
        s.frames.setFps(0);

        std::scoped_lock lock(entriesMutex);
        s.window.reset();
    }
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

void app::app::drawEntry(Entry& entry) {
    entry.fpsFrames++;
    auto now = std::chrono::steady_clock::now();
    if (now - entry.fpsStart >= std::chrono::seconds(1)) {
        entry.frames.setFps(entry.fpsFrames);
        Logger::Logf(Logger::Level::Trace, "FPS {}", entry.fpsFrames);
        entry.fpsFrames = 0;
        entry.fpsStart = now;
    }

    renderer.clearText(entry.target);
    drawOverlay(entry);

    renderer.drawFrame(entry.target);
}

FrameDriver* app::app::frameDriverOf(SDL_WindowID id) {
    std::scoped_lock lock(entriesMutex);
    for (Entry& s : entries)
        if (s.window && s.id == id)
            return &s.frames;
    return nullptr;
}

// 다른 스레드의 post는 깨우지 못함: kMaxIdle이 지연 상한
void app::app::waitForWork() {
    constexpr auto kMaxIdle = std::chrono::milliseconds(10);

    if (luau::TaskScheduler::getInstance().hasReady())
        return;

    std::chrono::nanoseconds wait = kMaxIdle;
    for (Entry& s : entries)
        if (s.window && !s.closing)
            wait = std::min(wait, s.frames.untilNextFrame());
    if (auto due = luau::TaskScheduler::getInstance().nextDue()) {
        auto left = *due - std::chrono::steady_clock::now();
        wait = std::min<std::chrono::nanoseconds>(wait, left);
    }
    if (wait <= std::chrono::nanoseconds::zero())
        return;

    auto ms = std::chrono::ceil<std::chrono::milliseconds>(wait).count();
    SDL_WaitEventTimeout(nullptr, static_cast<Sint32>(ms));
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
                });
            if (!found)
                break;

            Logger::Logf(
                Logger::Level::Trace,
                "EV pixel {}x{} draw",
                e->window.data1,
                e->window.data2
            );
            if (FrameDriver* frames = self->frameDriverOf(e->window.windowID))
                frames->drawNow();
            break;
        }
        case SDL_EVENT_WINDOW_RESIZED:
            self->withWindow(e->window.windowID, [&](Window& win, auto&) {
                win.setFinalSize(e->window.data1, e->window.data2);
            });
            break;
    }

    return true;
}

void app::app::run() {
    SDL_Event e;

    while (!quit) {
        beforeRender(*this);

        luau::TaskScheduler::getInstance().drain();

        // 직전 프레임의 눌림과 뗌 표시를 지우고 이번 이벤트를 모음
        inputHandler.beginFrame();
        while (SDL_PollEvent(&e)) {
            // 직접 그리는 메뉴가 쓴 입력은 스크립트와 입력 상태에 알리지 않음
            if (menus->handleEvent(e))
                continue;

            inputHandler.process(e);

            switch (e.type) {
                // SDL 자동 종료 대신 직접 처리 (BindOnClose 취소용)
                case SDL_EVENT_QUIT:
                    requestCloseAll();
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
                    dispatch(e.window.windowID, [](Window& win, auto&) {
                        win.setMinimizedFlag(true);
                    });
                    break;
                case SDL_EVENT_WINDOW_RESTORED:
                    dispatch(e.window.windowID, [](Window& win, auto&) {
                        win.setMinimizedFlag(false);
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
                        obj.notifyMouseMoved(
                            e.motion.x, e.motion.y, e.motion.xrel, e.motion.yrel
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
                            obj.notifyMouseDown(*button, e.button.x, e.button.y);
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
                // 게임패드와 함께 오는 조이스틱 이벤트, 쓰지 않는 게임패드 이벤트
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
                        onMenuClick(e.user.windowID, e.user.code);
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

        auto tick = std::chrono::steady_clock::now();
        engineImpl.lastDelta =
            std::chrono::duration<double>(tick - lastTick).count();
        lastTick = tick;
        if (tick - lastPowerPoll >= luau::object::kPowerPollInterval) {
            lastPowerPoll = tick;
            if (auto* p = powerService.find())
                p->poll();
        }
        luau::object::engine(*luaState).notifyFrame(engineImpl.lastDelta);

        if (quitRequested) {
            forceCloseAll();
            quit = true;
        }

        reapClosed();

        if (hasLiveWindow())
            everHadWindow = true;
        else if (shouldExit(
                     false,
                     everHadWindow,
                     luau::TaskScheduler::getInstance().hasPending()
                 ))
            quit = true;

        for (Entry& s : entries) {
            if (!s.window || s.closing || !s.frames.isFrameDue())
                continue;

            auto now = std::chrono::steady_clock::now();
            s.object.notifyRender(
                std::chrono::duration<double>(now - s.lastRender).count()
            );
            s.lastRender = now;
            // Render 핸들러 안의 Close()
            if (s.closing)
                continue;
            s.frames.draw();
        }

        afterRender(*this);

        for (Entry& s : entries)
            if (s.window)
                s.frames.markLoopTick();
        waitForWork();
    }

    luau::TaskScheduler::getInstance().drain();
}
