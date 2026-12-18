module;
#include <SDL3/SDL.h>

export module luauEngineImpl;
import luau;
import osinfo;

import std;

export class LuauEngineImpl : public luau::object::LuauEngine {
   private:
    std::vector<std::string> launchArgs;
    std::function<void()> quitRequest;

   public:
    // 메인 스레드에서만 갱신: 직전 프레임 간격
    double lastDelta = 0;
    // 기본은 SDL 시스템 클립보드. 테스트가 바꿔 끼움
    std::function<std::string()> readClipboard = [] {
        char* text = SDL_GetClipboardText();
        if (!text)
            return std::string{};
        std::string out = text;
        SDL_free(text);
        return out;
    };
    std::function<void(const std::string&)> writeClipboard =
        [](const std::string& text) {
            if (!SDL_SetClipboardText(text.c_str()))
                throw std::runtime_error(SDL_GetError());
        };
    // 메뉴 백엔드로 이어 줌. 비면 앱 메뉴 없음
    std::function<bool(const std::optional<std::string>&)> setAboutMenu;
    // 프로파일러 게이트가 켜졌을 때만 채움. 비면 debug.breakpoint()가 무시됨
    std::function<void()> onBreakpoint;

    LuauEngineImpl(
        std::vector<std::string> args,
        std::function<void()> onQuit
    )
        : launchArgs(std::move(args)), quitRequest(std::move(onQuit)) {}

    void quit() override { quitRequest(); }

    std::vector<luau::object::DisplayInfo> displays() const override {
        std::vector<luau::object::DisplayInfo> out;

        int count = 0;
        SDL_DisplayID* ids = SDL_GetDisplays(&count);
        if (!ids)
            return out;

        SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        for (int i = 0; i < count; i++) {
            luau::object::DisplayInfo d;
            d.id = static_cast<int>(ids[i]);
            if (const char* n = SDL_GetDisplayName(ids[i]))
                d.name = n;

            SDL_Rect r{};
            if (SDL_GetDisplayBounds(ids[i], &r)) {
                d.x = r.x;
                d.y = r.y;
                d.width = r.w;
                d.height = r.h;
            }
            if (SDL_GetDisplayUsableBounds(ids[i], &r)) {
                d.usableX = r.x;
                d.usableY = r.y;
                d.usableWidth = r.w;
                d.usableHeight = r.h;
            }
            if (const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(ids[i]))
                d.refreshRate = m->refresh_rate;

            float scale = SDL_GetDisplayContentScale(ids[i]);
            d.scale = scale > 0 ? scale : 1.0f;
            d.primary = ids[i] == primary;
            out.push_back(std::move(d));
        }
        SDL_free(ids);
        return out;
    }

    std::string clipboard() const override { return readClipboard(); }
    void setClipboard(const std::string& text) override {
        writeClipboard(text);
    }

    luau::object::Theme theme() const override {
        using luau::object::Theme;
        switch (SDL_GetSystemTheme()) {
            case SDL_SYSTEM_THEME_LIGHT:
                return Theme::Light;
            case SDL_SYSTEM_THEME_DARK:
                return Theme::Dark;
            default:
                return Theme::Unknown;
        }
    }

    double deltaTime() const override { return lastDelta; }

    std::vector<std::string> args() const override { return launchArgs; }
    std::string dataPath() const override {
        return os::appPath.generic_string();
    }

    bool setAboutMenuItem(const std::optional<std::string>& title) override {
        return setAboutMenu && setAboutMenu(title);
    }

    void breakpoint() override {
        if (onBreakpoint)
            onBreakpoint();
    }
};
