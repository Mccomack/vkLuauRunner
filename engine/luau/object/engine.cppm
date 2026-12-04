module;
#include <lua.h>
#include <lualib.h>

export module luau:object.engine;
import :common;
import :object.event;
import :object.instance.values;
import :object.registry;
import :service;
import projinfo;
import ui;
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

    class LuauEngine {
       public:
        virtual ~LuauEngine() = default;

        // 모든 창을 BindOnClose 없이 닫고 종료
        virtual void quit() = 0;

        virtual std::vector<DisplayInfo> displays() const = 0;

        virtual std::string clipboard() const = 0;
        virtual void setClipboard(const std::string& text) = 0;

        virtual Theme theme() const = 0;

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

    class EngineObject {
       private:
        LuauEngine* backend = nullptr;

        // service::kServices와 같은 순서. 비면 아직 없는 서비스
        std::array<const objRegInfo*, std::size(service::kServices)> services{};

        Property<std::string> name;
        Property<std::string> version;
        Property<std::string> gitHash;
        Property<bool> debug;
        Property<std::string> dataPath;
        Property<EnumItem> theme{toEnumItem(Theme::Unknown)};
        Property<std::string> clipboard;
        Property<double> deltaTime;

        Event frame;
        Event themeChanged;
        Event aboutMenuClicked;

        objRegInfo regInfo;

        // 백엔드가 없으면 std::runtime_error
        LuauEngine& app() const;

        static EngineObject& self(lua_State* L) {
            return *static_cast<EngineObject*>(
                checkObjectInstance(L, 1, "Engine")
            );
        }

        static int lGetService(lua_State* L);
        static int lQuit(lua_State* L);
        static int lGetDisplays(lua_State* L);
        static int lGetArgs(lua_State* L);
        static int lSetAboutMenuItem(lua_State* L);

       public:
        EngineObject();

        EngineObject(const EngineObject&) = delete;
        EngineObject& operator=(const EngineObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        // 모르는 이름은 std::invalid_argument. info는 State보다 오래 살아야 함
        void addService(const objRegInfo& info);
        // nullptr이면 해제. backend는 State보다 오래 살아야 함
        void setBackend(LuauEngine* b) { backend = b; }

        void notifyFrame(double dt) { frame.fire(dt); }
        void notifyThemeChanged(Theme t) { themeChanged.fire(t); }
        void notifyAboutMenuClicked() { aboutMenuClicked.fire(); }
    };

    // State 수명. 처음 부를 때 만듦
    EngineObject& engine(lua_State* L);

    // 전역 표가 잠기기 전에
    void registerEngine(lua_State* L);

    // info는 State보다 오래 살아야 함. engine이 없으면 등록
    void addService(lua_State* L, const objRegInfo& info);
}

using luau::object::EngineObject;

namespace {
    constexpr const char* kEngineKey = "__vkluau_engine";

    const luau::service::Requirement* findService(std::string_view name) {
        for (const luau::service::Requirement& r : luau::service::kServices)
            if (r.name == name)
                return &r;
        return nullptr;
    }

    void setInt(lua_State* L, const char* key, int v) {
        lua_pushinteger(L, v);
        lua_setfield(L, -2, key);
    }

    void setVector2(lua_State* L, const char* key, int x, int y) {
        luau::object::pushVector2(
            L, {static_cast<float>(x), static_cast<float>(y)}
        );
        lua_setfield(L, -2, key);
    }
}

EngineObject::EngineObject() {
    name.bindGet([](const std::string&) { return std::string(project::name); });
    version.bindGet([](const std::string&) { return project::version; });
    gitHash.bindGet([](const std::string&) { return project::gitHash; });
    debug.bindGet([](const bool&) { return project::isDebugBuild; });
    dataPath.bindGet([this](const std::string&) { return app().dataPath(); });
    theme.bindGet([this](const EnumItem&) {
        return toEnumItem(app().theme());
    });

    clipboard.bindGet([this](const std::string&) { return app().clipboard(); });
    clipboard.bindSet([this](const std::string&, const std::string& req) {
        app().setClipboard(req);
        return req;
    });

    deltaTime.bindGet([this](const double&) { return app().deltaTime(); });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eDefault;

    regInfo.name = "Engine";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"GetService", kRead, lGetService},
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
        prop<EnumItem>{"Theme", kRead, kWrite, &theme, true},
        prop<std::string>{"Clipboard", kWrite, kWrite, &clipboard},
        prop<double>{"DeltaTime", kRead, kWrite, &deltaTime, true},
    };

    regInfo.events = {
        eventProp{"Frame", kRead, &frame},
        eventProp{"ThemeChanged", kRead, &themeChanged},
        eventProp{"AboutMenuClicked", kRead, &aboutMenuClicked},
    };

    addService(service::logInfo());
}

