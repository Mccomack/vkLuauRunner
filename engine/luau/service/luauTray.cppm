module;
#include <lua.h>
#include <lualib.h>

export module luau:service.luauTray;
import :common;
import :object.event;
import :object.registry;
import :service.tray;
import property;
import menumodel;
import pngImage;
import signal_safe;
import vfs;

import std;

export namespace luau::object {
    class TrayObject : public Tray {
       private:
        Property<std::string> tooltipProp;
        Property<bool> isDestroyed;

        Event clickedEvent;
        Event menuClickedEvent;

        // Event보다 먼저 끊기도록 뒤에 선언
        SafeSignal<>::Connection clickedLink = relay(clicked, clickedEvent);
        SafeSignal<std::string, bool>::Connection menuClickedLink =
            relay(menuClicked, menuClickedEvent);

        objRegInfo regInfo;

        lua_State* owner = nullptr;

        static TrayObject& self(lua_State* L);

        static int lSetMenu(lua_State* L);
        static int lSetMenuItem(lua_State* L);
        static int lDestroy(lua_State* L);

       public:
        TrayObject(TrayBackend& impl, std::string initialTooltip = {});
        ~TrayObject();

        const objRegInfo& info() const { return regInfo; }

        // 이 State가 닫힐 때 트레이도 파괴
        void setOwner(lua_State* main) { owner = main; }
    };

    class TrayService {
       public:
        // 실패하면 예외, 스크립트에서 오류가 됨. 돌려준 객체는 State보다 오래
        // 살아야 함
        using Factory = std::function<TrayObject&(const Tray::Spec&)>;

       private:
        // 메인 스레드에서만 접근
        Factory factory;
        // 트레이 객체와 이름이 같아 구분용. 메인 스레드에서만 접근
        static inline std::vector<const void*> live;

        objRegInfo regInfo;

        static int lCreate(lua_State* L);

       public:
        explicit TrayService(Factory f = {});
        ~TrayService() { std::erase(live, this); }

        TrayService(const TrayService&) = delete;
        TrayService& operator=(const TrayService&) = delete;

        // State보다 오래 살아야 함
        const objRegInfo& info() const { return regInfo; }

        // 빈 함수면 Create는 오류. 팩토리가 쓰는 자원보다 먼저 비울 것
        void setFactory(Factory f) { factory = std::move(f); }

        static bool isService(const void* instance) {
            return std::ranges::contains(live, instance);
        }
    };
}

using luau::object::TrayObject;
using luau::object::TrayService;

TrayObject::TrayObject(TrayBackend& impl, std::string initialTooltip)
    : Tray(impl, std::move(initialTooltip)) {
    tooltipProp.bindGet([this](const std::string&) { return tooltip(); });
    tooltipProp.bindSet([this](const std::string&, const std::string& req) {
        setTooltip(req);
        return req;
    });
    isDestroyed.bindGet([this](const bool&) { return !isAlive(); });

    constexpr SecurityType kRead = SecurityType::eNone;
    constexpr SecurityType kWrite = SecurityType::eDefault;

    regInfo.name = "Tray";
    regInfo.instance = this;

    regInfo.methods = {
        funcRegInfo{"SetMenu", kWrite, lSetMenu},
        funcRegInfo{"SetMenuItem", kWrite, lSetMenuItem},
        funcRegInfo{"Destroy", kWrite, lDestroy},
    };

    regInfo.properties = {
        prop<std::string>{"Tooltip", kRead, kWrite, &tooltipProp},
        prop<bool>{"IsDestroyed", kRead, kWrite, &isDestroyed, true},
    };

    regInfo.events = {
        eventProp{"Clicked", kRead, &clickedEvent},
        eventProp{"MenuClicked", kRead, &menuClickedEvent},
    };

    addStateCloseHook(this, [this](lua_State* main) {
        if (owner == main)
            destroy();
    });
}

