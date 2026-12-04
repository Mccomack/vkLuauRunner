module;
#include <lua.h>
#include <lualib.h>

export module luau:service.luauClipboard;
import :common;
import :object.event;
import :object.registry;
import :service.clipboard;
import signal_safe;

import std;

export namespace luau::object {
    class ClipboardObject : public Clipboard {
       private:
        Event changedEvent;
        // Event보다 먼저 끊기도록 뒤에 선언
        SafeSignal<>::Connection changedLink = relay(changed, changedEvent);

        objRegInfo regInfo;

        static ClipboardObject& self(lua_State* L) {
            return *static_cast<ClipboardObject*>(
                checkObjectInstance(L, 1, "Clipboard")
            );
        }

        static int lHasText(lua_State* L);
        static int lGetText(lua_State* L);
        static int lSetText(lua_State* L);
        static int lClear(lua_State* L);
        static int lGetImage(lua_State* L);
        static int lSetImage(lua_State* L);
        static int lGetFormats(lua_State* L);

       public:
        explicit ClipboardObject(ClipboardBackend& impl);

        const objRegInfo& info() const { return regInfo; }
    };
}

using luau::object::ClipboardObject;

ClipboardObject::ClipboardObject(ClipboardBackend& impl)
    : Clipboard(impl) {
    constexpr SecurityType kLevel = SecurityType::eDefault;

    regInfo.name = "Clipboard";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"HasText", kLevel, lHasText},
        funcRegInfo{"GetText", kLevel, lGetText},
        funcRegInfo{"SetText", kLevel, lSetText},
        funcRegInfo{"Clear", kLevel, lClear},
        funcRegInfo{"GetImage", kLevel, lGetImage},
        funcRegInfo{"SetImage", kLevel, lSetImage},
        funcRegInfo{"GetFormats", kLevel, lGetFormats},
    };

    regInfo.events = {
        eventProp{"Changed", kLevel, &changedEvent},
    };
}

int ClipboardObject::lHasText(lua_State* L) {
    lua_pushboolean(L, self(L).clipboard.hasText());
    return 1;
}

int ClipboardObject::lGetText(lua_State* L) {
    std::string text = self(L).clipboard.text();
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int ClipboardObject::lSetText(lua_State* L) {
    ClipboardObject& obj = self(L);
    std::size_t len = 0;
    const char* s = luaL_checklstring(L, 2, &len);
    obj.clipboard.setText(std::string(s, len));
    return 0;
}

int ClipboardObject::lClear(lua_State* L) {
    self(L).clipboard.clear();
    return 0;
}

int ClipboardObject::lGetImage(lua_State* L) {
    std::optional<ClipboardImage> img = self(L).clipboard.image();
    if (!img) {
        lua_pushnil(L);
        return 1;
    }

    lua_createtable(L, 0, 3);
    lua_pushinteger(L, img->width);
    lua_setfield(L, -2, "Width");
    lua_pushinteger(L, img->height);
    lua_setfield(L, -2, "Height");
    lua_pushlstring(L, img->pixels.data(), img->pixels.size());
    lua_setfield(L, -2, "Pixels");
    return 1;
}

int ClipboardObject::lSetImage(lua_State* L) {
    ClipboardObject& obj = self(L);
    double width = luaL_checknumber(L, 2);
    double height = luaL_checknumber(L, 3);
    std::size_t len = 0;
    const char* pixels = luaL_checklstring(L, 4, &len);

    obj.setImage(width, height, {pixels, len});
    return 0;
}

int ClipboardObject::lGetFormats(lua_State* L) {
    std::vector<std::string> list = self(L).clipboard.formats();

    lua_createtable(L, static_cast<int>(list.size()), 0);
    int i = 1;
    for (const std::string& f : list) {
        lua_pushlstring(L, f.data(), f.size());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}
