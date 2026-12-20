// Windows용 창별 메뉴. 이 환경에서 컴파일과 실행을 확인하지 못했음
module;
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>

#include <SDL3/SDL.h>

export module win32MenuBackend;
import menu;

import std;

namespace {
    std::wstring toWide(const std::string& utf8) {
        if (utf8.empty())
            return {};

        int n = MultiByteToWideChar(
            CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0
        );
        std::wstring out(n, L'\0');
        MultiByteToWideChar(
            CP_UTF8,
            0,
            utf8.data(),
            static_cast<int>(utf8.size()),
            out.data(),
            n
        );
        return out;
    }

    bool typedWithShift(const std::string& key) {
        if (key.size() != 1)
            return false;
        SHORT scan = VkKeyScanA(key[0]);
        return scan != -1 && (scan & 0x100) != 0;
    }

    // 모르는 키는 0
    UINT virtualKey(const std::string& key) {
        if (key.size() == 1) {
            char c = key[0];
            if (c >= 'a' && c <= 'z')
                return static_cast<UINT>(c - 'a' + 'A');
            if (c >= '0' && c <= '9')
                return static_cast<UINT>(c);

            SHORT scan = VkKeyScanA(c);
            return scan == -1 ? 0 : static_cast<UINT>(scan & 0xFF);
        }

        static const std::pair<std::string_view, UINT> kNamed[] = {
            {"Enter", VK_RETURN},    {"Tab", VK_TAB},
            {"Space", VK_SPACE},     {"Escape", VK_ESCAPE},
            {"Backspace", VK_BACK},  {"Delete", VK_DELETE},
            {"Home", VK_HOME},       {"End", VK_END},
            {"PageUp", VK_PRIOR},    {"PageDown", VK_NEXT},
            {"ArrowUp", VK_UP},      {"ArrowDown", VK_DOWN},
            {"ArrowLeft", VK_LEFT},  {"ArrowRight", VK_RIGHT},
        };
        for (const auto& [name, vk] : kNamed)
            if (key == name)
                return vk;

        if (key.size() >= 2 && key[0] == 'F') {
            int n = std::atoi(key.c_str() + 1);
            if (n >= 1 && n <= 12)
                return static_cast<UINT>(VK_F1 + n - 1);
        }
        return 0;
    }

    // 메뉴 항목 오른쪽에 보이는 문구. Windows에는 Command 키가 없음
    std::string shortcutLabel(const menu::Shortcut& s) {
        std::string out;
        if (s.ctrl || s.primary)
            out += "Ctrl+";
        if (s.shift)
            out += "Shift+";
        if (s.alt)
            out += "Alt+";
        if (s.meta)
            out += "Win+";

        std::string key = s.key;
        if (key.size() == 1)
            key[0] = static_cast<char>(
                std::toupper(static_cast<unsigned char>(key[0]))
            );
        return out + key;
    }
}

export class Win32MenuBackend : public menu::Backend {
    struct Shortcut {
        UINT vk = 0;
        bool ctrl = false;
        bool shift = false;
        bool alt = false;
        int tag = 0;
    };

    struct Entry {
        HWND hwnd = nullptr;
        HMENU bar = nullptr;
        SDL_WindowID window = 0;
        std::vector<Shortcut> shortcuts;
        // 태그 항목이 들어 있는 팝업. ModifyMenu가 하위 메뉴를 뒤지지 않아도 되게
        std::unordered_map<int, HMENU> owner;
        std::unordered_map<int, bool> enabled;
    };

    std::unordered_map<SDL_Window*, std::unique_ptr<Entry>> entries;

    static constexpr UINT_PTR kSubclassId = 0x564B4C52;

    static HWND hwndOf(SDL_Window* window) {
        return static_cast<HWND>(SDL_GetPointerProperty(
            SDL_GetWindowProperties(window),
            SDL_PROP_WINDOW_WIN32_HWND_POINTER,
            nullptr
        ));
    }

    static bool down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