TrayObject::~TrayObject() {
    removeStateCloseHook(this);
}

TrayObject& TrayObject::self(lua_State* L) {
    void* instance = checkObjectInstance(L, 1, "Tray");
    if (TrayService::isService(instance))
        luaL_typeerror(L, 1, "Tray");
    return *static_cast<TrayObject*>(instance);
}

namespace {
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
            std::size_t len;
            const char* s = lua_tolstring(L, -1, &len);
            out = std::string(s, len);
        }
        lua_pop(L, 1);

        if (type != LUA_TSTRING && type != LUA_TNIL)
            throw std::invalid_argument(
                std::format("{}.{} must be a string", path, key)
            );
        if (out)
            Tray::checkText(std::format("{}.{}", path, key), *out);
        return out;
    }

    std::optional<bool> optBool(
        lua_State* L,
        int idx,
        const char* key,
        const std::string& path
    ) {
        lua_getfield(L, idx, key);
        int type = lua_type(L, -1);
        bool value = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);

        if (type == LUA_TNIL)
            return std::nullopt;
        if (type != LUA_TBOOLEAN)
            throw std::invalid_argument(
                std::format("{}.{} must be a boolean", path, key)
            );
        return value;
    }

    void parseEntries(
        lua_State* L,
        int idx,
        const std::string& path,
        int depth,
        std::size_t& count,
        std::vector<menu::Item>& out
    );

    // idx는 절대 인덱스
    menu::Item parseEntry(
        lua_State* L,
        int idx,
        const std::string& path,
        int depth,
        std::size_t& count
    ) {
        if (lua_type(L, idx) != LUA_TTABLE)
            throw std::invalid_argument(
                std::format("{} must be a table", path)
            );

        menu::Item item;
        if (optBool(L, idx, "Separator", path).value_or(false)) {
            item.kind = menu::Kind::Separator;
            return item;
        }

        item.title = optString(L, idx, "Title", path).value_or("");
        item.id = optString(L, idx, "Id", path).value_or("");
        item.enabled = optBool(L, idx, "Enabled", path).value_or(true);
        item.checked = optBool(L, idx, "Checked", path).value_or(false);
        bool check = optBool(L, idx, "Check", path).value_or(false);

        lua_getfield(L, idx, "Items");
        int type = lua_type(L, -1);
        if (type == LUA_TNIL) {
            lua_pop(L, 1);
            item.kind = check ? menu::Kind::Check : menu::Kind::Item;
            return item;
        }

        try {
            if (type != LUA_TTABLE)
                throw std::invalid_argument(
                    std::format("{}.Items must be a table", path)
                );
            if (depth + 1 >= Tray::kMaxMenuDepth)
                throw std::invalid_argument(
                    std::format("{}: tray menus nest too deeply", path)
                );
            if (!item.id.empty() || check)
                throw std::invalid_argument(
                    std::format(
                        "{}: a submenu cannot have an Id or Check", path
                    )
                );

            item.kind = menu::Kind::Submenu;
            parseEntries(
                L,
                lua_gettop(L),
                path + ".Items",
                depth + 1,
                count,
                item.children
            );
        } catch (...) {
            lua_pop(L, 1);
            throw;
        }
        lua_pop(L, 1);
        return item;
    }

    void parseEntries(
        lua_State* L,
        int idx,
        const std::string& path,
        int depth,
        std::size_t& count,
        std::vector<menu::Item>& out
    ) {
        int n = lua_objlen(L, idx);
        for (int i = 1; i <= n; i++) {
            if (++count > Tray::kMaxMenuEntries)
                throw std::invalid_argument(
                    "the tray menu has too many entries"
                );

            lua_rawgeti(L, idx, i);
            try {
                out.push_back(parseEntry(
                    L,
                    lua_gettop(L),
                    std::format("{}[{}]", path, i),
                    depth,
                    count
                ));
            } catch (...) {
                lua_pop(L, 1);
                throw;
            }
            lua_pop(L, 1);
        }
    }
}

