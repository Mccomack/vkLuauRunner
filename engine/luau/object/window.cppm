module;
#include <lua.h>
#include <lualib.h>

export module luau:object.window;
import :common;
import :taskScheduler;
import :object.event;
import :object.registry;
import :object.instance.luauValues;
export import :object.instance.guiWindow;
import logger;
import property;
import menumodel;
import ui;
import input;

import std;

export namespace luau::object {
    // 창 논리 좌표, 압력 0..1
    struct TouchPoint {
        double id = 0;
        float x = 0;
        float y = 0;
        float pressure = 0;
    };

    class LuauWindow {
       public:
        virtual ~LuauWindow() = default;

        virtual std::string title() const = 0;
        virtual void setTitle(const std::string& title) = 0;

        // 논리 크기 (HiDPI 전)
        virtual std::pair<int, int> size() const = 0;
        virtual void setSize(int width, int height) = 0;

        virtual std::pair<int, int> pixelSize() const = 0;

        virtual std::pair<int, int> position() const = 0;
        virtual void setPosition(int x, int y) = 0;

        virtual bool resizable() const = 0;
        virtual void setResizable(bool resizable) = 0;

        virtual WindowMode mode() const = 0;
        virtual void setMode(WindowMode mode) = 0;

        virtual bool visible() const = 0;
        virtual void setVisible(bool visible) = 0;

        virtual bool minimized() const = 0;
        virtual bool focused() const = 0;

        virtual void maximize() = 0;
        virtual void restore() = 0;
        virtual void minimize() = 0;
        virtual void focus() = 0;

        // 0 이하는 제한 없음
        virtual int fpsLimit() const = 0;
        virtual void setFpsLimit(int fps) = 0;
        virtual int fps() const = 0;
        // 끄면 IMMEDIATE. 미지원이면 켠 것과 같고 경고 한 번
        virtual bool vsync() const = 0;
        virtual void setVSync(bool enabled) = 0;

        // 포커스가 없는 창은 항상 false
        virtual bool keyDown(input::keyboard key) const = 0;
        virtual bool mouseButtonDown(input::mouseButton button) const = 0;

        // 창 안 논리 좌표(HiDPI 전). 마지막으로 알려진 값
        virtual std::pair<float, float> mousePosition() const = 0;
        virtual bool mouseInside() const = 0;

        // 창 맨 위에서 메뉴바가 덮는 높이(논리). 메뉴가 없거나 창 밖(네이티브)이면 0
        virtual float menuBarHeight() const = 0;
        // Virtual은 창 안에 직접 그림, None은 메뉴 미지원
        virtual MenuBarKind menuBarKind() const = 0;

        // 지원하지 않는 플랫폼이면 std::runtime_error. 구조는 menu::validate 통과 후
        virtual void setMenu(const menu::Menu& menu) = 0;
        virtual void clearMenu() = 0;
        // 모르는 id는 std::invalid_argument. 체크 항목이 아닌데 checked를 주면 마찬가지
        virtual void updateMenuItem(
            const std::string& id,
            const std::optional<std::string>& title,
            const std::optional<bool>& enabled,
            const std::optional<bool>& checked
        ) = 0;

        virtual bool textInput() const = 0;
        virtual void setTextInput(bool enabled) = 0;
        virtual bool relativeMouse() const = 0;
        virtual void setRelativeMouse(bool enabled) = 0;
        // 커서 숨김은 앱 전체에 적용
        virtual bool cursorVisible() const = 0;
        virtual void setCursorVisible(bool visible) = 0;

        // 파괴된 뒤에도 예외 없이 true
        virtual bool closed() const = 0;
        virtual bool maximized() const = 0;
        virtual float pixelDensity() const = 0;
        // 창이 놓인 모니터. engine:GetDisplays의 Id와 같음. 없으면 0
        virtual int displayId() const = 0;

        virtual bool alwaysOnTop() const = 0;
        virtual void setAlwaysOnTop(bool enabled) = 0;
        // 0 투명 ~ 1 불투명
        virtual float opacity() const = 0;
        virtual void setOpacity(float value) = 0;
        // 0이면 제한 없음
        virtual std::pair<int, int> minSize() const = 0;
        virtual void setMinSize(int width, int height) = 0;

        // 메뉴가 없거나 모르는 id면 nullopt. 자식 없는 단일 항목 사본
        virtual std::optional<menu::Item> menuItem(const std::string& id) const = 0;
        // 클릭, SetMenuItem으로 바뀐 상태 포함. 메뉴가 없으면 nullopt
        virtual std::optional<menu::Menu> menu() const = 0;

