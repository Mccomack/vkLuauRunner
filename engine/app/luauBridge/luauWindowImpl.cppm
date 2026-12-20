module;
#include <SDL3/SDL.h>

export module luauWindowImpl;
import luau;
import window;
import frameDriver;
import input;
import menu;

import std;

export class LuauWindowImpl : public luau::object::LuauWindow {
   private:
    Window* target;
    FrameDriver& frames;
    input::handler& inputs;
    menu::Backend& menus;
    std::optional<menu::Menu> menu_;
    // 마지막으로 띄운 컨텍스트 메뉴. 닫힌 뒤에도 늦게 온 클릭을 풀려고 남김
    std::optional<menu::Menu> context_;
    // 이보다 앞선 세대의 클릭은 교체 전 메뉴의 것
    std::uintptr_t menuGeneration = 0;
    std::uintptr_t contextGeneration = 0;

    Window& live() const {
        if (!target)
            throw std::runtime_error("window has been closed");
        return *target;
    }

   public:
    LuauWindowImpl(
        Window& window,
        FrameDriver& frameDriver,
        input::handler& inputHandler,
        menu::Backend& menuBackend
    )
        : target(&window),
          frames(frameDriver),
          inputs(inputHandler),
          menus(menuBackend) {}

    // 창이 파괴된 뒤로는 모든 접근이 예외. 파괴 직전에 호출
    void detach() {
        if (target) {
            menus.windowDestroyed(*target);
            inputs.forgetWindow(SDL_GetWindowID(*target));
        }
        target = nullptr;
        menu_.reset();
        context_.reset();
    }

    struct MenuClick {
        std::string id;
        bool checked;
    };

   private:
    // syncBackend: 메뉴바처럼 백엔드에 상태가 남아 있어 맞춰야 할 때
    std::optional<MenuClick> click(menu::Menu& m, int tag, bool syncBackend) {
        const menu::Item* found = menu::itemForTag(m, tag);
        if (!found)
            return std::nullopt;

        menu::Item* item = menu::find(m, found->id);
        if (!item->enabled)
            return std::nullopt;
        if (item->radio) {
            for (menu::Item* changed : menu::selectRadio(m, item->id))
                if (syncBackend)
                    menus.updateItem(*target, menu::tagOf(m, changed->id), *changed);
        } else if (item->kind == menu::Kind::Check) {
            item->checked = !item->checked;
            if (syncBackend)
                menus.updateItem(*target, tag, *item);
        }
        return MenuClick{item->id, item->kind == menu::Kind::Check && item->checked};
    }

   public:
    // 체크 항목은 상태를 뒤집고 라디오는 그룹에서 하나만 남겨 백엔드에 반영.
    // 모르는 태그, 비활성 항목, 메뉴 교체 전 세대(menu::generationOf)는
    // nullopt: 교체나 비활성화 직전에 큐에 들어온 클릭이 늦게 도착할 수 있음
    std::optional<MenuClick> onMenuClick(
        int tag,
        std::uintptr_t generation = menu::generation()
    ) {
        if (!menu_ || !target || generation < menuGeneration)
            return std::nullopt;
        return click(*menu_, tag, true);
    }

    std::optional<MenuClick> onContextMenuClick(
        int tag,
        std::uintptr_t generation = menu::generation()
    ) {
        if (!context_ || !target || generation < contextGeneration)
            return std::nullopt;
        return click(*context_, tag, false);
    }

    void showContextMenu(const menu::Menu& menu, float x, float y) override {
        Window& window = live();
        // 네이티브 팝업은 닫힐 때까지 돌아오지 않고 그동안 클릭이 큐에 들어감
        context_ = menu;
        contextGeneration = menu::nextGeneration();
        try {
            menus.showContextMenu(window, *context_, x, y);
        } catch (...) {
            context_.reset();
            throw;
        }
    }

    std::string title() const override { return live().title(); }
    void setTitle(const std::string& title) override { live().setTitle(title); }

    std::pair<int, int> size() const override { return live().size(); }
    void setSize(int width, int height) override { live().setSize(width, height); }

    std::pair<int, int> pixelSize() const override {
        return live().queryPixelSize();
    }

    std::pair<int, int> position() const override { return live().position(); }
    void setPosition(int x, int y) override { live().setPosition(x, y); }

    bool resizable() const override { return live().resizable(); }
    void setResizable(bool resizable) override { live().setResizable(resizable); }

    luau::object::WindowMode mode() const override {
        using luau::object::WindowMode;
        switch (live().mode()) {
            case Window::Mode::eFullscreen:
                return WindowMode::Fullscreen;
            case Window::Mode::eBorderless:
                return WindowMode::Borderless;
            case Window::Mode::eWindowed:
                break;
        }
        return WindowMode::Windowed;
    }
    void setMode(luau::object::WindowMode mode) override {
        using luau::object::WindowMode;
        switch (mode) {
            case WindowMode::Fullscreen:
                live().setMode(Window::Mode::eFullscreen);
                break;
            case WindowMode::Borderless:
                live().setMode(Window::Mode::eBorderless);
                break;
            case WindowMode::Windowed:
                live().setMode(Window::Mode::eWindowed);
                break;
        }
    }

    bool visible() const override { return live().visible(); }
    void setVisible(bool visible) override { live().setVisible(visible); }

    bool minimized() const override { return live().isMinimized(); }
    bool focused() const override { return live().isFocused(); }

    void maximize() override { live().maximize(); }
    void restore() override { live().restore(); }
    void minimize() override { live().minimize(); }
    void focus() override { live().focus(); }