int TrayObject::lSetMenu(lua_State* L) {
    TrayObject& t = self(L);

    if (lua_isnoneornil(L, 2)) {
        t.clearMenu();
        return 0;
    }
    if (lua_type(L, 2) != LUA_TTABLE)
        throw std::invalid_argument("Tray:SetMenu expects a table or nil");

    std::vector<menu::Item> items;
    std::size_t count = 0;
    parseEntries(L, 2, "menu", 0, count, items);
    t.setMenu(std::move(items));
    return 0;
}

int TrayObject::lSetMenuItem(lua_State* L) {
    TrayObject& t = self(L);

    if (lua_type(L, 2) != LUA_TSTRING)
        throw std::invalid_argument("Tray:SetMenuItem expects an id string");
    if (lua_type(L, 3) != LUA_TTABLE)
        throw std::invalid_argument("Tray:SetMenuItem expects a props table");

    std::size_t len;
    const char* raw = lua_tolstring(L, 2, &len);
    std::string id(raw, len);
    auto title = optString(L, 3, "Title", "props");
    auto enabled = optBool(L, 3, "Enabled", "props");
    auto checked = optBool(L, 3, "Checked", "props");

    t.updateMenuItem(id, title, enabled, checked);
    return 0;
}

int TrayObject::lDestroy(lua_State* L) {
    self(L).destroy();
    return 0;
}

TrayService::TrayService(Factory f)
    : factory(std::move(f)) {
    live.push_back(this);

    regInfo.name = "Tray";
    regInfo.instance = this;
    regInfo.methods = {
        funcRegInfo{"Create", SecurityType::eDefault, lCreate},
    };
}

int TrayService::lCreate(lua_State* L) {
    void* instance = checkObjectInstance(L, 1, "Tray");
    if (!isService(instance))
        luaL_typeerror(L, 1, "Tray service");
    auto& service = *static_cast<TrayService*>(instance);
    if (!service.factory)
        throw std::runtime_error("Tray:Create is not available");

    int base = 2;

    Tray::Spec spec;

    int iconType = lua_type(L, base);
    if (iconType != LUA_TNIL && iconType != LUA_TNONE) {
        if (iconType != LUA_TSTRING)
            throw std::invalid_argument("tray icon path must be a string");

        auto* env = static_cast<environmentContext*>(lua_getthreaddata(L));
        if (!env || !env->vfs)
            throw std::runtime_error("tray icons need a content folder");

        std::size_t len;
        const char* raw = lua_tolstring(L, base, &len);
        std::string path(raw, len);

        // VFS가 루트 밖 경로와 밖을 가리키는 링크를 거부
        if (!env->vfs->isFile(path))
            throw std::invalid_argument(
                std::format(
                    "tray icon '{}' is not a file in the content folder", path
                )
            );
        std::optional<std::string> bytes = env->vfs->readFile(path);
        if (!bytes)
            throw std::runtime_error(
                std::format("cannot read tray icon '{}'", path)
            );
        if (bytes->size() > Tray::kMaxIconBytes)
            throw std::invalid_argument(
                std::format(
                    "tray icon '{}' is larger than {} bytes",
                    path,
                    Tray::kMaxIconBytes
                )
            );
        spec.icon = png::decode(*bytes);
    }

    int tipType = lua_type(L, base + 1);
    if (tipType != LUA_TNIL && tipType != LUA_TNONE) {
        if (tipType != LUA_TSTRING)
            throw std::invalid_argument("tray tooltip must be a string");
        std::size_t len;
        const char* raw = lua_tolstring(L, base + 1, &len);
        spec.tooltip.assign(raw, len);
        Tray::checkText("Tooltip", spec.tooltip);
    }

    TrayObject& created = service.factory(spec);
    created.setOwner(lua_mainthread(L));
    luau::pushObject(L, created.info());
    return 1;
}
