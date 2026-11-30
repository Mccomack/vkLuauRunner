module;
#include <lua.h>
#include <lualib.h>

export module luau:object.app;
import :common;
import :object.event;
import :object.registry;
import projinfo;
import osinfo;
import property;

import std;

export namespace luau::object {
    struct DisplayInfo {
        int id = 0;
        std::string name;
        // 논리 좌표
        int x = 0, y = 0, width = 0, height = 0;
        int usableX = 0, usableY = 0, usableWidth = 0, usableHeight = 0;
        float refreshRate = 0;
        // 콘텐츠 배율 (HiDPI)
        float scale = 1;
        bool primary = false;
    };

    class LuauApp {
       public:
        virtual ~LuauApp() = default;

        // 모든 창을 BindOnClose 없이 닫고 종료
        virtual void quit() = 0;

        virtual std::vector<DisplayInfo> displays() const = 0;

        virtual std::string clipboard() const = 0;
        virtual void setClipboard(const std::string& text) = 0;

        // "Light", "Dark", "Unknown"
        virtual std::string theme() const = 0;

        virtual int fps() const = 0;
        // 직전 프레임 간격(초)
        virtual double deltaTime() const = 0;

        virtual std::vector<std::string> args() const = 0;
        virtual std::string dataPath() const = 0;

        // macOS 앱 메뉴의 About 제목. nullopt면 기본 동작. 앱 메뉴 없으면 false
        virtual bool setAboutMenuItem(const std::optional<std::string>& title) {
            (void)title;
            return false;
        }
    };

    class AppObject {
       private:
        LuauApp& app;

        Property<std::string> name;
        Property<std::string> version;
        Property<std::string> gitHash;
        Property<bool> debug;
        Property<std::string> dataPath;
        Property<std::string> theme;
        Property<std::string> clipboard;
        Property<int> fps;
        Property<double> deltaTime;

        Event frame;
        Event themeChanged;
        Event aboutMenuClicked;

        objRegInfo regInfo;

        static AppObject& self(lua_State* L) {
            return *static_cast<AppObject*>(checkObjectInstance(L, 1, "App"));
        }

        static int lQuit(lua_State* L);
        static int lGetDisplays(lua_State* L);
        static int lGetArgs(lua_State* L);
        static int lSetAboutMenuItem(lua_State* L);

       public:
        explicit AppObject(LuauApp& impl);
        ~AppObject();

        AppObject(const AppObject&) = delete;
        AppObject& operator=(const AppObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        void notifyFrame(double dt) { frame.fire(dt); }
        void notifyThemeChanged(std::string_view t) { themeChanged.fire(t); }
        void notifyAboutMenuClicked() { aboutMenuClicked.fire(); }
    };
}

using luau::object::AppObject;

AppObject::AppObject(LuauApp& impl)
    : app(impl) {
    name.bindGet([](const std::string&) { return std::string(project::name); });
    version.bindGet([](const std::string&) { return project::version; });
    gitHash.bindGet([](const std::string&) { return project::gitHash; });
    debug.bindGet([](const bool&) { return project::isDebugBuild; });
    dataPath.bindGet([this](const std::string&) { return app.dataPath(); });
    theme.bindGet([this](const std::string&) { return app.theme(); });

    clipboard.bindGet([this](const std::string&) { return app.clipboard(); });
    clipboard.bindSet([this](const std::string&, const std::string& req) {
        app.setClipboard(req);
        return req;
    });

    fps.bindGet([this](const int&) { return app.fps(); });
    deltaTime.bindGet([this](const double&) { return app.deltaTime(); });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eDefault;

    regInfo.name = "App";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"Quit", kWrite, lQuit},
        funcRegInfo{"GetDisplays", kRead, lGetDisplays},
        funcRegInfo{"GetArgs", kRead, lGetArgs},
        funcRegInfo{"SetAboutMenuItem", kWrite, lSetAboutMenuItem},
    };

    regInfo.properties = {
        prop<std::string>{"Name", kRead, kWrite, &name, true},
        prop<std::string>{"Version", kRead, kWrite, &version, true},
        prop<std::string>{"GitHash", kRead, kWrite, &gitHash, true},
        prop<bool>{"IsDebug", kRead, kWrite, &debug, true},
        prop<std::string>{"DataPath", kRead, kWrite, &dataPath, true},
        prop<std::string>{"Theme", kRead, kWrite, &theme, true},
        prop<std::string>{"Clipboard", kWrite, kWrite, &clipboard},
        prop<int>{"Fps", kRead, kWrite, &fps, true},
        prop<double>{"DeltaTime", kRead, kWrite, &deltaTime, true},
    };

    regInfo.events = {
        eventProp{"Frame", kRead, &frame},
        eventProp{"ThemeChanged", kRead, &themeChanged},
        eventProp{"AboutMenuClicked", kRead, &aboutMenuClicked},
    };
}

AppObject::~AppObject() = default;

int AppObject::lQuit(lua_State* L) {
    self(L).app.quit();
    return 0;
}

namespace {
    void setInt(lua_State* L, const char* key, int v) {
        lua_pushinteger(L, v);
        lua_setfield(L, -2, key);
    }
}

int AppObject::lGetDisplays(lua_State* L) {
    std::vector<luau::object::DisplayInfo> list = self(L).app.displays();

    lua_createtable(L, static_cast<int>(list.size()), 0);
    int i = 1;
    for (const auto& d : list) {
        lua_createtable(L, 0, 12);
        setInt(L, "Id", d.id);
        lua_pushlstring(L, d.name.data(), d.name.size());
        lua_setfield(L, -2, "Name");
        setInt(L, "X", d.x);
        setInt(L, "Y", d.y);
        setInt(L, "Width", d.width);
        setInt(L, "Height", d.height);
        setInt(L, "UsableX", d.usableX);
        setInt(L, "UsableY", d.usableY);
        setInt(L, "UsableWidth", d.usableWidth);
        setInt(L, "UsableHeight", d.usableHeight);
        lua_pushnumber(L, d.refreshRate);
        lua_setfield(L, -2, "RefreshRate");
        lua_pushnumber(L, d.scale);
        lua_setfield(L, -2, "Scale");
        lua_pushboolean(L, d.primary);
        lua_setfield(L, -2, "Primary");
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int AppObject::lGetArgs(lua_State* L) {
    std::vector<std::string> list = self(L).app.args();

    lua_createtable(L, static_cast<int>(list.size()), 0);
    int i = 1;
    for (const auto& a : list) {
        lua_pushlstring(L, a.data(), a.size());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int AppObject::lSetAboutMenuItem(lua_State* L) {
    AppObject& a = self(L);

    if (lua_isnoneornil(L, 2)) {
        lua_pushboolean(L, a.app.setAboutMenuItem(std::nullopt));
        return 1;
    }

    size_t len;
    const char* raw = luaL_checklstring(L, 2, &len);
    if (len == 0)
        luaL_error(L, "the About menu item needs a title");

    bool supported = a.app.setAboutMenuItem(std::string(raw, len));
    lua_pushboolean(L, supported);
    return 1;
}
