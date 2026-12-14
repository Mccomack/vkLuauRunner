module;
#include <windows.h>

#include <SDL3/SDL.h>

export module win32DialogDismisser;
import sdlDialogBackend;

import std;

// IFileDialog 창이 늦게 생길 수 있어 반복 WM_CLOSE(취소와 같음)
export class Win32DialogDismisser : public DialogDismisser {
   public:
    void dismiss(SDL_Window* parent) override {
        HWND owner = static_cast<HWND>(SDL_GetPointerProperty(
            SDL_GetWindowProperties(parent),
            SDL_PROP_WINDOW_WIN32_HWND_POINTER,
            nullptr
        ));
        if (owner)
            EnumWindows(closeOwned, reinterpret_cast<LPARAM>(owner));
    }

   private:
    static BOOL CALLBACK closeOwned(HWND hwnd, LPARAM owner) {
        if (GetWindow(hwnd, GW_OWNER) != reinterpret_cast<HWND>(owner))
            return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        wchar_t cls[16]{};
        GetClassNameW(hwnd, cls, 16);
        // 공용 대화상자 클래스만: 메뉴, 툴팁 같은 다른 소유 창은 건드리지 않음
        if (pid == GetCurrentProcessId() && std::wstring_view(cls) == L"#32770")
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return TRUE;
    }
};
