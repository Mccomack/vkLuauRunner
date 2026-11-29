export module luauWindowImpl;
import luau;
import window;
import frameDriver;

import std;

export class LuauWindowImpl : public luau::object::LuauWindow {
   private:
    Window& win;
    FrameDriver& frames;

   public:
    LuauWindowImpl(Window& window, FrameDriver& frameDriver)
        : win(window),
          frames(frameDriver) {}

    std::string title() const override { return win.title(); }
    void setTitle(const std::string& title) override { win.setTitle(title); }

    std::pair<int, int> size() const override { return win.size(); }
    void setSize(int width, int height) override { win.setSize(width, height); }

    std::pair<int, int> pixelSize() const override {
        return win.queryPixelSize();
    }

    std::pair<int, int> position() const override { return win.position(); }
    void setPosition(int x, int y) override { win.setPosition(x, y); }

    bool resizable() const override { return win.resizable(); }
    void setResizable(bool resizable) override { win.setResizable(resizable); }

    std::string mode() const override {
        switch (win.mode()) {
            case Window::Mode::eFullscreen:
                return "Fullscreen";
            case Window::Mode::eBorderless:
                return "Borderless";
            case Window::Mode::eWindowed:
                break;
        }
        return "Windowed";
    }
    void setMode(const std::string& mode) override {
        if (mode == "Fullscreen")
            win.setMode(Window::Mode::eFullscreen);
        else if (mode == "Borderless")
            win.setMode(Window::Mode::eBorderless);
        else
            win.setMode(Window::Mode::eWindowed);
    }

    bool visible() const override { return win.visible(); }
    void setVisible(bool visible) override { win.setVisible(visible); }

    bool minimized() const override { return win.isMinimized(); }
    bool focused() const override { return win.isFocused(); }

    void maximize() override { win.maximize(); }
    void restore() override { win.restore(); }
    void minimize() override { win.minimize(); }
    void focus() override { win.focus(); }

    int fpsLimit() const override { return frames.getFpsLimit(); }
    void setFpsLimit(int fps) override { frames.setFpsLimit(fps); }
};
