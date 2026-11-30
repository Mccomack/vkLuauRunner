module;
#include <lua.h>
#include <lualib.h>

export module luau:object.clipboard;
import :common;
import :object.event;
import :object.registry;

import std;

export namespace luau::object {
    struct ClipboardImage {
        int width = 0;
        int height = 0;
        // RGBA8, 위 줄부터
        std::string pixels;
    };

    constexpr int kMaxClipboardImageSide = 16384;
    constexpr std::size_t kMaxClipboardImageBytes = 256u * 1024 * 1024;

    // 규칙에 어긋나면 std::invalid_argument
    void validateClipboardImage(double width, double height, std::size_t bytes);

    class LuauClipboard {
       public:
        virtual ~LuauClipboard() = default;

        virtual bool hasText() const = 0;
        virtual std::string text() const = 0;
        virtual void setText(const std::string& text) = 0;
        virtual void clear() = 0;

        // 읽을 수 있는 이미지가 없으면 nullopt
        virtual std::optional<ClipboardImage> image() const = 0;
        // 크기는 validateClipboardImage를 통과한 값
        virtual void setImage(ClipboardImage image) = 0;

        // MIME 형식 이름
        virtual std::vector<std::string> formats() const = 0;
    };

    class ClipboardObject {
       private:
        LuauClipboard& clipboard;

        Event changed;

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
        explicit ClipboardObject(LuauClipboard& impl);

        ClipboardObject(const ClipboardObject&) = delete;
        ClipboardObject& operator=(const ClipboardObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        void notifyChanged() { changed.fire(); }
    };
}

using luau::object::ClipboardObject;

void luau::object::validateClipboardImage(
    double width,
    double height,
    std::size_t bytes
) {
    auto side = [](double v, const char* name) {
        if (v != std::trunc(v) || v < 1 || v > kMaxClipboardImageSide)
            throw std::invalid_argument(std::format(
                "{} must be an integer between 1 and {}",
                name,
                kMaxClipboardImageSide
            ));
    };
    side(width, "width");
    side(height, "height");

    auto expected = static_cast<std::size_t>(width) *
                    static_cast<std::size_t>(height) * 4;
    if (expected > kMaxClipboardImageBytes)
        throw std::invalid_argument(std::format(
            "image is larger than {} bytes", kMaxClipboardImageBytes
        ));
    if (bytes != expected)
        throw std::invalid_argument(std::format(
            "pixels must be width * height * 4 = {} bytes, got {}",
            expected,
            bytes
        ));
}

ClipboardObject::ClipboardObject(LuauClipboard& impl)
    : clipboard(impl) {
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
        eventProp{"Changed", kLevel, &changed},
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

    // 큰 버퍼를 복사하기 전에 검증
    validateClipboardImage(width, height, len);

    obj.clipboard.setImage(ClipboardImage{
        static_cast<int>(width),
        static_cast<int>(height),
        std::string(pixels, len),
    });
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
