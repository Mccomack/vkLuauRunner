#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import window;

namespace {
    class WindowTest : public ::testing::Test {
       protected:
        std::unique_ptr<Window> win;

        void SetUp() override {
            try {
                win = std::make_unique<Window>(640, 480);
            } catch (const std::exception& e) {
                GTEST_SKIP() << "창을 만들 수 없음: " << e.what();
            }
        }
    };
}

TEST_F(WindowTest, CreatedWithRequestedSize) {
    EXPECT_EQ(win->size(), (std::pair{640, 480}));
}

TEST_F(WindowTest, TitleRoundTrip) {
    win->setTitle("Hello");
    EXPECT_EQ(win->title(), "Hello");
}

TEST_F(WindowTest, SetSizeUpdatesSize) {
    win->setSize(500, 400);
    EXPECT_EQ(win->size(), (std::pair{500, 400}));
}

TEST_F(WindowTest, ResizableToggles) {
    win->setResizable(false);
    EXPECT_FALSE(win->resizable());
    win->setResizable(true);
    EXPECT_TRUE(win->resizable());
}

TEST_F(WindowTest, BorderlessAndBackToWindowed) {
    win->setMode(Window::Mode::eBorderless);
    EXPECT_EQ(win->mode(), Window::Mode::eBorderless);
    win->setMode(Window::Mode::eWindowed);
    EXPECT_EQ(win->mode(), Window::Mode::eWindowed);
}

TEST_F(WindowTest, HideAndShow) {
    win->setVisible(false);
    EXPECT_FALSE(win->visible());
    win->setVisible(true);
    EXPECT_TRUE(win->visible());
}

TEST_F(WindowTest, PixelSizeAtLeastLogicalSize) {
    auto [pw, ph] = win->queryPixelSize();
    auto [w, h] = win->size();
    EXPECT_GE(pw, w);
    EXPECT_GE(ph, h);
}

TEST_F(WindowTest, DefaultsAreWindowedAndNotMinimized) {
    EXPECT_EQ(win->mode(), Window::Mode::eWindowed);
    EXPECT_FALSE(win->isMinimized());
}

TEST_F(WindowTest, HiddenWindowCountsAsMinimizedForDrawing) {
    EXPECT_FALSE(win->isMinimizedFlagSet());

    win->setVisible(false);
    EXPECT_TRUE(win->isMinimizedFlagSet());

    win->setVisible(true);
    if (!(SDL_GetWindowFlags(*win) & (SDL_WINDOW_OCCLUDED | SDL_WINDOW_MINIMIZED)))
        EXPECT_FALSE(win->isMinimizedFlagSet());
}

TEST(WindowHidden, CreatedHiddenSkipsDrawingUntilShown) {
    std::unique_ptr<Window> win;
    try {
        win = std::make_unique<Window>(64, 64, false);
    } catch (const std::exception& e) {
        GTEST_SKIP() << "창을 만들 수 없음: " << e.what();
    }
    EXPECT_TRUE(win->isMinimizedFlagSet());
}

TEST_F(WindowTest, CachedMetricsFollowRefresh) {
    EXPECT_EQ(win->cachedSize(), (std::pair{640, 480}));
    EXPECT_GT(win->cachedDensity(), 0.0f);

    win->setSize(500, 400);
    EXPECT_EQ(win->cachedSize(), (std::pair{640, 480}));
    win->refreshMetrics();
    EXPECT_EQ(win->cachedSize(), (std::pair{500, 400}));
}

TEST_F(WindowTest, StartsWithActualPixelSize) {
    auto [pw, ph] = win->queryPixelSize();
    EXPECT_EQ(
        win->getPixelSize(),
        (std::pair{static_cast<uint32_t>(pw), static_cast<uint32_t>(ph)})
    );
}

TEST_F(WindowTest, FinalSizeDoesNotRequestSwapchainRecreation) {
    win->resetSizeChangedFlag();
    win->setFinalSize(500, 400);
    EXPECT_FALSE(win->isSizeChangedFlagSet());
    EXPECT_EQ(win->getFinalSize(), (std::pair{500u, 400u}));
}

TEST_F(WindowTest, SamePixelSizeDoesNotRequestSwapchainRecreation) {
    win->setPixelSize(1000, 800);
    win->resetSizeChangedFlag();
    win->setPixelSize(1000, 800);
    EXPECT_FALSE(win->isSizeChangedFlagSet());
}

TEST_F(WindowTest, ChangedPixelSizeRequestsSwapchainRecreation) {
    win->setPixelSize(1000, 800);
    win->resetSizeChangedFlag();
    win->setPixelSize(1000, 801);
    EXPECT_TRUE(win->isSizeChangedFlagSet());
}
