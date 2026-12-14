module;
#include <SDL3/SDL.h>

#include "cocoaMenu.h"

export module cocoaMenuBackend;
import menu;

import std;

export class CocoaMenuBackend : public menu::Backend {
    struct Entry {
        VkCocoaMenu handle = nullptr;
        SDL_WindowID window = 0;
    };

    std::unordered_map<SDL_Window*, std::unique_ptr<Entry>> entries;

    // 마지막 팝업. 고른 항목의 동작이 팝업이 돌아온 뒤에 올 수 있어 남김
    struct Popup {
        VkCocoaMenu handle = nullptr;
        SDL_WindowID window = 0;
        bool clicked = false;
        // 골랐지만 클릭이 아직: 클릭을 보낸 뒤에 닫힘을 보냄
        bool closeAfterClick = false;
    };

    std::unordered_map<SDL_Window*, std::unique_ptr<Popup>> popups;

    static void onClick(void* user, int tag) {
        menu::postClick(static_cast<Entry*>(user)->window, tag);
    }

    static void onPopupClick(void* user, int tag) {
        auto* popup = static_cast<Popup*>(user);
        popup->clicked = true;
        menu::post(menu::Signal::ContextClick, popup->window, tag);
        if (popup->closeAfterClick) {
            popup->closeAfterClick = false;
            menu::post(menu::Signal::ContextClosed, popup->window);
        }
    }

    static void onAboutClick() {
        menu::post(menu::Signal::AboutClick, 0);
    }

    static void onProfilerClick() {
        menu::post(menu::Signal::ProfilerClick, 0);
    }

    void dropPopup(SDL_Window* window) {
        auto it = popups.find(window);
        if (it == popups.end())
            return;

        Popup& popup = *it->second;
        if (popup.closeAfterClick)
            menu::post(menu::Signal::ContextClosed, popup.window);
        vkCocoaMenuFree(popup.handle);
        popups.erase(it);
    }

    static unsigned modifiersOf(const menu::Shortcut& s) {
        return (s.ctrl ? VK_COCOA_MOD_CTRL : 0) |
               (s.shift ? VK_COCOA_MOD_SHIFT : 0) |
               (s.alt ? VK_COCOA_MOD_ALT : 0) |
               (s.meta || s.primary ? VK_COCOA_MOD_META : 0);
    }

    void build(
        VkCocoaMenu handle,
        VkCocoaSubmenu parent,
        const std::vector<menu::Item>& items,
        const menu::Menu& whole
    ) {
        for (const menu::Item& item : items) {
            switch (item.kind) {
                case menu::Kind::Separator:
                    vkCocoaMenuAddSeparator(handle, parent);
                    break;
                case menu::Kind::Submenu: {
                    VkCocoaSubmenu sub = vkCocoaMenuAddSubmenu(
                        handle, parent, item.title.c_str()
                    );
                    build(handle, sub, item.children, whole);
                    break;
                }
                case menu::Kind::Item:
                case menu::Kind::Check: {
                    std::optional<menu::Shortcut> shortcut;
                    if (!item.shortcut.empty())
                        shortcut = menu::parseShortcut(item.shortcut);

                    vkCocoaMenuAddItem(
                        handle,
                        parent,
                        menu::tagOf(whole, item.id),
                        item.title.c_str(),
                        item.kind == menu::Kind::Check,
                        item.enabled,
                        item.checked,
                        shortcut ? shortcut->key.c_str() : nullptr,
                        shortcut ? modifiersOf(*shortcut) : 0
                    );
                    break;
                }
            }
        }
    }

    static bool focused(SDL_Window* window) {
        return (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    }

    void drop(SDL_Window* window) {
        auto it = entries.find(window);
        if (it == entries.end())
            return;

        vkCocoaMenuFree(it->second->handle);
        entries.erase(it);
    }

   public:
    menu::BackendKind kind() const override { return menu::BackendKind::Native; }

    ~CocoaMenuBackend() override {
        for (auto& [window, entry] : entries)
            vkCocoaMenuFree(entry->handle);
        for (auto& [window, popup] : popups)
            vkCocoaMenuFree(popup->handle);
    }

    void setMenu(SDL_Window* window, const menu::Menu& menu) override {
        auto entry = std::make_unique<Entry>();
        entry->window = SDL_GetWindowID(window);
        entry->handle = vkCocoaMenuNew(&CocoaMenuBackend::onClick, entry.get());

        // 최상위는 항상 Submenu: parent가 nullptr이면 메뉴바에 붙음
        for (const menu::Item& top : menu.items) {
            VkCocoaSubmenu sub = vkCocoaMenuAddSubmenu(
                entry->handle, nullptr, top.title.c_str()
            );
            build(entry->handle, sub, top.children, menu);
        }

        drop(window);
        bool active = focused(window);
        VkCocoaMenu handle = entry->handle;
        entries[window] = std::move(entry);

        if (active)
            vkCocoaMenuActivate(handle);
    }

    void clearMenu(SDL_Window* window) override {
        bool active = focused(window);
        drop(window);
        if (active)
            vkCocoaMenuActivate(nullptr);
    }

    void updateItem(SDL_Window* window, int tag, const menu::Item& item) override {
        auto it = entries.find(window);
        if (it == entries.end())
            return;

        vkCocoaMenuUpdate(
            it->second->handle,
            tag,
            item.title.c_str(),
            item.enabled,
            item.kind == menu::Kind::Check && item.checked
        );
    }

    void windowActivated(SDL_Window* window) override {
        auto it = entries.find(window);
        vkCocoaMenuActivate(it == entries.end() ? nullptr : it->second->handle);
    }

    void windowDestroyed(SDL_Window* window) override {
        drop(window);
        dropPopup(window);
    }

    // 닫힐 때까지 돌아오지 않음. 그동안 스크립트는 멈춤
    void showContextMenu(
        SDL_Window* window,
        const menu::Menu& menu,
        float x,
        float y
    ) override {
        void* ns = SDL_GetPointerProperty(
            SDL_GetWindowProperties(window),
            SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
            nullptr
        );
        if (!ns)
            throw std::runtime_error("the window has no native handle");
        if (menu.items.empty())
            throw std::invalid_argument("a context menu needs a root submenu");

        dropPopup(window);

        auto owned = std::make_unique<Popup>();
        Popup* popup = owned.get();
        popup->window = SDL_GetWindowID(window);
        popup->handle = vkCocoaPopupNew(&CocoaMenuBackend::onPopupClick, popup);
        build(
            popup->handle,
            vkCocoaMenuRoot(popup->handle),
            menu.items[0].children,
            menu
        );
        popups[window] = std::move(owned);

        bool chosen = vkCocoaPopUp(popup->handle, ns, x, y) != 0;
        if (chosen && !popup->clicked)
            popup->closeAfterClick = true;
        else
            menu::post(menu::Signal::ContextClosed, popup->window);
    }

    bool setAboutItem(const std::optional<std::string>& title) override {
        vkCocoaSetAbout(
            title ? title->c_str() : nullptr, &CocoaMenuBackend::onAboutClick
        );
        return true;
    }

    bool addProfilerItem() override {
        vkCocoaSetProfiler(&CocoaMenuBackend::onProfilerClick);
        return true;
    }
};

