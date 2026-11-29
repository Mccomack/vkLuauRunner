#include <gtest/gtest.h>
import std;
import window;
import luauWindowImpl;
import frameDriver;

namespace {
    class LuauWindowImplTest : public ::testing::Test {
       protected:
        std::unique_ptr<Window> win;
        FrameDriver frames{[] {}};
        std::unique_ptr<LuauWindowImpl> impl;

        void SetUp() override {
            try {
                win = std::make_unique<Window>(640, 480);
            } catch (const std::exception& e) {
                GTEST_SKIP() << "창을 만들 수 없음: " << e.what();
            }
            impl = std::make_unique<LuauWindowImpl>(*win, frames);
        }
    };
}

TEST_F(LuauWindowImplTest, ForwardsTitleAndSizeToWindow) {
    impl->setTitle("Hello");
    impl->setSize(500, 400);
    EXPECT_EQ(win->title(), "Hello");
    EXPECT_EQ(win->size(), (std::pair{500, 400}));
    EXPECT_EQ(impl->title(), "Hello");
    EXPECT_EQ(impl->size(), (std::pair{500, 400}));
}

TEST_F(LuauWindowImplTest, ModeMapsBetweenStringAndEnum) {
    impl->setMode("Borderless");
    EXPECT_EQ(win->mode(), Window::Mode::eBorderless);
    EXPECT_EQ(impl->mode(), "Borderless");

    impl->setMode("Windowed");
    EXPECT_EQ(win->mode(), Window::Mode::eWindowed);
    EXPECT_EQ(impl->mode(), "Windowed");
}

TEST_F(LuauWindowImplTest, VisibleAndResizableForwarded) {
    impl->setVisible(false);
    EXPECT_FALSE(win->visible());
    impl->setVisible(true);
    EXPECT_TRUE(impl->visible());

    impl->setResizable(false);
    EXPECT_FALSE(win->resizable());
}

TEST_F(LuauWindowImplTest, PixelSizeComesFromSdlNotCachedFlag) {
    win->setPixelSize(1, 1);
    EXPECT_EQ(impl->pixelSize(), win->queryPixelSize());
}

TEST_F(LuauWindowImplTest, FpsLimitForwardedToFrameDriver) {
    impl->setFpsLimit(144);
    EXPECT_EQ(frames.getFpsLimit(), 144);
    EXPECT_EQ(impl->fpsLimit(), 144);

    impl->setFpsLimit(0);
    EXPECT_EQ(impl->fpsLimit(), 0);
}
