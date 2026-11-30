module;
#include <lua.h>
#include <lualib.h>

export module luau:object.notification;
import :common;
import :object.event;
import :object.registry;
import property;
import notify;

import std;

export namespace luau::object {
    class NotificationObject {
       private:
        notify::Center& center;

        Property<bool> supported;

        Event clicked;
        Event closed;

        objRegInfo regInfo;

        static NotificationObject& self(lua_State* L) {
            return *static_cast<NotificationObject*>(
                checkObjectInstance(L, 1, "Notification")
            );
        }

        static int lShow(lua_State* L);
        static int lClose(lua_State* L);

       public:
        explicit NotificationObject(notify::Center& c);

        NotificationObject(const NotificationObject&) = delete;
        NotificationObject& operator=(const NotificationObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        // 백엔드가 알린 사건. 열린 알림마다 한 번만 스크립트에 전달
        void notifyEvent(int id, notify::EventKind kind);
    };
}

using luau::object::NotificationObject;

NotificationObject::NotificationObject(notify::Center& c)
    : center(c) {
    supported.bindGet([this](const bool&) { return center.supported(); });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eDefault;

    regInfo.name = "Notification";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"Show", kWrite, lShow},
        funcRegInfo{"Close", kWrite, lClose},
    };

    regInfo.properties = {
        prop<bool>{"Supported", kRead, kWrite, &supported, true},
    };

    regInfo.events = {
        eventProp{"Clicked", kRead, &clicked},
        eventProp{"Closed", kRead, &closed},
    };
}

void NotificationObject::notifyEvent(int id, notify::EventKind kind) {
    if (!center.resolve(id))
        return;

    if (kind == notify::EventKind::Clicked)
        clicked.fire(id);
    else
        closed.fire(id);
}

namespace {
    std::string checkText(lua_State* L, int idx, const char* what) {
        if (lua_type(L, idx) != LUA_TSTRING)
            throw std::invalid_argument(
                std::format("notification {} must be a string", what)
            );
        std::size_t len;
        const char* s = lua_tolstring(L, idx, &len);
        return std::string(s, len);
    }
}

int NotificationObject::lShow(lua_State* L) {
    NotificationObject& n = self(L);

    notify::Notice notice;
    notice.title = checkText(L, 2, "title");
    if (!lua_isnoneornil(L, 3))
        notice.body = checkText(L, 3, "body");

    if (!lua_isnoneornil(L, 4)) {
        if (lua_type(L, 4) != LUA_TTABLE)
            throw std::invalid_argument("notification options must be a table");

        lua_getfield(L, 4, "Subtitle");
        if (!lua_isnil(L, -1)) {
            try {
                notice.subtitle = checkText(L, -1, "Subtitle");
            } catch (...) {
                lua_pop(L, 1);
                throw;
            }
        }
        lua_pop(L, 1);

        lua_getfield(L, 4, "Silent");
        int type = lua_type(L, -1);
        bool silent = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        if (type != LUA_TNIL && type != LUA_TBOOLEAN)
            throw std::invalid_argument("notification Silent must be a boolean");
        notice.silent = silent;
    }

    int id = n.center.show(notice);
    lua_pushinteger(L, id);
    return 1;
}

int NotificationObject::lClose(lua_State* L) {
    NotificationObject& n = self(L);
    int id = luaL_checkinteger(L, 2);

    if (n.center.close(id))
        n.closed.fire(id);
    return 0;
}