        // 지금 닿아 있는 손가락, 누른 순서
        virtual std::vector<TouchPoint> touches() const = 0;
        // menu.items[0]이 루트 하위 메뉴. 창 논리 좌표. 지원하지 않으면
        // std::runtime_error. 구조는 menu::validate 통과 후
        virtual void showContextMenu(const menu::Menu& menu, float x, float y) = 0;
    };

    struct WindowSpec {
        std::string title = "Window";
        int width = 800;
        int height = 600;
        bool visible = true;
    };

    class WindowObject : public GuiWindow {
       public:
        using Clock = TaskScheduler::Clock;
        using Spec = WindowSpec;
        using Factory = WindowFactory;

       private:
        LuauWindow& win;

        Property<std::string> title;
        Property<ui::Vec2> size;
        Property<ui::Vec2> position;
        Property<bool> resizable;
        Property<EnumItem> mode{toEnumItem(WindowMode::Windowed)};
        Property<bool> visible;
        Property<int> pixelWidth;
        Property<int> pixelHeight;
        Property<bool> minimized;
        Property<bool> focused;
        Property<int> fpsLimit;
        Property<int> fps;
        Property<bool> vsync;
        Property<float> mouseX;
        Property<float> mouseY;
        Property<bool> mouseInside;
        Property<float> menuBarHeight;
        Property<EnumItem> menuBarKind{toEnumItem(MenuBarKind::None)};
        Property<bool> textInput;
        Property<bool> relativeMouse;
        Property<bool> cursorVisible;
        Property<bool> isClosed;
        Property<bool> maximized;
        Property<float> pixelDensity;
        Property<int> displayId;
        Property<bool> alwaysOnTop;
        Property<float> opacity;
        Property<ui::Vec2> minSize;

        Event preRender;
        Event render;
        Event resized;
        Event moved;
        Event focusChanged;
        Event closed;
        Event keyDown;
        Event keyUp;
        Event textInputEvent;
        Event mouseMoved;
        Event mouseDown;
        Event mouseUp;
        Event mouseWheel;
        Event mouseEntered;
        Event mouseLeft;
        Event menuClicked;
        Event fileDropped;
        Event touchDown;
        Event touchMoved;
        Event touchUp;
        Event penDown;
        Event penMoved;
        Event penUp;
        Event contextMenuClicked;
        Event contextMenuClosed;

        objRegInfo regInfo;

        struct Handler {
            lua_State* main = nullptr;
            int ref = 0;
            ContextRef ctx;
        } handler;

        struct Pending {
            lua_State* main = nullptr;
            lua_State* thread = nullptr;
            bool done = false;
        };
        std::shared_ptr<Pending> pending;

        bool accepted = false;
        std::function<void()> onClose;

        GuiTree gui_;
        GuiPointer pointer_;
        std::vector<std::pair<const void*, std::function<void()>>> guiHooks;
        void runGuiHooks();
        Clock::duration closeTimeout = std::chrono::seconds(30);

        void accept();
        void finish(const std::shared_ptr<Pending>& p, bool allowed);
        void startHandler();

        static WindowObject& self(lua_State* L) {
            return *static_cast<WindowObject*>(
                checkObjectInstance(L, 1, "Window")
            );
        }

        static int lMaximize(lua_State* L);
        static int lRestore(lua_State* L);
        static int lMinimize(lua_State* L);
        static int lFocus(lua_State* L);
        static int lClose(lua_State* L);
        static int lBindOnClose(lua_State* L);
        static int lSetMenu(lua_State* L);
        static int lSetMenuItem(lua_State* L);
        static int lGetMenuItem(lua_State* L);
        static int lShowContextMenu(lua_State* L);
        static int lIsKeyDown(lua_State* L);
        static int lIsMouseDown(lua_State* L);
        static int lGetTouches(lua_State* L);

       public:
        explicit WindowObject(LuauWindow& window);
        ~WindowObject();

