module;
#include <lua.h>
#include <lualib.h>

export module luau:object.tray;
import :common;
import :object.event;
import :object.registry;
import property;
import menumodel;
import pngImage;
import utf8;
import vfs;

import std;

export namespace luau::object {
    // 트레이 아이콘 하나의 OS 구현. 메인 스레드에서만 호출
    class LuauTray {
       public:
        virtual ~LuauTray() = default;

        virtual void setTooltip(const std::string& text) = 0;

        // items[0]이 트레이 메뉴 전체를 담은 Submenu. 태그는 menu::tagOf 규칙
        virtual void setMenu(const menu::Menu& menu) = 0;
        virtual void clearMenu() = 0;
        virtual void updateItem(int tag, const menu::Item& item) = 0;

        // 여러 번 불려도 됨
        virtual void destroy() = 0;
    };

    class TrayObject {
       public:
        struct Spec {
            std::optional<png::Image> icon;
            std::string tooltip;
        };

        // 실패하면 예외, 스크립트에서 오류가 됨. 돌려준 객체는 State보다 오래 살아야 함
        using Factory = std::function<TrayObject&(const Spec&)>;

        static constexpr int kMaxMenuDepth = 4;
        static constexpr std::size_t kMaxMenuEntries = 256;
        static constexpr std::size_t kMaxText = 256;
        static constexpr std::size_t kMaxIconBytes = 4 << 20;

        // 스크립트가 준 문자열: 길이, NUL, UTF-8 확인. 어기면 std::invalid_argument
        static void checkText(std::string_view what, std::string_view text);

       private:
        LuauTray& tray;

        Property<std::string> tooltip;
        Property<bool> isDestroyed;

        Event clicked;
        Event menuClicked;

        objRegInfo regInfo;

        std::string tooltipText;
        std::optional<menu::Menu> menu_;
        bool destroyed = false;
        lua_State* owner = nullptr;

        // 전역 Tray.new가 부름. 메인 스레드에서만 접근
        static inline Factory factory;

        void live() const;

        static TrayObject& self(lua_State* L) {
            return *static_cast<TrayObject*>(checkObjectInstance(L, 1, "Tray"));
        }

        static int lSetMenu(lua_State* L);
        static int lSetMenuItem(lua_State* L);
        static int lDestroy(lua_State* L);
        static int lNew(lua_State* L);

       public:
        TrayObject(LuauTray& impl, std::string initialTooltip = {});
        ~TrayObject();

        TrayObject(const TrayObject&) = delete;
        TrayObject& operator=(const TrayObject&) = delete;

        const objRegInfo& info() const { return regInfo; }

        // 이 State가 닫힐 때 트레이도 파괴
        void setOwner(lua_State* main) { owner = main; }

        bool isAlive() const { return !destroyed; }
        void destroy();

        // 빈 함수면 Tray.new는 오류. 팩토리가 쓰는 자원보다 먼저 비울 것
        static void setFactory(Factory f) { factory = std::move(f); }

        // 전역 Tray 테이블(new 하나, 읽기 전용)
        static void registerLibrary(lua_State* L);

        // 아래 둘은 OS 콜백에서 메인 스레드로 호출
        void notifyClicked();
        void notifyMenuTag(int tag);

        void setMenu(std::vector<menu::Item> items);
        void clearMenu();
        void updateMenuItem(
            const std::string& id,
            const std::optional<std::string>& title,
            const std::optional<bool>& enabled,
            const std::optional<bool>& checked
        );
    };
}

using luau::object::TrayObject;

void TrayObject::checkText(std::string_view what, std::string_view text) {
    if (text.size() > kMaxText)
        throw std::invalid_argument(
            std::format("{} is longer than {} bytes", what, kMaxText)
        );
    if (text.find('\0') != std::string_view::npos || !utf8::valid(text))
        throw std::invalid_argument(
            std::format("{} must be UTF-8 without NUL characters", what)
        );
}

TrayObject::TrayObject(LuauTray& impl, std::string initialTooltip)
    : tray(impl),
      tooltipText(std::move(initialTooltip)) {
    tooltip.bindGet([this](const std::string&) { return tooltipText; });
    tooltip.bindSet([this](const std::string&, const std::string& req) {
        live();
        checkText("Tooltip", req);
        tray.setTooltip(req);
        tooltipText = req;
        return req;
    });
    isDestroyed.bindGet([this](const bool&) { return destroyed; });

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
        prop<std::string>{"Tooltip", kRead, kWrite, &tooltip},
        prop<bool>{"IsDestroyed", kRead, kWrite, &isDestroyed, true},
    };

    regInfo.events = {
        eventProp{"Clicked", kRead, &clicked},
        eventProp{"MenuClicked", kRead, &menuClicked},
    };

    addStateCloseHook(this, [this](lua_State* main) {
        if (owner == main)
            destroy();
    });
}

TrayObject::~TrayObject() {
    removeStateCloseHook(this);
    destroy();
}