    int fpsLimit() const override { return frames.getFpsLimit(); }
    void setFpsLimit(int fps) override { frames.setFpsLimit(fps); }
    int fps() const override { return frames.getFps(); }
    bool vsync() const override { return frames.getVSync(); }
    void setVSync(bool enabled) override { frames.setVSync(enabled); }

    bool keyDown(input::keyboard key) const override {
        return focused() && inputs.isKeyDown(key);
    }

    bool mouseButtonDown(input::mouseButton button) const override {
        return inputs.isMouseDown(SDL_GetWindowID(live()), button);
    }

    std::pair<float, float> mousePosition() const override {
        return inputs.mousePosition(SDL_GetWindowID(live()));
    }
    bool mouseInside() const override {
        return inputs.isMouseInside(SDL_GetWindowID(live()));
    }

    float menuBarHeight() const override {
        return menus.topInset(live());
    }

    luau::object::MenuBarKind menuBarKind() const override {
        using luau::object::MenuBarKind;
        switch (menus.kind()) {
            case menu::BackendKind::Native:
                return MenuBarKind::Native;
            case menu::BackendKind::Virtual:
                return MenuBarKind::Virtual;
            case menu::BackendKind::None:
                break;
        }
        return MenuBarKind::None;
    }

    void setMenu(const menu::Menu& menu) override {
        menus.setMenu(live(), menu);
        menu_ = menu;
        menuGeneration = menu::nextGeneration();
    }

    void clearMenu() override {
        if (!menu_)
            return;
        menus.clearMenu(live());
        menu_.reset();
    }

    void updateMenuItem(
        const std::string& id,
        const std::optional<std::string>& title,
        const std::optional<bool>& enabled,
        const std::optional<bool>& checked
    ) override {
        if (!menu_)
            throw std::invalid_argument("the window has no menu");

        menu::Item* item = menu::find(*menu_, id);
        if (!item)
            throw std::invalid_argument(
                std::format("unknown menu item '{}'", id)
            );
        if (checked && item->kind != menu::Kind::Check)
            throw std::invalid_argument(
                std::format("menu item '{}' is not a check item", id)
            );
        if (title && title->empty())
            throw std::invalid_argument("a menu item needs a Title");
        if (title) {
            menu::requireValidTitle(*title);
            item->title = *title;
        }
        if (enabled)
            item->enabled = *enabled;
        Window& window = live();
        if (checked && *checked && item->radio) {
            for (menu::Item* changed : menu::selectRadio(*menu_, id))
                if (changed != item)
                    menus.updateItem(
                        window, menu::tagOf(*menu_, changed->id), *changed
                    );
        } else if (checked) {
            item->checked = *checked;
        }

        menus.updateItem(window, menu::tagOf(*menu_, id), *item);
    }

    bool textInput() const override { return SDL_TextInputActive(live()); }
    void setTextInput(bool enabled) override {
        bool ok = enabled ? SDL_StartTextInput(live())
                          : SDL_StopTextInput(live());
        if (!ok)
            throw std::runtime_error(SDL_GetError());
    }

    bool relativeMouse() const override {
        return SDL_GetWindowRelativeMouseMode(live());
    }
    void setRelativeMouse(bool enabled) override {
        if (!SDL_SetWindowRelativeMouseMode(live(), enabled))
            throw std::runtime_error(SDL_GetError());
    }

    bool cursorVisible() const override { return SDL_CursorVisible(); }
    void setCursorVisible(bool visible) override {
        bool ok = visible ? SDL_ShowCursor() : SDL_HideCursor();
        if (!ok)
            throw std::runtime_error(SDL_GetError());
    }

    bool closed() const override { return !target; }
    bool maximized() const override {
        return (SDL_GetWindowFlags(live()) & SDL_WINDOW_MAXIMIZED) != 0;
    }
    float pixelDensity() const override {
        return SDL_GetWindowPixelDensity(live());
    }
    int displayId() const override {
        return static_cast<int>(SDL_GetDisplayForWindow(live()));
    }

    bool alwaysOnTop() const override {
        return (SDL_GetWindowFlags(live()) & SDL_WINDOW_ALWAYS_ON_TOP) != 0;
    }
    void setAlwaysOnTop(bool enabled) override {
        if (!SDL_SetWindowAlwaysOnTop(live(), enabled))
            throw std::runtime_error(SDL_GetError());
    }
    float opacity() const override {
        float v = SDL_GetWindowOpacity(live());
        return v < 0 ? 1.0f : v;
    }
    void setOpacity(float value) override {
        if (!SDL_SetWindowOpacity(live(), value))
            throw std::runtime_error(SDL_GetError());
    }
    std::pair<int, int> minSize() const override {
        int w = 0, h = 0;
        SDL_GetWindowMinimumSize(live(), &w, &h);
        return {w, h};
    }
    void setMinSize(int width, int height) override {
        if (!SDL_SetWindowMinimumSize(live(), width, height))
            throw std::runtime_error(SDL_GetError());
    }

    std::optional<menu::Menu> menu() const override { return menu_; }

    std::optional<menu::Item> menuItem(const std::string& id) const override {
        if (!menu_)
            return std::nullopt;
        const menu::Item* item = menu::find(*menu_, id);
        if (!item)
            return std::nullopt;
        menu::Item copy = *item;
        copy.children.clear();
        return copy;
    }

    std::vector<luau::object::TouchPoint> touches() const override {
        auto [w, h] = live().size();
        std::vector<luau::object::TouchPoint> out;
        for (const input::touchPoint& t : inputs.touches(SDL_GetWindowID(live())))
            out.push_back({
                static_cast<double>(t.finger),
                t.x * static_cast<float>(w),
                t.y * static_cast<float>(h),
                t.pressure,
            });
        return out;
    }
};
