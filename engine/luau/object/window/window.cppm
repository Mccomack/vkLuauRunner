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

import std;

export namespace luau::object {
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
    };

    class WindowObject {
       public:
        using Clock = TaskScheduler::Clock;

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

        Event resized;
        Event moved;
        Event focusChanged;
        Event closed;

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

       public:
        explicit WindowObject(LuauWindow& window);
        ~WindowObject();

        WindowObject(const WindowObject&) = delete;
        WindowObject& operator=(const WindowObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        void setOnClose(std::function<void()> fn) { onClose = std::move(fn); }

        void setCloseTimeout(Clock::duration d) { closeTimeout = d; }

        void requestClose(bool force = false);

        bool closeHandlerBound() const { return handler.main != nullptr; }
        bool closePending() const { return pending != nullptr; }

        void notifyResized(int w, int h) { resized.fire(w, h); }
        void notifyMoved(int px, int py) { moved.fire(px, py); }
        void notifyFocusChanged(bool f) { focusChanged.fire(f); }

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
    };

    regInfo.events = {
        eventProp{"Resized", kRead, &resized},
        eventProp{"Moved", kRead, &moved},
        eventProp{"FocusChanged", kRead, &focusChanged},
        eventProp{"Closed", kRead, &closed},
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

    if (onClose)
        onClose();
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
