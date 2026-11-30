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

    static void onClick(void* user, int tag) {
        menu::postClick(static_cast<Entry*>(user)->window, tag);
    }

    static unsigned modifiersOf(const menu::Shortcut& s) {
        return (s.ctrl ? VK_COCOA_MOD_CTRL : 0) |
               (s.shift ? VK_COCOA_MOD_SHIFT : 0) |
               (s.alt ? VK_COCOA_MOD_ALT : 0) |
               (s.meta || s.primary ? VK_COCOA_MOD_META : 0);
    }

    void build(
        Entry& entry,
        VkCocoaSubmenu parent,
        const std::vector<menu::Item>& items,
        const menu::Menu& whole
    ) {
        for (const menu::Item& item : items) {
            switch (item.kind) {
                case menu::Kind::Separator:
                    vkCocoaMenuAddSeparator(entry.handle, parent);
                    break;
                case menu::Kind::Submenu: {
                    VkCocoaSubmenu sub = vkCocoaMenuAddSubmenu(
                        entry.handle, parent, item.title.c_str()
                    );
                    build(entry, sub, item.children, whole);
                    break;
                }
                case menu::Kind::Item:
                case menu::Kind::Check: {
                    std::optional<menu::Shortcut> shortcut;
                    if (!item.shortcut.empty())
                        shortcut = menu::parseShortcut(item.shortcut);

                    vkCocoaMenuAddItem(
                        entry.handle,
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
            build(*entry, sub, top.children, menu);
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

    void windowDestroyed(SDL_Window* window) override { drop(window); }
};

