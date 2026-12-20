module;
#include <SDL3/SDL.h>

export module eventRouter;
import window;
import luau;
import input;
import menu;
import globalshortcut;
import guiBridge;
import pointerRouter;
import luauGamepadImpl;
import luauGlobalShortcutImpl;
import luauPowerImpl;
import desktopServices;
import logger;

import std;

namespace {
    // 게임패드와 함께 오는 조이스틱 이벤트, 쓰지 않는 게임패드와 펜 이벤트
    bool isIgnored(Uint32 type) {
        switch (type) {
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
                return true;
            default:
                return false;
        }
    }
}

export namespace app {
    using WindowVisit =
        std::function<void(Window&, luau::object::WindowObject&)>;

    // 메인 스레드 전용
    class EventRouter {
       public:
        struct Windows {
            // 락 안에서 창만 찾고 visit은 락 밖에서: visit이 스크립트를 부름.
            // 닫히는 중이거나 없는 창이면 부르지 않음
            std::function<void(SDL_WindowID, const WindowVisit&)> dispatch;
            menu::Backend& menus;
            // process(e)를 마친 상태여야 함: 펜 압력, 기울기를 여기서 읽음
            const input::handler& input;
        };

        // Lazy 서비스는 스크립트가 아직 만들지 않았으면 알림을 건너뜀
        struct ServiceTargets {
            LuauGamepadImpl& gamepadImpl;
            luau::service::Lazy<luau::object::GamepadObject>& gamepad;
            luau::service::Lazy<luau::object::ClipboardObject>& clipboard;
            luau::service::Lazy<luau::object::PowerObject>& power;
            LuauGlobalShortcutImpl& shortcutImpl;
            luau::service::Lazy<luau::object::GlobalShortcutObject>& shortcut;
        };

        struct Services {
            ServiceTargets targets;
            DesktopServices& desktop;
            std::function<void()> themeChanged;
            std::function<void(const SDL_Event&)> menuSignal;
            std::function<void(SDL_WindowID, int, std::uintptr_t)> menuClick;
        };

        struct Lifecycle {
            std::function<bool()> hasLiveWindow;
            std::function<void()> requestCloseAll;
            std::function<void()> quit;
        };

        EventRouter(Windows windows, Services services, Lifecycle lifecycle)
            : windows(std::move(windows)),
              services(std::move(services)),
              lifecycle(std::move(lifecycle)) {}

        // toLua가 false면 마우스 이동의 호버 갱신만
        void handle(const SDL_Event& e, bool toLua) {
            if (isIgnored(e.type) || routeLifecycle(e) ||
                routeWindow(e, toLua) || routeService(e))
                return;
            Logger::Debugf("SDL Event didn't handled. event type: {}", e.type);
        }

       private:
        Windows windows;
        Services services;
        Lifecycle lifecycle;

        void dispatch(SDL_WindowID id, const WindowVisit& visit) {
            windows.dispatch(id, visit);
        }

        // SDL 자동 종료 대신 직접 처리 (BindOnClose 취소용)
        bool routeLifecycle(const SDL_Event& e) {
            if (e.type != SDL_EVENT_QUIT)
                return false;
            if (lifecycle.hasLiveWindow())
                lifecycle.requestCloseAll();
            else
                lifecycle.quit();
            return true;
        }

