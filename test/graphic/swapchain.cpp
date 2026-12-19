#include <gtest/gtest.h>
import std;
import vulkan;
import graphic;

TEST(Swapchain, SurfaceFormatPrefersSrgbBgra) {
    std::vector<vk::SurfaceFormatKHR> formats{
        {vk::Format::eR8G8B8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear},
        {vk::Format::eB8G8R8A8Srgb, vk::ColorSpaceKHR::eSrgbNonlinear},
    };

    auto chosen = graphic::swapchain::chooseSwapSurfaceFormat(formats);
    EXPECT_EQ(chosen.format, vk::Format::eB8G8R8A8Srgb);
}

TEST(Swapchain, SurfaceFormatFallsBackToFirst) {
    std::vector<vk::SurfaceFormatKHR> formats{
        {vk::Format::eR8G8B8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear},
        {vk::Format::eB8G8R8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear},
    };

    auto chosen = graphic::swapchain::chooseSwapSurfaceFormat(formats);
    EXPECT_EQ(chosen.format, vk::Format::eR8G8B8A8Unorm);
}

TEST(Swapchain, SurfaceFormatRequiresSrgbColorSpace) {
    std::vector<vk::SurfaceFormatKHR> formats{
        {vk::Format::eR8G8B8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear},
        {vk::Format::eB8G8R8A8Srgb, vk::ColorSpaceKHR::eExtendedSrgbLinearEXT},
    };

    auto chosen = graphic::swapchain::chooseSwapSurfaceFormat(formats);
    EXPECT_EQ(chosen.format, vk::Format::eR8G8B8A8Unorm);
}

TEST(Swapchain, PresentModePrefersMailbox) {
    std::vector<vk::PresentModeKHR> modes{
        vk::PresentModeKHR::eFifo,
        vk::PresentModeKHR::eMailbox,
        vk::PresentModeKHR::eImmediate,
    };

    EXPECT_EQ(
        graphic::swapchain::chooseSwapPresentMode(modes, true),
        vk::PresentModeKHR::eMailbox
    );
}

TEST(Swapchain, PresentModeFallsBackToFifo) {
    std::vector<vk::PresentModeKHR> modes{vk::PresentModeKHR::eImmediate};

    EXPECT_EQ(
        graphic::swapchain::chooseSwapPresentMode(modes, true),
        vk::PresentModeKHR::eFifo
    );
}

TEST(Swapchain, PresentModeWithoutVsyncPrefersImmediate) {
    std::vector<vk::PresentModeKHR> modes{
        vk::PresentModeKHR::eFifo,
        vk::PresentModeKHR::eMailbox,
        vk::PresentModeKHR::eImmediate,
    };

    EXPECT_EQ(
        graphic::swapchain::chooseSwapPresentMode(modes, false),
        vk::PresentModeKHR::eImmediate
    );
}

TEST(Swapchain, PresentModeWithoutVsyncFallsBackToFifo) {
    std::vector<vk::PresentModeKHR> modes{vk::PresentModeKHR::eFifo};

    EXPECT_EQ(
        graphic::swapchain::chooseSwapPresentMode(modes, false),
        vk::PresentModeKHR::eFifo
    );
}

TEST(Swapchain, PresentModeWithoutVsyncFallsBackToMailbox) {
    std::vector<vk::PresentModeKHR> modes{
        vk::PresentModeKHR::eFifo, vk::PresentModeKHR::eMailbox
    };

    EXPECT_EQ(
        graphic::swapchain::chooseSwapPresentMode(modes, false),
        vk::PresentModeKHR::eMailbox
    );
}

TEST(Swapchain, MinImageCountDefaultsToThree) {
    vk::SurfaceCapabilitiesKHR caps{.minImageCount = 2, .maxImageCount = 0};

    EXPECT_EQ(graphic::swapchain::chooseSwapMinImageCount(caps), 3u);
}

TEST(Swapchain, MinImageCountRespectsLargerDriverMinimum) {
    vk::SurfaceCapabilitiesKHR caps{.minImageCount = 5, .maxImageCount = 0};

    EXPECT_EQ(graphic::swapchain::chooseSwapMinImageCount(caps), 5u);
}

TEST(Swapchain, MinImageCountClampedToMax) {
    vk::SurfaceCapabilitiesKHR caps{.minImageCount = 2, .maxImageCount = 2};

    EXPECT_EQ(graphic::swapchain::chooseSwapMinImageCount(caps), 2u);
}
