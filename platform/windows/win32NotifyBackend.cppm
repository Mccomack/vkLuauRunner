// Windows용 알림(알림 영역 풍선, Windows 10 이상은 토스트로 보임).
// 이 환경에서 컴파일과 실행을 확인하지 못했음
module;
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include "notify/commandArgs.h"

export module win32NotifyBackend;
import notify;

import std;

namespace {
    constexpr UINT kCallbackMessage = WM_APP + 0x4E;
    constexpr const wchar_t* kClassName = L"vkLuauRunnerNotify";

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

    // 고정 길이 버퍼: 넘치면 자르고 NUL로 끝냄
    template <std::size_t N>
    void copyInto(wchar_t (&dst)[N], const std::wstring& src) {
        std::size_t n = std::min(src.size(), N - 1);
        std::wmemcpy(dst, src.data(), n);
        dst[n] = L'\0';
    }
}

// 풍선은 한 번에 하나: 새 알림이 이전 것을 대체하고 이전 것은 Closed
// 알림마다 아이콘 uID를 새로: 늦게 온 이전 아이콘 메시지와 구분
export class Win32NotifyBackend : public notify::Backend {
    HWND window = nullptr;
    int current = 0;
    int nextId = 1;

    // SDL의 메시지 펌프가 메인 스레드에서 부름
    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == kCallbackMessage) {
            auto* self = reinterpret_cast<Win32NotifyBackend*>(
                GetWindowLongPtrW(hwnd, GWLP_USERDATA)
            );
            if (self)
                self->onIconMessage(LOWORD(lp), HIWORD(lp));
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    NOTIFYICONDATAW baseData(int id) const {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = window;
        data.uID = static_cast<UINT>(id);
        return data;
    }

    void removeIcon() {
        if (!current)
            return;
        NOTIFYICONDATAW data = baseData(current);
        Shell_NotifyIconW(NIM_DELETE, &data);
        current = 0;
    }

    void onIconMessage(UINT event, UINT iconId) {
        if (!current || iconId != static_cast<UINT>(current))
            return;

        switch (event) {
            case NIN_BALLOONUSERCLICK:
                notify::postEvent(current, notify::EventKind::Clicked);
                break;
            case NIN_BALLOONTIMEOUT:
            case NIN_BALLOONHIDE:
                notify::postEvent(current, notify::EventKind::Closed);
                break;
            default:
                return;
        }
        removeIcon();
    }

    bool addIcon(int id) {
        NOTIFYICONDATAW data = baseData(id);
        data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        data.uCallbackMessage = kCallbackMessage;
        data.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        if (!data.hIcon)
            // IDI_*는 UNICODE 미정의 시 char* 매크로
            data.hIcon = LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION));
        copyInto(data.szTip, std::wstring(L"vkLuauRunner"));

        if (!Shell_NotifyIconW(NIM_ADD, &data))
            return false;

        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
        return true;
    }

   public:
    Win32NotifyBackend() {
        HINSTANCE instance = GetModuleHandleW(nullptr);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &Win32NotifyBackend::proc;
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);

        window = CreateWindowExW(
            0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr
        );
        if (window)
            SetWindowLongPtrW(
                window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this)
            );
    }

    ~Win32NotifyBackend() override {
        removeIcon();
        if (window)
            DestroyWindow(window);
        UnregisterClassW(kClassName, GetModuleHandleW(nullptr));
    }

    Win32NotifyBackend(const Win32NotifyBackend&) = delete;
    Win32NotifyBackend& operator=(const Win32NotifyBackend&) = delete;

    bool supported() const override { return window != nullptr; }

    int show(const notify::Notice& n) override {
        if (current) {
            notify::postEvent(current, notify::EventKind::Closed);
            removeIcon();
        }

        const int id = nextId++;
        if (!addIcon(id))
            throw std::runtime_error("cannot add the notification icon");

        std::string body = notify::joinedBody(n.subtitle, n.body);

        NOTIFYICONDATAW data = baseData(id);
        data.uFlags = NIF_INFO;
        data.dwInfoFlags = NIIF_INFO | (n.silent ? NIIF_NOSOUND : 0);
        copyInto(data.szInfoTitle, toWide(n.title));
        // 본문이 비면 풍선이 뜨지 않음
        copyInto(data.szInfo, toWide(body.empty() ? std::string(" ") : body));

        if (!Shell_NotifyIconW(NIM_MODIFY, &data)) {
            Shell_NotifyIconW(NIM_DELETE, &data);
            throw std::runtime_error("cannot show the notification");
        }

        current = id;
        return current;
    }

    void close(int id) override {
        if (id != current)
            return;
        removeIcon();
    }
};