void TrayObject::live() const {
    if (destroyed)
        throw std::runtime_error("the tray has been destroyed");
}

void TrayObject::destroy() {
    if (destroyed)
        return;
    destroyed = true;
    menu_.reset();
    tray.destroy();
}

void TrayObject::notifyClicked() {
    if (!destroyed)
        clicked.fire();
}

void TrayObject::notifyMenuTag(int tag) {
    if (destroyed || !menu_)
        return;

    const menu::Item* found = menu::itemForTag(*menu_, tag);
    if (!found)
        return;

    menu::Item* item = menu::find(*menu_, found->id);
    if (!item->enabled)
        return;

    // OS가 체크 표시를 이미 뒤집었을 수 있어서 모델 값으로 다시 맞춤
    if (item->kind == menu::Kind::Check) {
        item->checked = !item->checked;
        tray.updateItem(tag, *item);
    }
    menuClicked.fire(item->id, item->kind == menu::Kind::Check && item->checked);
}

void TrayObject::setMenu(std::vector<menu::Item> items) {
    live();

    menu::Item root;
    root.kind = menu::Kind::Submenu;
    root.title = "Tray";
    root.children = std::move(items);

    menu::Menu wrapped;
    wrapped.items.push_back(std::move(root));
    menu::validate(wrapped);

    tray.setMenu(wrapped);
    menu_ = std::move(wrapped);
}

void TrayObject::clearMenu() {
    live();
    tray.clearMenu();
    menu_.reset();
}

void TrayObject::updateMenuItem(
    const std::string& id,
    const std::optional<std::string>& title,
    const std::optional<bool>& enabled,
    const std::optional<bool>& checked
) {
    live();
    if (!menu_)
        throw std::invalid_argument("the tray has no menu");

    menu::Item* item = menu::find(*menu_, id);
    if (!item || item->kind == menu::Kind::Submenu)
        throw std::invalid_argument(std::format("unknown menu item '{}'", id));
    if (checked && item->kind != menu::Kind::Check)
        throw std::invalid_argument(
            std::format("menu item '{}' is not a check item", id)
        );
    if (title) {
        if (title->empty())
            throw std::invalid_argument("a menu item needs a Title");
        checkText("Title", *title);
    }

    if (title)
        item->title = *title;
    if (enabled)
        item->enabled = *enabled;
    if (checked)
        item->checked = *checked;

    tray.updateItem(menu::tagOf(*menu_, id), *item);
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
            TrayObject::checkText(std::format("{}.{}", path, key), *out);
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
            throw std::invalid_argument(std::format("{} must be a table", path));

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
            if (depth + 1 >= TrayObject::kMaxMenuDepth)
                throw std::invalid_argument(
                    std::format("{}: tray menus nest too deeply", path)
                );
            if (!item.id.empty() || check)
                throw std::invalid_argument(std::format(
                    "{}: a submenu cannot have an Id or Check", path
                ));

            item.kind = menu::Kind::Submenu;
            parseEntries(
                L, lua_gettop(L), path + ".Items", depth + 1, count, item.children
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
            if (++count > TrayObject::kMaxMenuEntries)
                throw std::invalid_argument("the tray menu has too many entries");

            lua_rawgeti(L, idx, i);
            try {
                out.push_back(parseEntry(
                    L, lua_gettop(L), std::format("{}[{}]", path, i), depth, count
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

int TrayObject::lNew(lua_State* L) {
    if (!factory)
        throw std::runtime_error("Tray.new is not available");

    // Tray.new(...)와 Tray:new(...) 둘 다 허용
    int base = lua_type(L, 1) == LUA_TTABLE ? 2 : 1;

    Spec spec;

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
                std::format("tray icon '{}' is not a file in the content folder", path)
            );
        std::optional<std::string> bytes = env->vfs->readFile(path);
        if (!bytes)
            throw std::runtime_error(std::format("cannot read tray icon '{}'", path));
        if (bytes->size() > kMaxIconBytes)
            throw std::invalid_argument(std::format(
                "tray icon '{}' is larger than {} bytes", path, kMaxIconBytes
            ));
        spec.icon = png::decode(*bytes);
    }

    int tipType = lua_type(L, base + 1);
    if (tipType != LUA_TNIL && tipType != LUA_TNONE) {
        if (tipType != LUA_TSTRING)
            throw std::invalid_argument("tray tooltip must be a string");
        std::size_t len;
        const char* raw = lua_tolstring(L, base + 1, &len);
        spec.tooltip.assign(raw, len);
        checkText("Tooltip", spec.tooltip);
    }

    TrayObject& created = factory(spec);
    created.setOwner(lua_mainthread(L));
    luau::pushObject(L, created.info());
    return 1;
}

void TrayObject::registerLibrary(lua_State* L) {
    static constexpr funcRegInfo kMethods[] = {
        {"new", SecurityType::eDefault, lNew},
    };

    luau::registerLibrary(L, libRegInfo{"Tray", kMethods});
}