        WindowObject(const WindowObject&) = delete;
        WindowObject& operator=(const WindowObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        void setOnClose(std::function<void()> fn) { onClose = std::move(fn); }

        void setCloseTimeout(Clock::duration d) { closeTimeout = d; }

        // L의 호스트에 팩토리가 없거나 실패하면 예외
        static WindowObject& create(lua_State* L, const Spec& spec);
        // Size 규칙. 0 이하, 비유한, int 범위 밖은 std::invalid_argument
        static std::pair<int, int> checkSize(const ui::Vec2& size);

        // 체크, 사용 여부 등 지금 상태 포함. 컨텍스트 메뉴는 제외
        void copyMenuTo(WindowObject& dst) const;

        void requestClose(bool force = false) override;

        bool closeHandlerBound() const { return handler.main != nullptr; }

        GuiTree& gui() override { return gui_; }
        GuiPointer& guiPointer() override { return pointer_; }
        bool pointerInside() const override { return win.mouseInside(); }
        bool guiClosed() const override { return accepted; }
        void setGuiCloseHook(const void* key, std::function<void()> fn)
            override;
        void removeGuiCloseHook(const void* key) override;
        bool closePending() const { return pending != nullptr; }

        void notifyPreRender(double dt) { preRender.fire(dt); }
        void notifyRender(double dt) { render.fire(dt); }
        void notifyResized(int w, int h) { resized.fire(w, h); }
        void notifyMoved(int px, int py) { moved.fire(px, py); }
        void notifyFocusChanged(bool f) { focusChanged.fire(f); }

        // mods는 "Ctrl+Alt+Shift+Super" 중 눌린 것을 이 순서로 잇고, 없으면 빈 문자열
        void notifyKeyDown(
            input::keyboard key,
            bool isRepeat,
            std::string_view mods = {}
        ) {
            keyDown.fire(key, isRepeat, mods);
        }
        void notifyKeyUp(input::keyboard key, std::string_view mods = {}) {
            keyUp.fire(key, mods);
        }
        void notifyFileDropped(std::string_view path, float px, float py) {
            fileDropped.fire(path, px, py);
        }
        void notifyTextInput(std::string_view text) {
            textInputEvent.fire(text);
        }
        // + 0.0f: -0을 0으로
        void notifyMouseMoved(float px, float py, float dx, float dy) {
            mouseMoved.fire(px, py, dx + 0.0f, dy + 0.0f);
        }
        void notifyMouseDown(input::mouseButton button, float px, float py) {
            mouseDown.fire(button, px, py);
        }
        void notifyMouseUp(input::mouseButton button, float px, float py) {
            mouseUp.fire(button, px, py);
        }
        void notifyMouseWheel(float dx, float dy) {
            mouseWheel.fire(dx + 0.0f, dy + 0.0f);
        }
        // checked는 클릭 뒤의 체크 상태. 체크 항목이 아니면 false
        void notifyMenuClicked(std::string_view id, bool checked) {
            menuClicked.fire(id, checked);
        }
        void notifyContextMenuClicked(std::string_view id, bool checked) {
            contextMenuClicked.fire(id, checked);
        }
        void notifyContextMenuClosed() { contextMenuClosed.fire(); }
        void notifyMouseEntered() { mouseEntered.fire(); }
        void notifyMouseLeft() { mouseLeft.fire(); }

        void notifyTouchDown(double id, float px, float py, float pressure) {
            touchDown.fire(id, px, py, pressure);
        }
        void notifyTouchMoved(
            double id,
            float px,
            float py,
            float dx,
            float dy,
            float pressure
        ) {
            touchMoved.fire(id, px, py, dx + 0.0f, dy + 0.0f, pressure);
        }
        void notifyTouchUp(double id, float px, float py) {
            touchUp.fire(id, px, py);
        }
        void notifyPenDown(float px, float py, float pressure, bool eraser) {
            penDown.fire(px, py, pressure, eraser);
        }
        void notifyPenMoved(
            float px,
            float py,
            float pressure,
            float tiltX,
            float tiltY
        ) {
            penMoved.fire(px, py, pressure, tiltX + 0.0f, tiltY + 0.0f);
        }
        void notifyPenUp(float px, float py) { penUp.fire(px, py); }

        void setCloseHandler(lua_State* main, int ref, ContextRef ctx);
        void clearCloseHandler();
    };
}

using luau::object::WindowObject;

namespace {
    // 비유한, int 범위 밖은 std::invalid_argument
    std::pair<int, int> pixels(const ui::Vec2& v) {
        auto round = [](float f) {
            double d = std::round(static_cast<double>(f));
            if (!(std::abs(d) <= std::numeric_limits<int>::max()))
                throw std::invalid_argument(
                    "window size and position must be finite and in range"
                );
            return static_cast<int>(d);
        };
        return {round(v.x), round(v.y)};
    }