    // AppendMenu와 ModifyMenu는 라디오 모양을 못 정해서 따로 덧붙임
    static void markRadio(HMENU owner, int tag) {
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_FTYPE;
        if (!GetMenuItemInfoW(owner, static_cast<UINT>(tag), FALSE, &info))
            return;
        info.fType |= MFT_RADIOCHECK;
        SetMenuItemInfoW(owner, static_cast<UINT>(tag), FALSE, &info);
    }

    static LRESULT CALLBACK subclassProc(
        HWND hwnd,
        UINT msg,
        WPARAM wParam,
        LPARAM lParam,
        UINT_PTR id,
        DWORD_PTR ref
    ) {
        auto* entry = reinterpret_cast<Entry*>(ref);

        switch (msg) {
            case WM_COMMAND:
                // 메뉴에서 온 것: HIWORD가 0이고 컨트롤 핸들(lParam)이 없음
                if (HIWORD(wParam) == 0 && lParam == 0) {
                    menu::postClick(entry->window, LOWORD(wParam));
                    return 0;
                }
                break;
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN: {
                // 자동 반복(30번째 비트)은 무시
                if (lParam & (1 << 30))
                    break;

                bool ctrl = down(VK_CONTROL);
                bool shift = down(VK_SHIFT);
                bool alt = down(VK_MENU);
                for (const Shortcut& s : entry->shortcuts) {
                    if (s.vk == wParam && s.ctrl == ctrl && s.shift == shift &&
                        s.alt == alt && entry->enabled[s.tag]) {
                        menu::postClick(entry->window, s.tag);
                        return 0;
                    }
                }
                break;
            }
            case WM_NCDESTROY:
                RemoveWindowSubclass(hwnd, &subclassProc, id);
                break;
        }
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }

    void build(
        Entry& entry,
        HMENU parent,
        const std::vector<menu::Item>& items,
        const menu::Menu& whole
    ) {
        for (const menu::Item& item : items) {
            switch (item.kind) {
                case menu::Kind::Separator:
                    AppendMenuW(parent, MF_SEPARATOR, 0, nullptr);
                    break;
                case menu::Kind::Submenu: {
                    HMENU popup = CreatePopupMenu();
                    AppendMenuW(
                        parent,
                        MF_POPUP | MF_STRING,
                        reinterpret_cast<UINT_PTR>(popup),
                        toWide(item.title).c_str()
                    );
                    build(entry, popup, item.children, whole);
                    break;
                }
                case menu::Kind::Item:
                case menu::Kind::Check: {
                    int tag = menu::tagOf(whole, item.id);
                    std::string label = item.title;

                    if (!item.shortcut.empty()) {
                        if (auto s = menu::parseShortcut(item.shortcut)) {
                            label += "\t" + shortcutLabel(*s);
                            UINT vk = virtualKey(s->key);
                            // Win 키 조합은 앱이 받을 수 없어 표시만 함
                            if (vk != 0 && !s->meta)
                                entry.shortcuts.push_back(Shortcut{
                                    vk,
                                    s->ctrl || s->primary,
                                    s->shift || typedWithShift(s->key),
                                    s->alt,
                                    tag
                                });
                        }
                    }

                    UINT flags = MF_STRING;
                    if (!item.enabled)
                        flags |= MF_GRAYED;
                    if (item.checked)
                        flags |= MF_CHECKED;

                    AppendMenuW(
                        parent,
                        flags,
                        static_cast<UINT_PTR>(tag),
                        toWide(label).c_str()
                    );
                    if (item.radio)
                        markRadio(parent, tag);
                    entry.owner[tag] = parent;
                    entry.enabled[tag] = item.enabled;
                    break;
                }
            }
        }
    }

    void drop(SDL_Window* window) {
        auto it = entries.find(window);
        if (it == entries.end())
            return;

        Entry& entry = *it->second;
        RemoveWindowSubclass(entry.hwnd, &subclassProc, kSubclassId);
        SetMenu(entry.hwnd, nullptr);
        DestroyMenu(entry.bar);
        DrawMenuBar(entry.hwnd);
        entries.erase(it);
    }

