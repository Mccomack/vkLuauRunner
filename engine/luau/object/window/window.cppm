module;
#include <lua.h>
#include <lualib.h>

export module luau:object.window;
import :common;
import :taskScheduler;
import :object.event;
import :object.registry;
import logger;
import property;
import menumodel;
import ui;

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

        // "Windowed", "Fullscreen", "Borderless"
        virtual std::string mode() const = 0;
        virtual void setMode(const std::string& mode) = 0;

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

        // 알 수 없는 이름은 std::invalid_argument. 포커스가 없는 창은 항상 false
        virtual bool keyDown(const std::string& key) const = 0;
        virtual bool mouseButtonDown(const std::string& button) const = 0;

        // 창 안 논리 좌표(HiDPI 전). 마지막으로 알려진 값
        virtual std::pair<float, float> mousePosition() const = 0;
        virtual bool mouseInside() const = 0;

        // 창 맨 위에서 메뉴바가 덮는 높이(논리). 메뉴가 없거나 창 밖(네이티브)이면 0
        virtual float menuBarHeight() const = 0;
        // "Native", "Virtual"(창 안에 직접 그림), "None"(메뉴 미지원)
        virtual std::string menuBarKind() const = 0;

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
        // 픽셀 / 논리 비율
        virtual float pixelDensity() const = 0;
        // 창이 놓인 모니터. App:GetDisplays의 Id와 같음. 없으면 0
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

        // 지금 닿아 있는 손가락, 누른 순서
        virtual std::vector<TouchPoint> touches() const = 0;
        // menu.items[0]이 루트 하위 메뉴. 창 논리 좌표. 지원하지 않으면
        // std::runtime_error. 구조는 menu::validate 통과 후
        virtual void showContextMenu(const menu::Menu& menu, float x, float y) = 0;
    };

    // 그리기 스레드도 읽음: tree는 mutex를 잡고 접근
    struct GuiTree {
        ui::Tree tree;
        std::mutex mutex;
    };

    // 메인 스레드에서만 접근
    struct GuiPointer {
        ui::NodeId hovered;
        ui::NodeId pressed;
        // 마지막 포인터 위치(논리)
        float x = 0.0f;
        float y = 0.0f;
    };

    class WindowObject {
       public:
        using Clock = TaskScheduler::Clock;

        struct Spec {
            std::string title = "Window";
            int width = 800;
            int height = 600;
        };

        // 실패하면 예외, 스크립트에서 오류가 됨. 돌려준 객체는 State보다 오래 살아야 함
        using Factory = std::function<WindowObject&(const Spec&)>;

       private:
        LuauWindow& win;

        Property<std::string> title;
        Property<int> width;
        Property<int> height;
        Property<int> x;
        Property<int> y;
        Property<bool> resizable;
        Property<std::string> mode;
        Property<bool> visible;
        Property<int> pixelWidth;
        Property<int> pixelHeight;
        Property<bool> minimized;
        Property<bool> focused;
        Property<int> fpsLimit;
        Property<float> mouseX;
        Property<float> mouseY;
        Property<bool> mouseInside;
        Property<float> menuBarHeight;
        Property<std::string> menuBarKind;
        Property<bool> textInput;
        Property<bool> relativeMouse;
        Property<bool> cursorVisible;
        Property<bool> isClosed;
        Property<bool> maximized;
        Property<float> pixelDensity;
        Property<int> displayId;
        Property<bool> alwaysOnTop;
        Property<float> opacity;
        Property<int> minWidth;
        Property<int> minHeight;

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
            environmentContext* ctx = nullptr;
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
        // 전역 Window.new가 부름. 메인 스레드에서만 접근
        static inline Factory factory;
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
        static int lNew(lua_State* L);

       public:
        explicit WindowObject(LuauWindow& window);
        ~WindowObject();

        WindowObject(const WindowObject&) = delete;
        WindowObject& operator=(const WindowObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        void setOnClose(std::function<void()> fn) { onClose = std::move(fn); }

        void setCloseTimeout(Clock::duration d) { closeTimeout = d; }

        // 빈 함수면 Window.new는 오류. 팩토리가 쓰는 자원보다 먼저 비울 것
        static void setFactory(Factory f) { factory = std::move(f); }

        // 전역 Window 테이블(new 하나, 읽기 전용). 창 객체는 new로만 얻음
        static void registerLibrary(lua_State* L);

        void requestClose(bool force = false);

        bool closeHandlerBound() const { return handler.main != nullptr; }

        GuiTree& gui() { return gui_; }
        GuiPointer& guiPointer() { return pointer_; }
        // 닫힌 창에는 GUI를 붙일 수 없음
        bool guiClosed() const { return accepted; }
        // 창이 닫히거나 파괴될 때 한 번씩. key가 같으면 교체
        void setGuiCloseHook(const void* key, std::function<void()> fn);
        void removeGuiCloseHook(const void* key);
        bool closePending() const { return pending != nullptr; }

        void notifyResized(int w, int h) { resized.fire(w, h); }
        void notifyMoved(int px, int py) { moved.fire(px, py); }
        void notifyFocusChanged(bool f) { focusChanged.fire(f); }

        // mods는 "Ctrl+Alt+Shift+Super" 중 눌린 것을 이 순서로 잇고, 없으면 빈 문자열
        void notifyKeyDown(
            std::string_view key,
            bool isRepeat,
            std::string_view mods = {}
        ) {
            keyDown.fire(key, isRepeat, mods);
        }
        void notifyKeyUp(std::string_view key, std::string_view mods = {}) {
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
        void notifyMouseDown(std::string_view button, float px, float py) {
            mouseDown.fire(button, px, py);
        }
        void notifyMouseUp(std::string_view button, float px, float py) {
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

        void setCloseHandler(lua_State* main, int ref, environmentContext* ctx);
        void clearCloseHandler();
    };
}

using luau::object::WindowObject;

WindowObject::WindowObject(LuauWindow& window)
    : win(window) {
    title.bindGet([this](const std::string&) { return win.title(); });
    title.bindSet([this](const std::string&, const std::string& req) {
        win.setTitle(req);
        return req;
    });

    width.bindGet([this](const int&) { return win.size().first; });
    width.bindSet([this](const int&, const int& req) {
        if (req <= 0)
            throw std::invalid_argument("Width must be greater than 0");
        win.setSize(req, win.size().second);
        return req;
    });
    height.bindGet([this](const int&) { return win.size().second; });
    height.bindSet([this](const int&, const int& req) {
        if (req <= 0)
            throw std::invalid_argument("Height must be greater than 0");
        win.setSize(win.size().first, req);
        return req;
    });

    x.bindGet([this](const int&) { return win.position().first; });
    x.bindSet([this](const int&, const int& req) {
        win.setPosition(req, win.position().second);
        return req;
    });
    y.bindGet([this](const int&) { return win.position().second; });
    y.bindSet([this](const int&, const int& req) {
        win.setPosition(win.position().first, req);
        return req;
    });

    resizable.bindGet([this](const bool&) { return win.resizable(); });
    resizable.bindSet([this](const bool&, const bool& req) {
        win.setResizable(req);
        return req;
    });

    mode.bindGet([this](const std::string&) { return win.mode(); });
    mode.bindSet([this](const std::string&, const std::string& req) {
        if (req != "Windowed" && req != "Fullscreen" && req != "Borderless")
            throw std::invalid_argument(std::format(
                "invalid window mode '{}' (expected Windowed, Fullscreen or Borderless)",
                req
            ));
        win.setMode(req);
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
        if (req < 0)
            throw std::invalid_argument("FpsLimit must be 0 or greater");
        win.setFpsLimit(req);
        return req;
    });

    mouseX.bindGet([this](const float&) { return win.mousePosition().first; });
    mouseY.bindGet([this](const float&) { return win.mousePosition().second; });
    mouseInside.bindGet([this](const bool&) { return win.mouseInside(); });
    menuBarHeight.bindGet([this](const float&) { return win.menuBarHeight(); });
    menuBarKind.bindGet([this](const std::string&) { return win.menuBarKind(); });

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
    minWidth.bindGet([this](const int&) { return win.minSize().first; });
    minWidth.bindSet([this](const int&, const int& req) {
        if (req < 0)
            throw std::invalid_argument("MinWidth must be 0 or greater");
        win.setMinSize(req, win.minSize().second);
        return req;
    });
    minHeight.bindGet([this](const int&) { return win.minSize().second; });
    minHeight.bindSet([this](const int&, const int& req) {
        if (req < 0)
            throw std::invalid_argument("MinHeight must be 0 or greater");
        win.setMinSize(win.minSize().first, req);
        return req;
    });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eDefault;

    regInfo.name = "Window";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"Maximize", kWrite, lMaximize},
        funcRegInfo{"Restore", kWrite, lRestore},
        funcRegInfo{"Minimize", kWrite, lMinimize},
        funcRegInfo{"Focus", kWrite, lFocus},
        funcRegInfo{"Close", kWrite, lClose},
        funcRegInfo{"BindOnClose", kWrite, lBindOnClose},
        funcRegInfo{"SetMenu", kWrite, lSetMenu},
        funcRegInfo{"SetMenuItem", kWrite, lSetMenuItem},
        funcRegInfo{"GetMenuItem", kRead, lGetMenuItem},
        funcRegInfo{"ShowContextMenu", kWrite, lShowContextMenu},
        funcRegInfo{"IsKeyDown", kRead, lIsKeyDown},
        funcRegInfo{"IsMouseDown", kRead, lIsMouseDown},
        funcRegInfo{"GetTouches", kRead, lGetTouches},
    };

    regInfo.properties = {
        prop<std::string>{"Title", kRead, kWrite, &title},
        prop<int>{"Width", kRead, kWrite, &width},
        prop<int>{"Height", kRead, kWrite, &height},
        prop<int>{"X", kRead, kWrite, &x},
        prop<int>{"Y", kRead, kWrite, &y},
        prop<bool>{"Resizable", kRead, kWrite, &resizable},
        prop<std::string>{"Mode", kRead, kWrite, &mode},
        prop<bool>{"Visible", kRead, kWrite, &visible},
        prop<int>{"FpsLimit", kRead, kWrite, &fpsLimit},
        prop<int>{"PixelWidth", kRead, kWrite, &pixelWidth, true},
        prop<int>{"PixelHeight", kRead, kWrite, &pixelHeight, true},
        prop<bool>{"Minimized", kRead, kWrite, &minimized, true},
        prop<bool>{"Focused", kRead, kWrite, &focused, true},
        prop<float>{"MouseX", kRead, kWrite, &mouseX, true},
        prop<float>{"MouseY", kRead, kWrite, &mouseY, true},
        prop<bool>{"MouseInside", kRead, kWrite, &mouseInside, true},
        prop<float>{"MenuBarHeight", kRead, kWrite, &menuBarHeight, true},
        prop<std::string>{"MenuBarKind", kRead, kWrite, &menuBarKind, true},
        prop<bool>{"TextInputEnabled", kRead, kWrite, &textInput},
        prop<bool>{"RelativeMouse", kRead, kWrite, &relativeMouse},
        prop<bool>{"CursorVisible", kRead, kWrite, &cursorVisible},
        prop<bool>{"IsClosed", kRead, kWrite, &isClosed, true},
        prop<bool>{"Maximized", kRead, kWrite, &maximized, true},
        prop<float>{"PixelDensity", kRead, kWrite, &pixelDensity, true},
        prop<int>{"DisplayId", kRead, kWrite, &displayId, true},
        prop<bool>{"AlwaysOnTop", kRead, kWrite, &alwaysOnTop},
        prop<float>{"Opacity", kRead, kWrite, &opacity},
        prop<int>{"MinWidth", kRead, kWrite, &minWidth},
        prop<int>{"MinHeight", kRead, kWrite, &minHeight},
    };

    regInfo.events = {
        eventProp{"Resized", kRead, &resized},
        eventProp{"Moved", kRead, &moved},
        eventProp{"FocusChanged", kRead, &focusChanged},
        eventProp{"Closed", kRead, &closed},
        eventProp{"KeyDown", kRead, &keyDown},
        eventProp{"KeyUp", kRead, &keyUp},
        eventProp{"TextInput", kRead, &textInputEvent},
        eventProp{"MouseMoved", kRead, &mouseMoved},
        eventProp{"MouseDown", kRead, &mouseDown},
        eventProp{"MouseUp", kRead, &mouseUp},
        eventProp{"MouseWheel", kRead, &mouseWheel},
        eventProp{"MouseEntered", kRead, &mouseEntered},
        eventProp{"MouseLeft", kRead, &mouseLeft},
        eventProp{"MenuClicked", kRead, &menuClicked},
        eventProp{"FileDropped", kRead, &fileDropped},
        eventProp{"TouchDown", kRead, &touchDown},
        eventProp{"TouchMoved", kRead, &touchMoved},
        eventProp{"TouchUp", kRead, &touchUp},
        eventProp{"PenDown", kRead, &penDown},
        eventProp{"PenMoved", kRead, &penMoved},
        eventProp{"PenUp", kRead, &penUp},
        eventProp{"ContextMenuClicked", kRead, &contextMenuClicked},
        eventProp{"ContextMenuClosed", kRead, &contextMenuClosed},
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
    environmentContext* ctx
) {
    if (handler.main)
        Logger::Log("Window:BindOnClose replaced an existing handler", "Warn");

    clearCloseHandler();
    handler = {main, ref, ctx};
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
    lua_setthreaddata(th, handler.ctx);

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
    w.setCloseHandler(
        lua_mainthread(L), lua_ref(L, 2), luau::internContext(L)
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
    bool atMouse = lua_isnoneornil(L, 3) && lua_isnoneornil(L, 4);
    double x = atMouse ? 0 : luaL_checknumber(L, 3);
    double y = atMouse ? 0 : luaL_checknumber(L, 4);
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
    w.win.showContextMenu(
        parsed, static_cast<float>(x), static_cast<float>(y)
    );
    return 0;
}

int WindowObject::lIsKeyDown(lua_State* L) {
    WindowObject& w = self(L);
    lua_pushboolean(L, w.win.keyDown(luaL_checkstring(L, 2)));
    return 1;
}

int WindowObject::lIsMouseDown(lua_State* L) {
    WindowObject& w = self(L);
    lua_pushboolean(L, w.win.mouseButtonDown(luaL_checkstring(L, 2)));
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

int WindowObject::lNew(lua_State* L) {
    if (!factory)
        luaL_error(L, "Window.new is not available");

    // Window.new(...)와 Window:new(...) 둘 다 허용
    int base = lua_type(L, 1) == LUA_TTABLE ? 2 : 1;

    // luaL_error 금지: Spec의 std::string 소멸자가 건너뛰어짐
    const char* title =
        lua_isnoneornil(L, base) ? "Window" : luaL_checkstring(L, base);
    int width = luaL_optinteger(L, base + 1, 800);
    int height = luaL_optinteger(L, base + 2, 600);
    if (width <= 0 || height <= 0)
        luaL_error(L, "Window size must be greater than 0");

    WindowObject& created = factory(Spec{title, width, height});
    luau::pushObject(L, created.info());
    return 1;
}

void WindowObject::registerLibrary(lua_State* L) {
    static constexpr funcRegInfo kMethods[] = {
        {"new", SecurityType::eDefault, lNew},
    };

    luau::registerLibrary(L, libRegInfo{"Window", kMethods});
}