    ui::Vec2 toVec2(std::pair<int, int> p) {
        return {static_cast<float>(p.first), static_cast<float>(p.second)};
    }
}

WindowObject::WindowObject(LuauWindow& window)
    : win(window) {
    title.bindGet([this](const std::string&) { return win.title(); });
    title.bindSet([this](const std::string&, const std::string& req) {
        win.setTitle(req);
        return req;
    });

    size.bindGet([this](const ui::Vec2&) { return toVec2(win.size()); });
    size.bindSet([this](const ui::Vec2&, const ui::Vec2& req) {
        auto [w, h] = checkSize(req);
        win.setSize(w, h);
        return req;
    });

    position.bindGet([this](const ui::Vec2&) {
        return toVec2(win.position());
    });
    position.bindSet([this](const ui::Vec2&, const ui::Vec2& req) {
        auto [x, y] = pixels(req);
        win.setPosition(x, y);
        return req;
    });

    resizable.bindGet([this](const bool&) { return win.resizable(); });
    resizable.bindSet([this](const bool&, const bool& req) {
        win.setResizable(req);
        return req;
    });

    mode.bindGet([this](const EnumItem&) { return toEnumItem(win.mode()); });
    mode.bindSet([this](const EnumItem&, const EnumItem& req) {
        win.setMode(fromEnumItem<WindowMode>(req));
        return req;
    });

    visible.bindGet([this](const bool&) { return win.visible(); });
    visible.bindSet([this](const bool&, const bool& req) {
        win.setVisible(req);
        return req;
    });

    pixelWidth.bindGet([this](const int&) { return win.pixelSize().first; });
    pixelHeight.bindGet([this](const int&) { return win.pixelSize().second; });
    minimized.bindGet([this](const bool&) { return win.minimized(); });
    focused.bindGet([this](const bool&) { return win.focused(); });

    fpsLimit.bindGet([this](const int&) { return win.fpsLimit(); });
    fpsLimit.bindSet([this](const int&, const int& req) {
        int v = req < 0 ? -1 : req;
        win.setFpsLimit(v);
        return v;
    });

    fps.bindGet([this](const int&) { return win.fps(); });
    vsync.bindGet([this](const bool&) { return win.vsync(); });
    vsync.bindSet([this](const bool&, const bool& req) {
        win.setVSync(req);
        return req;
    });
    mouseX.bindGet([this](const float&) { return win.mousePosition().first; });
    mouseY.bindGet([this](const float&) { return win.mousePosition().second; });
    mouseInside.bindGet([this](const bool&) { return win.mouseInside(); });
    menuBarHeight.bindGet([this](const float&) { return win.menuBarHeight(); });
    menuBarKind.bindGet([this](const EnumItem&) {
        return toEnumItem(win.menuBarKind());
    });

    textInput.bindGet([this](const bool&) { return win.textInput(); });
    textInput.bindSet([this](const bool&, const bool& req) {
        win.setTextInput(req);
        return req;
    });
    relativeMouse.bindGet([this](const bool&) { return win.relativeMouse(); });
    relativeMouse.bindSet([this](const bool&, const bool& req) {
        win.setRelativeMouse(req);
        return req;
    });
    cursorVisible.bindGet([this](const bool&) { return win.cursorVisible(); });
    cursorVisible.bindSet([this](const bool&, const bool& req) {
        win.setCursorVisible(req);
        return req;
    });

    isClosed.bindGet([this](const bool&) { return accepted || win.closed(); });
    maximized.bindGet([this](const bool&) { return win.maximized(); });
    pixelDensity.bindGet([this](const float&) { return win.pixelDensity(); });
    displayId.bindGet([this](const int&) { return win.displayId(); });

    alwaysOnTop.bindGet([this](const bool&) { return win.alwaysOnTop(); });
    alwaysOnTop.bindSet([this](const bool&, const bool& req) {
        win.setAlwaysOnTop(req);
        return req;
    });
    opacity.bindGet([this](const float&) { return win.opacity(); });
    opacity.bindSet([this](const float&, const float& req) {
        if (!(req >= 0.0f && req <= 1.0f))
            throw std::invalid_argument("Opacity must be between 0 and 1");
        win.setOpacity(req);
        return req;
    });
    minSize.bindGet([this](const ui::Vec2&) { return toVec2(win.minSize()); });
    minSize.bindSet([this](const ui::Vec2&, const ui::Vec2& req) {
        auto [w, h] = pixels(req);
        if (w < 0 || h < 0)
            throw std::invalid_argument("MinSize must be 0 or greater");
        win.setMinSize(w, h);
        return req;
    });

    constexpr Capability kWindow = Capability::eWindow;
    constexpr Capability kInput = Capability::eInput;

    regInfo.name = "Window";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"Maximize", kWindow, lMaximize},
        funcRegInfo{"Restore", kWindow, lRestore},
        funcRegInfo{"Minimize", kWindow, lMinimize},
        funcRegInfo{"Focus", kWindow, lFocus},
        funcRegInfo{"Close", kWindow, lClose},
        funcRegInfo{"BindOnClose", kWindow, lBindOnClose},
        funcRegInfo{"SetMenu", kWindow, lSetMenu},
        funcRegInfo{"SetMenuItem", kWindow, lSetMenuItem},
        funcRegInfo{"GetMenuItem", kWindow, lGetMenuItem},
        funcRegInfo{"ShowContextMenu", kWindow, lShowContextMenu},
        funcRegInfo{"IsKeyDown", kInput, lIsKeyDown},
        funcRegInfo{"IsMouseDown", kInput, lIsMouseDown},
        funcRegInfo{"GetTouches", kInput, lGetTouches},
    };

    regInfo.properties = {
        prop<std::string>{"Title", kWindow, kWindow, &title},
        prop<ui::Vec2>{"Size", kWindow, kWindow, &size},
        prop<ui::Vec2>{"Position", kWindow, kWindow, &position},
        prop<bool>{"Resizable", kWindow, kWindow, &resizable},
        prop<EnumItem>{"Mode", kWindow, kWindow, &mode},
        prop<bool>{"Visible", kWindow, kWindow, &visible},
        prop<int>{"FpsLimit", kWindow, kWindow, &fpsLimit},
        prop<bool>{"VSync", kWindow, kWindow, &vsync},
        prop<int>{"PixelWidth", kWindow, kWindow, &pixelWidth, true},
        prop<int>{"PixelHeight", kWindow, kWindow, &pixelHeight, true},
        prop<bool>{"Minimized", kWindow, kWindow, &minimized, true},
        prop<bool>{"Focused", kWindow, kWindow, &focused, true},
        prop<float>{"MouseX", kInput, kWindow, &mouseX, true},
        prop<float>{"MouseY", kInput, kWindow, &mouseY, true},
        prop<int>{"Fps", kWindow, kWindow, &fps, true},
        prop<bool>{"MouseInside", kInput, kWindow, &mouseInside, true},
        prop<float>{"MenuBarHeight", kWindow, kWindow, &menuBarHeight, true},
        prop<EnumItem>{"MenuBarKind", kWindow, kWindow, &menuBarKind, true},
        prop<bool>{"TextInputEnabled", kWindow, kWindow, &textInput},
        prop<bool>{"RelativeMouse", kWindow, kWindow, &relativeMouse},
        prop<bool>{"CursorVisible", kWindow, kWindow, &cursorVisible},
        prop<bool>{"IsClosed", kWindow, kWindow, &isClosed, true},
        prop<bool>{"Maximized", kWindow, kWindow, &maximized, true},
        prop<float>{"PixelDensity", kWindow, kWindow, &pixelDensity, true},
        prop<int>{"DisplayId", kWindow, kWindow, &displayId, true},
        prop<bool>{"AlwaysOnTop", kWindow, kWindow, &alwaysOnTop},
        prop<float>{"Opacity", kWindow, kWindow, &opacity},
        prop<ui::Vec2>{"MinSize", kWindow, kWindow, &minSize},
    };

    regInfo.events = {
        eventProp{"OnPreRender", kWindow, &preRender},
        eventProp{"OnRender", kWindow, &render},
        eventProp{"Resized", kWindow, &resized},
        eventProp{"Moved", kWindow, &moved},
        eventProp{"FocusChanged", kWindow, &focusChanged},
        eventProp{"Closed", kWindow, &closed},
        eventProp{"KeyDown", kInput, &keyDown},
        eventProp{"KeyUp", kInput, &keyUp},
        eventProp{"TextInput", kInput, &textInputEvent},
        eventProp{"MouseMoved", kInput, &mouseMoved},
        eventProp{"MouseDown", kInput, &mouseDown},
        eventProp{"MouseUp", kInput, &mouseUp},
        eventProp{"MouseWheel", kInput, &mouseWheel},
        eventProp{"MouseEntered", kInput, &mouseEntered},
        eventProp{"MouseLeft", kInput, &mouseLeft},
        eventProp{"MenuClicked", kWindow, &menuClicked},
        eventProp{"FileDropped", kInput, &fileDropped},
        eventProp{"TouchDown", kInput, &touchDown},
        eventProp{"TouchMoved", kInput, &touchMoved},
        eventProp{"TouchUp", kInput, &touchUp},
        eventProp{"PenDown", kInput, &penDown},
        eventProp{"PenMoved", kInput, &penMoved},
        eventProp{"PenUp", kInput, &penUp},
        eventProp{"ContextMenuClicked", kWindow, &contextMenuClicked},
        eventProp{"ContextMenuClosed", kWindow, &contextMenuClosed},
    };

    addStateCloseHook(this, [this](lua_State* main) {
        if (handler.main == main)
            handler = {};

        if (pending && pending->main == main) {
            pending->done = true;
            unwatchThread(pending->thread);
            pending.reset();
        }
    });
}

