module;
#include <lua.h>
#include <lualib.h>

export module luau:object.instance.window;
import :common;
import :object.registry;
import :object.window;
import :object.instance.values;
import :object.instance.core;
import :object.instance.proxy;
import :object.instance.clone;
import ui;

import std;

namespace luau::instance {
    inline constexpr ClassInfo kWindowClass{.name = "Window"};

    // Instance.new가 창 생성 때 쓰는 속성. 나머지는 만든 뒤 적용
    inline constexpr std::string_view kCreationProps[] =
        {"Title", "Size", "Visible"};

    // w의 Window Instance. 없으면 만듦
    Inst& adoptWindow(Context& c, WindowObject& w);
    // props는 속성 테이블 인덱스, 없으면 0. Instance를 쌓음
    Inst& createWindow(lua_State* L, int props);
    // BindOnClose를 거치지 않고 닫음. 이미 닫혔으면 아무것도 안 함
    void destroyWindow(Inst& i);
    // Instance를 쌓음. 실패하면 새 창을 닫고 스크립트 오류
    int cloneWindow(lua_State* L, Inst& src);
    // 인덱스 2의 키로 창 멤버를 읽어 쌓음
    int indexWindow(lua_State* L, Inst& i);
    // 인덱스 2, 3의 키와 값을 창에 씀. 값이 바뀌면 Changed
    int setWindowMember(lua_State* L, Inst& i, std::string_view key);
    const luau::objRegInfo* resolveWindow(lua_State* L, int idx);
}

namespace {
    using luau::instance::Inst;

    // CursorVisible은 앱 전체라 제외. Mode는 크기, 위치 뒤에
    constexpr const char* kCopiedProps[] = {
        "MinSize",
        "Position",
        "Resizable",
        "AlwaysOnTop",
        "Opacity",
        "FpsLimit",
        "TextInputEnabled",
        "RelativeMouse",
        "Mode",
    };

    luau::object::WindowObject& liveWindow(lua_State* L, Inst& i) {
        if (!i.window)
            luaL_error(L, "window has been closed");
        return *i.window;
    }

    // 인자: 원본, 사본 Window Instance
    int copyWindow(lua_State* L) {
        Inst& src = *luau::instance::toInst(L, 1);
        Inst& dst = *luau::instance::toInst(L, 2);
        luau::pushObject(L, src.window->info());
        luau::pushObject(L, dst.window->info());
        for (const char* key : kCopiedProps) {
            lua_getfield(L, 3, key);
            lua_setfield(L, 4, key);
        }

        dst.name = src.name;
        std::vector<Inst*> kids = src.children;
        for (Inst* k : kids)
            luau::instance::setParent(
                luau::instance::cloneInto(*k, nullptr), &dst
            );

        src.window->copyMenuTo(*dst.window);
        return 0;
    }
}

namespace luau::instance {
    Inst& adoptWindow(Context& c, WindowObject& w) {
        for (auto& [id, owned] : c.insts)
            if (owned->window == &w && (!owned->destroyed || w.guiClosed()))
                return *owned;
        Inst& i = newInst(c, Class::Window);
        i.window = &w;
        // 닫힌 창의 닫기 훅은 다시 불리지 않음
        if (w.guiClosed())
            destroyInst(i);
        else
            watchWindow(c, &w);
        return i;
    }

    Inst& createWindow(lua_State* L, int props) {
        const char* title = "Window";
        ui::Vec2 size{800, 600};
        bool visible = true;
        if (props) {
            // 문자열은 창을 만들 때까지 스택에 둠
            if (lua_rawgetfield(L, props, "Title") != LUA_TNIL) {
                if (lua_type(L, -1) != LUA_TSTRING)
                    luaL_error(L, "Title must be a string");
                title = lua_tostring(L, -1);
            }
            if (lua_rawgetfield(L, props, "Size") != LUA_TNIL)
                size = luau::object::checkVector2(L, lua_gettop(L));
            lua_pop(L, 1);
            if (lua_rawgetfield(L, props, "Visible") != LUA_TNIL)
                visible = checkBool(L, lua_gettop(L));
            lua_pop(L, 1);
        }

        auto [width, height] = WindowObject::checkSize(size);
        WindowObject& w = WindowObject::create(
            WindowObject::Spec{title, width, height, visible}
        );
        Inst& i = adoptWindow(contextFor(L), w);
        pushInst(L, i);
        return i;
    }

    void destroyWindow(Inst& i) {
        if (i.destroyed)
            return;
        if (i.window)
            i.window->requestClose(true);
        destroyInst(i);
    }

    int cloneWindow(lua_State* L, Inst& src) {
        lua_settop(L, 1);
        luau::pushObject(L, liveWindow(L, src).info());
        lua_getfield(L, 2, "Title");
        lua_getfield(L, 2, "Size");
        lua_getfield(L, 2, "Visible");

        ui::Vec2 size = luau::object::checkVector2(L, 4);
        std::pair<int, int> pixels{
            WindowObject::Spec{}.width, WindowObject::Spec{}.height
        };
        try {
            pixels = WindowObject::checkSize(size);
        } catch (const std::invalid_argument&) {
            // 최소화된 창은 크기가 0으로 읽히는 플랫폼이 있음
        }
        auto [width, height] = pixels;
        WindowObject& w = WindowObject::create(
            WindowObject::Spec{
                lua_tostring(L, 3), width, height, lua_toboolean(L, 5) != 0
            }
        );
        Inst& dst = adoptWindow(*src.ctx, w);
        pushInst(L, dst);

        lua_pushcfunction(L, copyWindow, "Clone");
        lua_pushvalue(L, 1);
        lua_pushvalue(L, 6);
        if (lua_pcall(L, 2, 0, 0) != LUA_OK) {
            destroyWindow(dst);
            lua_error(L);
        }
        return 1;
    }

    int indexWindow(lua_State* L, Inst& i) {
        lua_settop(L, 2);
        luau::pushObject(L, liveWindow(L, i).info());
        lua_pushvalue(L, 2);
        lua_gettable(L, 3);
        return 1;
    }

    // 사용자 조작으로 바뀐 값은 여기를 거치지 않아 Changed가 없음
    int setWindowMember(lua_State* L, Inst& i, std::string_view key) {
        lua_settop(L, 3);
        luau::pushObject(L, liveWindow(L, i).info());
        lua_pushvalue(L, 2);
        lua_gettable(L, 4);
        lua_pushvalue(L, 2);
        lua_pushvalue(L, 3);
        lua_settable(L, 4);
        lua_pushvalue(L, 2);
        lua_gettable(L, 4);
        if (!lua_equal(L, 5, 6))
            i.changed.fire(key);
        return 0;
    }

    const luau::objRegInfo* resolveWindow(lua_State* L, int idx) {
        Inst* i = toInst(L, idx);
        return i && i->window ? &i->window->info() : nullptr;
    }
}