        bool routeWindow(const SDL_Event& e, bool toLua) {
            switch (e.type) {
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    dispatch(e.window.windowID, [](Window&, auto& obj) {
                        obj.requestClose();
                    });
                    return true;
                case SDL_EVENT_WINDOW_RESIZED:
                    dispatch(e.window.windowID, [&](Window& win, auto& obj) {
                        win.setFinalSize(e.window.data1, e.window.data2);
                        obj.notifyResized(e.window.data1, e.window.data2);
                    });
                    return true;
                case SDL_EVENT_WINDOW_MOVED:
                    dispatch(e.window.windowID, [&](Window&, auto& obj) {
                        obj.notifyMoved(e.window.data1, e.window.data2);
                    });
                    return true;
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                    dispatch(e.window.windowID, [&](Window& win, auto& obj) {
                        windows.menus.windowActivated(win);
                        obj.notifyFocusChanged(true);
                    });
                    return true;
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    dispatch(e.window.windowID, [](Window&, auto& obj) {
                        obj.notifyFocusChanged(false);
                    });
                    return true;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    dispatch(e.window.windowID, [&](Window& win, auto&) {
                        win.setPixelSize(e.window.data1, e.window.data2);
                    });
                    return true;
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
                    return true;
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
                    return true;
                }
                case SDL_EVENT_TEXT_INPUT:
                    dispatch(e.text.windowID, [&](Window&, auto& obj) {
                        obj.notifyTextInput(e.text.text);
                    });
                    return true;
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
                    return true;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_UP: {
                    auto button = input::mouseButtonFromSDL(e.button.button);
                    if (!button)
                        return true;
                    dispatch(e.button.windowID, [&](Window&, auto& obj) {
                        if (e.button.down)
                            obj.notifyMouseDown(
                                *button, e.button.x, e.button.y
                            );
                        else
                            obj.notifyMouseUp(*button, e.button.x, e.button.y);
                        guiBridge::routePointer(e, obj);
                    });
                    return true;
                }
                case SDL_EVENT_MOUSE_WHEEL: {
                    // 방향이 뒤집힌 장치(자연 스크롤)도 SDL이 보정한 값
                    float dx = e.wheel.x;
                    float dy = e.wheel.y;
                    dispatch(e.wheel.windowID, [&](Window&, auto& obj) {
                        obj.notifyMouseWheel(dx, dy);
                    });
                    return true;
                }
                case SDL_EVENT_WINDOW_MOUSE_ENTER:
                    dispatch(e.window.windowID, [](Window&, auto& obj) {
                        obj.notifyMouseEntered();
                    });
                    return true;
                case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                    dispatch(e.window.windowID, [&](Window&, auto& obj) {
                        obj.notifyMouseLeft();
                        guiBridge::routePointer(e, obj);
                    });
                    return true;
                case SDL_EVENT_DROP_FILE:
                    if (e.drop.data)
                        dispatch(e.drop.windowID, [&](Window&, auto& obj) {
                            obj.notifyFileDropped(
                                e.drop.data, e.drop.x, e.drop.y
                            );
                        });
                    return true;
                case SDL_EVENT_FINGER_DOWN:
                case SDL_EVENT_FINGER_MOTION:
                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_CANCELED:
                case SDL_EVENT_PEN_DOWN:
                case SDL_EVENT_PEN_UP:
                case SDL_EVENT_PEN_MOTION:
                    dispatch(pointer::windowOf(e), [&](Window& win, auto& obj) {
                        pointer::route(e, win.size(), windows.input, obj);
                    });
                    return true;
                default:
                    return false;
            }
        }

        bool routeService(const SDL_Event& e) {
            switch (e.type) {
                case SDL_EVENT_GAMEPAD_ADDED:
                case SDL_EVENT_GAMEPAD_REMOVED:
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                case SDL_EVENT_GAMEPAD_BUTTON_UP:
                case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                    services.targets.gamepadImpl.process(e, services.targets.gamepad.find());
                    return true;
                case SDL_EVENT_CLIPBOARD_UPDATE:
                    if (auto* c = services.targets.clipboard.find())
                        c->notifyChanged();
                    return true;
                case SDL_EVENT_SYSTEM_THEME_CHANGED:
                    services.themeChanged();
                    return true;
            }

            if (e.type == menu::eventType()) {
                if (menu::signalOf(e) != menu::Signal::Click)
                    services.menuSignal(e);
                else
                    services.menuClick(
                        e.user.windowID, e.user.code, menu::generationOf(e)
                    );
                return true;
            }
            if (e.type == globalshortcut::eventType()) {
                auto* s = services.targets.shortcut.find();
                auto a = services.targets.shortcutImpl.acceleratorFor(e.user.code);
                if (s && a)
                    s->notifyTriggered(*a);
                return true;
            }
            if (e.type == power::eventType()) {
                if (auto* p = services.targets.power.find()) {
                    if (e.user.code == power::kSuspend)
                        p->notifySuspend();
                    else
                        p->notifyResume();
                }
                return true;
            }
            return services.desktop.handleEvent(e);
        }
    };
}