WindowObject::~WindowObject() {
    runGuiHooks();
    removeStateCloseHook(this);
    TaskScheduler::getInstance().cancelOwner(this);

    if (pending)
        unwatchThread(pending->thread);
}

void WindowObject::setCloseHandler(
    lua_State* main,
    int ref,
    ContextRef ctx
) {
    if (handler.main)
        Logger::Log("Window:BindOnClose replaced an existing handler", "Warn");

    clearCloseHandler();
    handler = {main, ref, std::move(ctx)};
}

void WindowObject::clearCloseHandler() {
    if (handler.main)
        lua_unref(handler.main, handler.ref);
    handler = {};
}

void WindowObject::accept() {
    if (accepted)
        return;
    accepted = true;

    closed.fire();
    runGuiHooks();
    // 객체는 앱이 끝날 때까지 남아 연결과 핸들러 ref를 여기서 놓음
    for (const eventProp& ev : regInfo.events)
        ev.event->disconnectAllLater();
    clearCloseHandler();

    if (onClose)
        onClose();
}

void WindowObject::setGuiCloseHook(const void* key, std::function<void()> fn) {
    for (auto& [k, f] : guiHooks)
        if (k == key) {
            f = std::move(fn);
            return;
        }
    guiHooks.emplace_back(key, std::move(fn));
}

