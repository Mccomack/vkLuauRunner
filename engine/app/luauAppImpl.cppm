module;
#include <SDL3/SDL.h>

export module luauAppImpl;
import luau;
import content;
import osinfo;

import std;

export class LuauAppImpl : public luau::object::LuauApp {
   private:
    std::function<void()> quitRequest;

   public:
    // 메인 스레드에서만 갱신: 그린 프레임 수(1초 단위)와 직전 프레임 간격
    std::atomic<int> currentFps{0};
    double lastDelta = 0;
    // 메뉴 백엔드로 이어 줌. 비면 앱 메뉴 없음
    std::function<bool(const std::optional<std::string>&)> setAboutMenu;

    explicit LuauAppImpl(std::function<void()> onQuit)
        : quitRequest(std::move(onQuit)) {}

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

    std::string clipboard() const override {
        char* text = SDL_GetClipboardText();
        if (!text)
            return {};
        std::string out = text;
        SDL_free(text);
        return out;
    }
    void setClipboard(const std::string& text) override {
        if (!SDL_SetClipboardText(text.c_str()))
            throw std::runtime_error(SDL_GetError());
    }

    std::string theme() const override {
        switch (SDL_GetSystemTheme()) {
            case SDL_SYSTEM_THEME_LIGHT:
                return "Light";
            case SDL_SYSTEM_THEME_DARK:
                return "Dark";
            default:
                return "Unknown";
        }
    }

    int fps() const override { return currentFps; }
    double deltaTime() const override { return lastDelta; }

    std::vector<std::string> args() const override { return content::args(); }
    std::string dataPath() const override {
        return os::appPath.generic_string();
    }

    bool setAboutMenuItem(const std::optional<std::string>& title) override {
        return setAboutMenu && setAboutMenu(title);
    }
};
