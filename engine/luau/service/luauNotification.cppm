module;
#include <lua.h>
#include <lualib.h>

export module luau:service.luauNotification;
import :common;
import :object.event;
import :object.registry;
import :service.notification;
import property;
import notify;
import signal_safe;

import std;

export namespace luau::object {
    class NotificationObject : public Notification {
       private:
        Property<bool> supported;

        Event clickedEvent;
        Event closedEvent;

        // Event보다 먼저 끊기도록 뒤에 선언
        SafeSignal<int>::Connection clickedLink = relay(clicked, clickedEvent);
        SafeSignal<int>::Connection closedLink = relay(closed, closedEvent);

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

        const objRegInfo& info() const { return regInfo; }
    };
}

using luau::object::NotificationObject;

NotificationObject::NotificationObject(notify::Center& c)
    : Notification(c) {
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
        eventProp{"Clicked", kRead, &clickedEvent},
        eventProp{"Closed", kRead, &closedEvent},
    };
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
            throw std::invalid_argument(
                "notification Silent must be a boolean"
            );
        notice.silent = silent;
    }

    int id = n.center.show(notice);
    lua_pushinteger(L, id);
    return 1;
}

int NotificationObject::lClose(lua_State* L) {
    NotificationObject& n = self(L);
    int id = luaL_checkinteger(L, 2);

    n.close(id);
    return 0;
}