void WindowObject::removeGuiCloseHook(const void* key) {
    std::erase_if(guiHooks, [&](const auto& e) { return e.first == key; });
}

void WindowObject::runGuiHooks() {
    auto hooks = std::move(guiHooks);
    guiHooks.clear();
    for (auto& [key, fn] : hooks)
        fn();
    pointer_ = {};
}

void WindowObject::finish(const std::shared_ptr<Pending>& p, bool allowed) {
    if (p->done)
        return;
    p->done = true;

    unwatchThread(p->thread);
    if (pending == p)
        pending.reset();

    if (allowed)
        accept();
}

void WindowObject::requestClose(bool force) {
    if (accepted)
        return;

    if (pending) {
        auto p = pending;
        finish(p, true);
        return;
    }

    if (force || !handler.main) {
        accept();
        return;
    }

    startHandler();
}

void WindowObject::startHandler() {
    auto p = std::make_shared<Pending>();
    p->main = handler.main;
    pending = p;

    lua_State* th = lua_newthread(handler.main);
    p->thread = th;
    setContext(th, handler.ctx);

    lua_getref(handler.main, handler.ref);
    lua_xmove(handler.main, th, 1);

    watchThread(th, [this, p](lua_State* done, int status) {
        bool allowed = true;
        if (status == LUA_OK && lua_gettop(done) >= 1 &&
            lua_isboolean(done, 1) && !lua_toboolean(done, 1))
            allowed = false;

        finish(p, allowed);
    });

    TaskScheduler::getInstance().postDelayed(
        closeTimeout,
        [this, p] {
            if (!p->done)
                Logger::Log("Window close handler timed out; closing", "Warn");
            finish(p, true);
        },
        this
    );

    lua_State* main = handler.main;
    luau::resumeThread(th, 0);
    lua_pop(main, 1);
}

int WindowObject::lMaximize(lua_State* L) {
    self(L).win.maximize();
    return 0;
}

int WindowObject::lRestore(lua_State* L) {
    self(L).win.restore();
    return 0;
}

int WindowObject::lMinimize(lua_State* L) {
    self(L).win.minimize();
    return 0;
}

int WindowObject::lFocus(lua_State* L) {
    self(L).win.focus();
    return 0;
}

int WindowObject::lClose(lua_State* L) {
    WindowObject& w = self(L);
    w.requestClose(lua_toboolean(L, 2) != 0);
    return 0;
}

int WindowObject::lBindOnClose(lua_State* L) {
    WindowObject& w = self(L);

    if (lua_isnoneornil(L, 2)) {
        w.clearCloseHandler();
        return 0;
    }

    luaL_checktype(L, 2, LUA_TFUNCTION);
    // 닫힌 뒤에는 놓을 곳이 없어 ref가 샘
    if (w.accepted)
        luaL_error(L, "window has been closed");
    w.setCloseHandler(
        lua_mainthread(L), lua_ref(L, 2), luau::snapshotContext(L)
    );
    return 0;
}

namespace {
    constexpr int kMaxMenuDepth = 8;
    constexpr size_t kMaxMenuEntries = 512;

    std::string fieldPath(const std::string& parent, int index) {
        return std::format("{}[{}]", parent, index);
    }

