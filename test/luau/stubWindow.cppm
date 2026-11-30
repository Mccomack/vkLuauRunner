export module stubWindow;
import luau;
import menumodel;
import std;

// 모든 조회가 고정값인 창. 800x600, 밀도 2
export namespace testing_support {
    struct StubWindow : luau::object::LuauWindow {
        std::string title() const override { return "Window"; }
        void setTitle(const std::string&) override {}
        std::pair<int, int> size() const override { return {800, 600}; }
        void setSize(int, int) override {}
        std::pair<int, int> pixelSize() const override { return {1600, 1200}; }
        std::pair<int, int> position() const override { return {0, 0}; }
        void setPosition(int, int) override {}
        bool resizable() const override { return true; }
        void setResizable(bool) override {}
        std::string mode() const override { return "Windowed"; }
        void setMode(const std::string&) override {}
        bool visible() const override { return true; }
        void setVisible(bool) override {}
        bool minimized() const override { return false; }
        bool focused() const override { return true; }
        void maximize() override {}
        void restore() override {}
        void minimize() override {}
        void focus() override {}
        int fpsLimit() const override { return 60; }
        void setFpsLimit(int) override {}
        bool keyDown(const std::string&) const override { return false; }
        bool mouseButtonDown(const std::string&) const override { return false; }
        std::pair<float, float> mousePosition() const override { return {0, 0}; }
        bool mouseInside() const override { return true; }
        float menuBarHeight() const override { return 0; }
        std::string menuBarKind() const override { return "None"; }
        void setMenu(const menu::Menu&) override {}
        void clearMenu() override {}
        void updateMenuItem(
            const std::string&,
            const std::optional<std::string>&,
            const std::optional<bool>&,
            const std::optional<bool>&
        ) override {}
        bool textInput() const override { return false; }
        void setTextInput(bool) override {}
        bool relativeMouse() const override { return false; }
        void setRelativeMouse(bool) override {}
        bool cursorVisible() const override { return true; }
        void setCursorVisible(bool) override {}
        bool closed() const override { return false; }
        bool maximized() const override { return false; }
        float pixelDensity() const override { return 2.0f; }
        int displayId() const override { return 1; }
        bool alwaysOnTop() const override { return false; }
        void setAlwaysOnTop(bool) override {}
        float opacity() const override { return 1.0f; }
        void setOpacity(float) override {}
        std::pair<int, int> minSize() const override { return {0, 0}; }
        void setMinSize(int, int) override {}
        std::optional<menu::Item> menuItem(const std::string&) const override {
            return std::nullopt;
        }
        std::vector<luau::object::TouchPoint> touches() const override {
            return {};
        }
        void showContextMenu(const menu::Menu&, float, float) override {}
    };
}
