module;
#include <SDL3/SDL.h>

export module luauTrayImpl;
import luau;
import menumodel;
import pngImage;

import std;

// SDL은 트레이 콜백을 메인 스레드의 이벤트 처리 중에 부름
export class LuauTrayImpl : public luau::object::TrayBackend {
   public:
    struct Callbacks {
        std::function<void()> clicked;
        std::function<void(int tag)> menu;
    };

   private:
    struct Slot {
        LuauTrayImpl* owner;
        int tag;
    };

    SDL_Tray* tray = nullptr;
    SDL_TrayMenu* root = nullptr;
    Callbacks callbacks;
    std::unordered_map<int, SDL_TrayEntry*> entries;
    // SDL에 넘긴 userdata. 항목을 지울 때까지 주소가 바뀌면 안 됨
    std::list<Slot> slots;

    static bool SDLCALL onIconClick(void* user, SDL_Tray*) {
        auto* self = static_cast<LuauTrayImpl*>(user);
        if (self->callbacks.clicked)
            self->callbacks.clicked();
        return true;
    }

    static void SDLCALL onEntry(void* user, SDL_TrayEntry*) {
        auto* slot = static_cast<Slot*>(user);
        if (slot->owner->callbacks.menu)
            slot->owner->callbacks.menu(slot->tag);
    }

    void build(
        SDL_TrayMenu* parent,
        const std::vector<menu::Item>& items,
        const menu::Menu& whole
    ) {
        for (const menu::Item& item : items) {
            SDL_TrayEntryFlags flags = 0;
            const char* label = item.title.c_str();
            switch (item.kind) {
                case menu::Kind::Separator:
                    label = nullptr;
                    flags = SDL_TRAYENTRY_BUTTON;
                    break;
                case menu::Kind::Submenu:
                    flags = SDL_TRAYENTRY_SUBMENU;
                    break;
                case menu::Kind::Check:
                    flags = SDL_TRAYENTRY_CHECKBOX |
                            (item.checked ? SDL_TRAYENTRY_CHECKED : 0);
                    break;
                case menu::Kind::Item:
                    flags = SDL_TRAYENTRY_BUTTON;
                    break;
            }
            if (!item.enabled && item.kind != menu::Kind::Separator)
                flags |= SDL_TRAYENTRY_DISABLED;

            SDL_TrayEntry* entry = SDL_InsertTrayEntryAt(parent, -1, label, flags);
            if (!entry)
                throw std::runtime_error(SDL_GetError());

            if (item.kind == menu::Kind::Submenu) {
                SDL_TrayMenu* sub = SDL_CreateTraySubmenu(entry);
                if (!sub)
                    throw std::runtime_error(SDL_GetError());
                build(sub, item.children, whole);
            } else if (item.kind != menu::Kind::Separator) {
                int tag = menu::tagOf(whole, item.id);
                Slot& slot = slots.emplace_back(Slot{this, tag});
                SDL_SetTrayEntryCallback(entry, &LuauTrayImpl::onEntry, &slot);
                entries[tag] = entry;
            }
        }
    }

    void removeAll() {
        if (!root)
            return;

        int count = 0;
        const SDL_TrayEntry** list = SDL_GetTrayEntries(root, &count);
        std::vector<SDL_TrayEntry*> doomed;
        for (int i = 0; list && i < count; i++)
            doomed.push_back(const_cast<SDL_TrayEntry*>(list[i]));
        for (SDL_TrayEntry* e : doomed)
            SDL_RemoveTrayEntry(e);

        entries.clear();
        slots.clear();
    }

   public:
    LuauTrayImpl(
        const std::optional<png::Image>& icon,
        const std::string& tooltip,
        Callbacks cb
    )
        : callbacks(std::move(cb)) {
        SDL_Surface* surface = nullptr;
        if (icon) {
            // 픽셀은 icon이 소유. SDL이 트레이를 만들며 복사함
            surface = SDL_CreateSurfaceFrom(
                icon->width,
                icon->height,
                SDL_PIXELFORMAT_RGBA32,
                const_cast<std::uint8_t*>(icon->rgba.data()),
                icon->width * 4
            );
            if (!surface)
                throw std::runtime_error(SDL_GetError());
        }

        SDL_PropertiesID props = SDL_CreateProperties();
        if (surface)
            SDL_SetPointerProperty(props, SDL_PROP_TRAY_CREATE_ICON_POINTER, surface);
        if (!tooltip.empty())
            SDL_SetStringProperty(
                props, SDL_PROP_TRAY_CREATE_TOOLTIP_STRING, tooltip.c_str()
            );
        SDL_SetPointerProperty(props, SDL_PROP_TRAY_CREATE_USERDATA_POINTER, this);
        SDL_SetPointerProperty(
            props,
            SDL_PROP_TRAY_CREATE_LEFTCLICK_CALLBACK_POINTER,
            reinterpret_cast<void*>(&LuauTrayImpl::onIconClick)
        );

        tray = SDL_CreateTrayWithProperties(props);
        SDL_DestroyProperties(props);
        if (surface)
            SDL_DestroySurface(surface);

        if (!tray)
            throw std::runtime_error(
                std::format("cannot create tray: {}", SDL_GetError())
            );
    }

    ~LuauTrayImpl() override { destroy(); }

    LuauTrayImpl(const LuauTrayImpl&) = delete;
    LuauTrayImpl& operator=(const LuauTrayImpl&) = delete;

    void setTooltip(const std::string& text) override {
        if (tray)
            SDL_SetTrayTooltip(tray, text.empty() ? nullptr : text.c_str());
    }

    void setMenu(const menu::Menu& menu) override {
        if (!tray)
            return;

        if (!root) {
            root = SDL_CreateTrayMenu(tray);
            if (!root)
                throw std::runtime_error(SDL_GetError());
        }
        removeAll();
        // 반쯤 만든 메뉴 금지: 실패 시 Tray가 모델을 비움
        try {
            if (!menu.items.empty())
                build(root, menu.items.front().children, menu);
        } catch (...) {
            removeAll();
            throw;
        }
    }

    // SDL은 트레이 메뉴를 떼어낼 수 없어서 항목만 비움
    void clearMenu() override { removeAll(); }

    void updateItem(int tag, const menu::Item& item) override {
        auto it = entries.find(tag);
        if (it == entries.end())
            return;

        SDL_SetTrayEntryLabel(it->second, item.title.c_str());
        SDL_SetTrayEntryEnabled(it->second, item.enabled);
        if (item.kind == menu::Kind::Check)
            SDL_SetTrayEntryChecked(it->second, item.checked);
    }

    void destroy() override {
        if (!tray)
            return;

        SDL_DestroyTray(tray);
        tray = nullptr;
        root = nullptr;
        entries.clear();
        slots.clear();
    }
};