luau::object::LuauEngine& EngineObject::app() const {
    if (!backend)
        throw std::runtime_error("engine has no app backend");
    return *backend;
}

void EngineObject::addService(const objRegInfo& info) {
    const service::Requirement* r = findService(info.name);
    if (!r)
        throw std::invalid_argument("unknown service: " + info.name);
    services[r - std::begin(service::kServices)] = &info;
}

// 서비스마다 userdata 하나: 레지스트리[&engine][이름]에 보관
int EngineObject::lGetService(lua_State* L) {
    EngineObject& e = self(L);
    std::size_t len = 0;
    const char* name = luaL_checklstring(L, 2, &len);

    const service::Requirement* r = findService({name, len});
    if (!r)
        luaL_argerror(
            L, 2, lua_pushfstring(L, "unknown service '%s'", name)
        );

    if (!canAccess(L, r->level, r->cap)) {
        auto* env = static_cast<environmentContext*>(lua_getthreaddata(L));
        std::string_view perm = capabilityName(r->cap);
        luaL_error(
            L,
            "Cannot get service '%s'. required level: %d, current level: "
            "%d. %s%s%s",
            name,
            static_cast<int>(r->level),
            env ? static_cast<int>(env->secType) : 0,
            perm.empty() ? "" : "permission: \"",
            perm.empty() ? "" : perm.data(),
            perm.empty() ? "" : "\""
        );
    }

    const objRegInfo* info = e.services[r - std::begin(service::kServices)];
    if (!info)
        luaL_error(L, "service '%s' is not available", name);

    lua_pushlightuserdata(L, &e);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushlightuserdata(L, &e);
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_REGISTRYINDEX);
    }

    lua_pushvalue(L, 2);
    lua_rawget(L, -2);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        pushObject(L, *info);
        lua_pushvalue(L, 2);
        lua_pushvalue(L, -2);
        lua_rawset(L, -4);
    }
    return 1;
}

int EngineObject::lQuit(lua_State* L) {
    self(L).app().quit();
    return 0;
}

int EngineObject::lGetDisplays(lua_State* L) {
    std::vector<luau::object::DisplayInfo> list = self(L).app().displays();

    lua_createtable(L, static_cast<int>(list.size()), 0);
    int i = 1;
    for (const auto& d : list) {
        lua_createtable(L, 0, 9);
        setInt(L, "Id", d.id);
        lua_pushlstring(L, d.name.data(), d.name.size());
        lua_setfield(L, -2, "Name");
        setVector2(L, "Position", d.x, d.y);
        setVector2(L, "Size", d.width, d.height);
        setVector2(L, "UsablePosition", d.usableX, d.usableY);
        setVector2(L, "UsableSize", d.usableWidth, d.usableHeight);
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

int EngineObject::lGetArgs(lua_State* L) {
    std::vector<std::string> list = self(L).app().args();

    lua_createtable(L, static_cast<int>(list.size()), 0);
    int i = 1;
    for (const auto& a : list) {
        lua_pushlstring(L, a.data(), a.size());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int EngineObject::lSetAboutMenuItem(lua_State* L) {
    LuauEngine& a = self(L).app();

    if (lua_isnoneornil(L, 2)) {
        lua_pushboolean(L, a.setAboutMenuItem(std::nullopt));
        return 1;
    }

    size_t len;
    const char* raw = luaL_checklstring(L, 2, &len);
    if (len == 0)
        luaL_error(L, "the About menu item needs a title");

    bool supported = a.setAboutMenuItem(std::string(raw, len));
    lua_pushboolean(L, supported);
    return 1;
}

EngineObject& luau::object::engine(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, kEngineKey);
    auto** found = static_cast<EngineObject**>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    if (found)
        return **found;

    // 생성이 던져도 소멸자가 안전하도록 포인터 칸을 먼저 비움
    void* mem = lua_newuserdatadtor(
        L, sizeof(EngineObject*), [](lua_State*, void* slot) {
            delete *static_cast<EngineObject**>(slot);
        }
    );
    auto** slot = static_cast<EngineObject**>(mem);
    *slot = nullptr;
    *slot = new EngineObject;
    lua_setfield(L, LUA_REGISTRYINDEX, kEngineKey);
    return **slot;
}

void luau::object::registerEngine(lua_State* L) {
    luau::markMutableGlobal("engine");
    luau::pushObject(L, engine(L).info());
    lua_setglobal(L, "engine");
}

void luau::object::addService(lua_State* L, const objRegInfo& info) {
    engine(L).addService(info);

    lua_getglobal(L, "engine");
    bool missing = lua_isnil(L, -1);
    lua_pop(L, 1);
    if (missing)
        registerEngine(L);
}