    std::optional<std::string> optString(
        lua_State* L,
        int idx,
        const char* key,
        const std::string& path
    ) {
        lua_getfield(L, idx, key);
        std::optional<std::string> out;
        int type = lua_type(L, -1);
        if (type == LUA_TSTRING) {
            size_t len;
            const char* s = lua_tolstring(L, -1, &len);
            out = std::string(s, len);
        } else if (type != LUA_TNIL) {
            lua_pop(L, 1);
            throw std::invalid_argument(
                std::format("{}.{} must be a string", path, key)
            );
        }
        lua_pop(L, 1);
        return out;
    }

    std::optional<bool> optBool(
        lua_State* L,
        int idx,
        const char* key,
        const std::string& path
    ) {
        lua_getfield(L, idx, key);
        std::optional<bool> out;
        int type = lua_type(L, -1);
        if (type == LUA_TBOOLEAN) {
            out = lua_toboolean(L, -1) != 0;
        } else if (type != LUA_TNIL) {
            lua_pop(L, 1);
            throw std::invalid_argument(
                std::format("{}.{} must be a boolean", path, key)
            );
        }
        lua_pop(L, 1);
        return out;
    }

    void parseEntries(
        lua_State* L,
        int idx,
        const std::string& path,
        int depth,
        size_t& count,
        std::vector<menu::Item>& out
    );

    // idx는 절대 인덱스의 테이블
    menu::Item parseEntry(
        lua_State* L,
        int idx,
        const std::string& path,
        int depth,
        size_t& count,
        bool topLevel
    ) {
        if (lua_type(L, idx) != LUA_TTABLE)
            throw std::invalid_argument(std::format("{} must be a table", path));

        menu::Item item;

        if (optBool(L, idx, "Separator", path).value_or(false)) {
            if (topLevel)
                throw std::invalid_argument(std::format(
                    "{}: top-level entries must be submenus", path
                ));
            item.kind = menu::Kind::Separator;
            return item;
        }

        item.title = optString(L, idx, "Title", path).value_or("");
        item.id = optString(L, idx, "Id", path).value_or("");
        item.shortcut = optString(L, idx, "Shortcut", path).value_or("");
        item.enabled = optBool(L, idx, "Enabled", path).value_or(true);
        item.checked = optBool(L, idx, "Checked", path).value_or(false);
        bool check = optBool(L, idx, "Check", path).value_or(false);
        item.radio = optBool(L, idx, "Radio", path).value_or(false);
        item.group = optString(L, idx, "Group", path).value_or("");

        lua_getfield(L, idx, "Items");
        bool hasItems = lua_type(L, -1) != LUA_TNIL;
        if (hasItems) {
            if (lua_type(L, -1) != LUA_TTABLE) {
                lua_pop(L, 1);
                throw std::invalid_argument(
                    std::format("{}.Items must be a table", path)
                );
            }
            if (depth + 1 >= kMaxMenuDepth) {
                lua_pop(L, 1);
                throw std::invalid_argument(
                    std::format("{}: menus nest too deeply", path)
                );
            }
            item.kind = menu::Kind::Submenu;
            parseEntries(
                L, lua_gettop(L), path + ".Items", depth + 1, count, item.children
            );
        }
        lua_pop(L, 1);

        if (!hasItems)
            item.kind = check || item.radio ? menu::Kind::Check : menu::Kind::Item;
        else if (!item.id.empty() || check)
            throw std::invalid_argument(std::format(
                "{}: a submenu cannot have an Id or Check", path
            ));
        else if (item.radio || !item.group.empty())
            throw std::invalid_argument(
                std::format("{}: a submenu cannot be Radio", path)
            );

        return item;
    }

    void parseEntries(
        lua_State* L,
        int idx,
        const std::string& path,
        int depth,
        size_t& count,
        std::vector<menu::Item>& out
    ) {
        int n = lua_objlen(L, idx);
        for (int i = 1; i <= n; i++) {
            if (++count > kMaxMenuEntries)
                throw std::invalid_argument("the menu has too many entries");

            lua_rawgeti(L, idx, i);
            try {
                out.push_back(parseEntry(
                    L, lua_gettop(L), fieldPath(path, i), depth, count, depth == 0
                ));
            } catch (...) {
                lua_pop(L, 1);
                throw;
            }
            lua_pop(L, 1);
        }
    }
}

int WindowObject::lSetMenu(lua_State* L) {
    WindowObject& w = self(L);

    if (lua_isnoneornil(L, 2)) {
        w.win.clearMenu();
        return 0;
    }

    luaL_checktype(L, 2, LUA_TTABLE);

    menu::Menu parsed;
    size_t count = 0;
    parseEntries(L, 2, "menu", 0, count, parsed.items);
    menu::validate(parsed);

    w.win.setMenu(parsed);
    return 0;
}

