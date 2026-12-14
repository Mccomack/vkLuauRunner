// Windows용 전역 단축키. 이 환경에서 컴파일과 실행을 확인하지 못했음
module;
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

export module win32ShortcutBackend;
import globalshortcut;
import win32Keys;

import std;

namespace {
    // 모르는 키는 0
    UINT virtualKey(const std::string& key) {
        if (UINT vk = win32keys::virtualKey(key))
            return vk;
        if (key.size() != 1)
            return 0;

        // Shift가 필요한 문자는 조합이 달라져서 거부
        SHORT scan = VkKeyScanA(key[0]);
        if (scan == -1 || (scan & 0xFF00) != 0)
            return 0;
        return static_cast<UINT>(scan & 0xFF);
    }

    constexpr const wchar_t* kClassName = L"vkLuauRunnerGlobalShortcut";

    LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_HOTKEY) {
            globalshortcut::postTrigger(static_cast<int>(wp));
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

// 메시지 전용 창이 WM_HOTKEY를 받음. SDL의 메시지 펌프가 같은 스레드에서
// DispatchMessage해서 SDL_SetWindowsMessageHook 없이 동작. 메인 스레드에서 생성
export class Win32ShortcutBackend : public globalshortcut::Backend {
    HWND hwnd = nullptr;
    std::set<int> ids;

   public:
    Win32ShortcutBackend() {
        HINSTANCE instance = GetModuleHandleW(nullptr);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = windowProc;
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);

        hwnd = CreateWindowExW(
            0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance,
            nullptr
        );
    }

    ~Win32ShortcutBackend() override {
        for (int id : ids)
            UnregisterHotKey(hwnd, id);
        if (hwnd)
            DestroyWindow(hwnd);
    }

    Win32ShortcutBackend(const Win32ShortcutBackend&) = delete;
    Win32ShortcutBackend& operator=(const Win32ShortcutBackend&) = delete;

    bool supported() const override { return hwnd != nullptr; }

    bool registerKey(int id, const globalshortcut::Accelerator& acc) override {
        UINT vk = virtualKey(acc.key);
        if (!hwnd || vk == 0)
            return false;

        const UINT mods = win32keys::modifiers(acc);

        if (!RegisterHotKey(hwnd, id, mods, vk))
            return false;
        ids.insert(id);
        return true;
    }

    void unregister(int id) override {
        if (ids.erase(id))
            UnregisterHotKey(hwnd, id);
    }
};