   public:
    menu::BackendKind kind() const override { return menu::BackendKind::Native; }

    ~Win32MenuBackend() override {
        std::vector<SDL_Window*> windows;
        for (auto& [window, entry] : entries)
            windows.push_back(window);
        for (SDL_Window* window : windows)
            drop(window);
    }

    void setMenu(SDL_Window* window, const menu::Menu& menu) override {
        HWND hwnd = hwndOf(window);
        if (!hwnd)
            throw std::runtime_error("the window has no native handle");

        auto entry = std::make_unique<Entry>();
        entry->hwnd = hwnd;
        entry->window = SDL_GetWindowID(window);
        entry->bar = CreateMenu();

        build(*entry, entry->bar, menu.items, menu);

        drop(window);

        SetWindowSubclass(
            hwnd,
            &subclassProc,
            kSubclassId,
            reinterpret_cast<DWORD_PTR>(entry.get())
        );
        SetMenu(hwnd, entry->bar);
        DrawMenuBar(hwnd);
        entries[window] = std::move(entry);
    }

    void clearMenu(SDL_Window* window) override { drop(window); }

    void updateItem(SDL_Window* window, int tag, const menu::Item& item) override {
        auto it = entries.find(window);
        if (it == entries.end())
            return;

        Entry& entry = *it->second;
        auto owner = entry.owner.find(tag);
        if (owner == entry.owner.end())
            return;

        std::string label = item.title;
        if (!item.shortcut.empty())
            if (auto s = menu::parseShortcut(item.shortcut))
                label += "\t" + shortcutLabel(*s);

        UINT flags = MF_BYCOMMAND | MF_STRING;
        if (!item.enabled)
            flags |= MF_GRAYED;
        if (item.kind == menu::Kind::Check && item.checked)
            flags |= MF_CHECKED;

        ModifyMenuW(
            owner->second,
            static_cast<UINT>(tag),
            flags,
            static_cast<UINT_PTR>(tag),
            toWide(label).c_str()
        );
        if (item.radio)
            markRadio(owner->second, tag);
        entry.enabled[tag] = item.enabled;
        DrawMenuBar(entry.hwnd);
    }

    // TrackPopupMenu는 닫힐 때까지 돌아오지 않음. 그동안 스크립트는 멈춤
    void showContextMenu(
        SDL_Window* window,
        const menu::Menu& menu,
        float x,
        float y
    ) override {
        HWND hwnd = hwndOf(window);
        if (!hwnd)
            throw std::runtime_error("the window has no native handle");
        if (menu.items.empty())
            throw std::invalid_argument("a context menu needs a root submenu");

        Entry popup;
        popup.hwnd = hwnd;
        popup.window = SDL_GetWindowID(window);
        popup.bar = CreatePopupMenu();
        build(popup, popup.bar, menu.items[0].children, menu);

        int w = 0, h = 0, pw = 0, ph = 0;
        SDL_GetWindowSize(window, &w, &h);
        SDL_GetWindowSizeInPixels(window, &pw, &ph);
        float scale = w > 0 ? static_cast<float>(pw) / static_cast<float>(w)
                            : 1.0f;
        POINT at{
            static_cast<LONG>(std::lround(x * scale)),
            static_cast<LONG>(std::lround(y * scale))
        };
        ClientToScreen(hwnd, &at);

        // 포그라운드가 아니면 바깥을 눌러도 팝업이 닫히지 않음
        SetForegroundWindow(hwnd);
        UINT tag = static_cast<UINT>(TrackPopupMenu(
            popup.bar,
            TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
            at.x,
            at.y,
            0,
            hwnd,
            nullptr
        ));
        PostMessageW(hwnd, WM_NULL, 0, 0);
        DestroyMenu(popup.bar);

        if (tag != 0)
            menu::post(menu::Signal::ContextClick, popup.window, static_cast<int>(tag));
        menu::post(menu::Signal::ContextClosed, popup.window);
    }

    void windowDestroyed(SDL_Window* window) override { drop(window); }
};