int WindowObject::lSetMenuItem(lua_State* L) {
    WindowObject& w = self(L);

    size_t len;
    const char* raw = luaL_checklstring(L, 2, &len);
    luaL_checktype(L, 3, LUA_TTABLE);

    std::string id(raw, len);
    auto title = optString(L, 3, "Title", "props");
    auto enabled = optBool(L, 3, "Enabled", "props");
    auto checked = optBool(L, 3, "Checked", "props");

    w.win.updateMenuItem(id, title, enabled, checked);
    return 0;
}

int WindowObject::lGetMenuItem(lua_State* L) {
    WindowObject& w = self(L);

    size_t len;
    const char* raw = luaL_checklstring(L, 2, &len);
    std::optional<menu::Item> item = w.win.menuItem(std::string(raw, len));
    if (!item) {
        lua_pushnil(L);
        return 1;
    }

    lua_createtable(L, 0, 7);
    lua_pushlstring(L, item->title.data(), item->title.size());
    lua_setfield(L, -2, "Title");
    lua_pushboolean(L, item->enabled);
    lua_setfield(L, -2, "Enabled");
    lua_pushboolean(L, item->kind == menu::Kind::Check && !item->radio);
    lua_setfield(L, -2, "Check");
    lua_pushboolean(L, item->radio);
    lua_setfield(L, -2, "Radio");
    if (item->radio) {
        lua_pushlstring(L, item->group.data(), item->group.size());
        lua_setfield(L, -2, "Group");
    }
    lua_pushboolean(L, item->kind == menu::Kind::Check && item->checked);
    lua_setfield(L, -2, "Checked");
    lua_pushlstring(L, item->shortcut.data(), item->shortcut.size());
    lua_setfield(L, -2, "Shortcut");
    return 1;
}

int WindowObject::lShowContextMenu(lua_State* L) {
    WindowObject& w = self(L);

    luaL_checktype(L, 2, LUA_TTABLE);
    bool atMouse = lua_isnoneornil(L, 3);
    ui::Vec2 at = atMouse ? ui::Vec2{} : checkVector2(L, 3);
    float x = at.x;
    float y = at.y;
    if (!std::isfinite(x) || !std::isfinite(y))
        luaL_error(L, "context menu position must be finite");

    menu::Menu parsed;
    menu::Item& root = parsed.items.emplace_back();
    root.kind = menu::Kind::Submenu;
    root.title = "Context";
    size_t count = 0;
    parseEntries(L, 2, "items", 1, count, root.children);
    menu::validate(parsed);

    if (atMouse) {
        auto [mx, my] = w.win.mousePosition();
        x = mx;
        y = my;
    }
    w.win.showContextMenu(parsed, x, y);
    return 0;
}

int WindowObject::lIsKeyDown(lua_State* L) {
    WindowObject& w = self(L);
    lua_pushboolean(L, w.win.keyDown(checkEnum<input::keyboard>(L, 2)));
    return 1;
}

int WindowObject::lIsMouseDown(lua_State* L) {
    WindowObject& w = self(L);
    lua_pushboolean(
        L, w.win.mouseButtonDown(checkEnum<input::mouseButton>(L, 2))
    );
    return 1;
}

int WindowObject::lGetTouches(lua_State* L) {
    std::vector<luau::object::TouchPoint> list = self(L).win.touches();

    lua_createtable(L, static_cast<int>(list.size()), 0);
    int i = 1;
    for (const auto& t : list) {
        lua_createtable(L, 0, 4);
        lua_pushnumber(L, t.id);
        lua_setfield(L, -2, "Id");
        lua_pushnumber(L, t.x);
        lua_setfield(L, -2, "X");
        lua_pushnumber(L, t.y);
        lua_setfield(L, -2, "Y");
        lua_pushnumber(L, t.pressure);
        lua_setfield(L, -2, "Pressure");
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

WindowObject& WindowObject::create(lua_State* L, const Spec& spec) {
    Host* host = hostOf(L);
    if (!host || !host->windowFactory)
        throw std::runtime_error("Window is not available");
    return host->windowFactory(spec);
}

std::pair<int, int> WindowObject::checkSize(const ui::Vec2& size) {
    auto [w, h] = pixels(size);
    if (w <= 0 || h <= 0)
        throw std::invalid_argument("Size must be greater than 0");
    return {w, h};
}

void WindowObject::copyMenuTo(WindowObject& dst) const {
    if (std::optional<menu::Menu> m = win.menu())
        dst.win.setMenu(*m);
}
