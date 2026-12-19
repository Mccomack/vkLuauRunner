module;
#include <cstdint>

export module graphic:swapchain;
import :common;

import window;

import std;

import vulkan;

export namespace graphic::swapchain {
    vk::SurfaceFormatKHR chooseSwapSurfaceFormat(
        const std::vector<vk::SurfaceFormatKHR>& avaliableFormats
    );
    // vsync false는 IMMEDIATE, 미지원이면 vsync true와 같은 선택
    vk::PresentModeKHR chooseSwapPresentMode(
        const std::vector<vk::PresentModeKHR>& avaliablePresentModes,
        bool vsync
    );
    vk::Extent2D chooseSwapExtent(
        const vk::SurfaceCapabilitiesKHR& capabilities,
        const Window& window
    );
    uint32_t chooseSwapMinImageCount(
        const vk::SurfaceCapabilitiesKHR& surfaceCapabilities
    );
    bool supportsTopLeftPresent(
        const vk::raii::PhysicalDevice& physicalDevice,
        const vk::raii::SurfaceKHR& surface,
        vk::PresentModeKHR presentMode
    );

    std::pair<vk::raii::SwapchainKHR, vk::Extent2D> createSwapChain(
        const vk::raii::PhysicalDevice& physicalDevice,
        const vk::raii::Device& device,
        const vk::raii::SurfaceKHR& surface,
        const Window& window,
        bool vsync,
        vk::SwapchainKHR oldSwapchain = nullptr
    );
    std::vector<vk::Image> createImages(
        const vk::raii::Device& device,
        const vk::raii::SwapchainKHR& swapChain
    );
    std::vector<vk::raii::ImageView> createImageViews(
        const vk::raii::Device& device,
        const std::vector<vk::Image>& swapChainImages,
        vk::SurfaceFormatKHR swapChainSurfaceFormat
    );
}

vk::SurfaceFormatKHR graphic::swapchain::chooseSwapSurfaceFormat(
    const std::vector<vk::SurfaceFormatKHR>& avaliableFormats
) {
    for (const vk::SurfaceFormatKHR& avaliableFormat : avaliableFormats) {
        if (avaliableFormat.format == vk::Format::eB8G8R8A8Srgb &&
            avaliableFormat.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear) {
            return avaliableFormat;
        }
    }

    return avaliableFormats[0];
}

vk::PresentModeKHR graphic::swapchain::chooseSwapPresentMode(
    const std::vector<vk::PresentModeKHR>& avaliablePresentModes,
    bool vsync
) {
    if (!vsync &&
        std::ranges::contains(
            avaliablePresentModes, vk::PresentModeKHR::eImmediate
        ))
        return vk::PresentModeKHR::eImmediate;

    for (const vk::PresentModeKHR& avaliablePresentMode :
         avaliablePresentModes) {
        if (avaliablePresentMode == vk::PresentModeKHR::eMailbox) {
            return avaliablePresentMode;
        }
    }

    return vk::PresentModeKHR::eFifo;
}

vk::Extent2D graphic::swapchain::chooseSwapExtent(
    const vk::SurfaceCapabilitiesKHR& capabilities,
    const Window& window
) {
    if (capabilities.currentExtent.width !=
        std::numeric_limits<uint32_t>::max()) {
        return capabilities.currentExtent;
    }

    auto [width, height] = window.getPixelSize();

    vk::Extent2D actualExtend{
        static_cast<uint32_t>(width), static_cast<uint32_t>(height)
    };

    actualExtend.width = std::clamp(
        actualExtend.width,
        capabilities.minImageExtent.width,
        capabilities.maxImageExtent.width
    );
    actualExtend.height = std::clamp(
        actualExtend.height,
        capabilities.minImageExtent.height,
        capabilities.maxImageExtent.height
    );

    return actualExtend;
}

uint32_t graphic::swapchain::chooseSwapMinImageCount(
    const vk::SurfaceCapabilitiesKHR& surfaceCapabilities
) {
    uint32_t minImageCount = std::max(3u, surfaceCapabilities.minImageCount);

    if ((0 < surfaceCapabilities.maxImageCount) &&
        (surfaceCapabilities.maxImageCount < minImageCount)) {
        minImageCount = surfaceCapabilities.maxImageCount;
    }

    return minImageCount;
}

// 스케일링 지원은 present mode마다 다름
bool graphic::swapchain::supportsTopLeftPresent(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::SurfaceKHR& surface,
    vk::PresentModeKHR presentMode
) {
    vk::SurfacePresentModeKHR presentModeInfo{.presentMode = presentMode};
    vk::PhysicalDeviceSurfaceInfo2KHR surfaceInfo{
        .pNext = &presentModeInfo, .surface = *surface
    };

    auto chain = physicalDevice.getSurfaceCapabilities2KHR<
        vk::SurfaceCapabilities2KHR,
        vk::SurfacePresentScalingCapabilitiesKHR>(surfaceInfo);
    const auto& scaling =
        chain.get<vk::SurfacePresentScalingCapabilitiesKHR>();

    return (scaling.supportedPresentScaling &
            vk::PresentScalingFlagBitsKHR::eOneToOne) &&
           (scaling.supportedPresentGravityX &
            vk::PresentGravityFlagBitsKHR::eMin) &&
           (scaling.supportedPresentGravityY &
            vk::PresentGravityFlagBitsKHR::eMin);
}

std::pair<vk::raii::SwapchainKHR, vk::Extent2D>
graphic::swapchain::createSwapChain(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::Device& device,
    const vk::raii::SurfaceKHR& surface,
    const Window& window,
    bool vsync,
    vk::SwapchainKHR oldSwapchain
) {
    graphic::QueueFamilyIndices indices =
        graphic::findQueueFamilies(physicalDevice, surface);
    graphic::SwapChainSupportDetails swapChainSupport =
        graphic::querySwapChainSupport(physicalDevice, surface);

    vk::SurfaceFormatKHR surfaceFormat =
        chooseSwapSurfaceFormat(swapChainSupport.formats);
    vk::PresentModeKHR presentMode =
        chooseSwapPresentMode(swapChainSupport.presentModes, vsync);
    vk::Extent2D extent =
        chooseSwapExtent(swapChainSupport.capabilities, window);

    uint32_t imageCount =
        chooseSwapMinImageCount(swapChainSupport.capabilities);

    vk::SwapchainCreateInfoKHR createInfo{
        .surface = *surface,
        .minImageCount = imageCount,
        .imageFormat = surfaceFormat.format,
        .imageColorSpace = surfaceFormat.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage = vk::ImageUsageFlagBits::eColorAttachment,
        .imageSharingMode = vk::SharingMode::eExclusive,
        .preTransform = swapChainSupport.capabilities.currentTransform,
        .compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque,
        .presentMode = presentMode,
        .clipped = true,
        .oldSwapchain = oldSwapchain
    };

    // 창 크기와 다른 동안 늘리지 않고 좌상단에 붙임 (미지원이면 기본 동작)
    vk::SwapchainPresentScalingCreateInfoKHR scalingInfo{
        .scalingBehavior = vk::PresentScalingFlagBitsKHR::eOneToOne,
        .presentGravityX = vk::PresentGravityFlagBitsKHR::eMin,
        .presentGravityY = vk::PresentGravityFlagBitsKHR::eMin
    };
    if (supportsTopLeftPresent(physicalDevice, surface, presentMode))
        createInfo.pNext = &scalingInfo;

    uint32_t queueFamilyIndices[] = {
        indices.graphicsFamily.value(), indices.presentFamily.value()
    };

    if (indices.graphicsFamily != indices.presentFamily) {
        createInfo.imageSharingMode = vk::SharingMode::eConcurrent;
        createInfo.queueFamilyIndexCount = 2;
        createInfo.pQueueFamilyIndices = queueFamilyIndices;
    }

    vk::raii::SwapchainKHR swapChain(device, createInfo);

    return {std::move(swapChain), extent};
}

std::vector<vk::Image> graphic::swapchain::createImages(
    const vk::raii::Device& device,
    const vk::raii::SwapchainKHR& swapChain
) {
    std::vector<vk::Image> swapChainImages = swapChain.getImages();

    return swapChainImages;
}

std::vector<vk::raii::ImageView> graphic::swapchain::createImageViews(
    const vk::raii::Device& device,
    const std::vector<vk::Image>& swapChainImages,
    vk::SurfaceFormatKHR swapChainSurfaceFormat
) {
    std::vector<vk::raii::ImageView> imageViews;

    vk::ComponentMapping components{
        .r = vk::ComponentSwizzle::eIdentity,
        .g = vk::ComponentSwizzle::eIdentity,
        .b = vk::ComponentSwizzle::eIdentity,
        .a = vk::ComponentSwizzle::eIdentity
    };

    vk::ImageSubresourceRange subresourceRange{
        .aspectMask = vk::ImageAspectFlagBits::eColor,
        .baseMipLevel = 0,
        .levelCount = 1,
        .baseArrayLayer = 0,
        .layerCount = 1
    };

    vk::ImageViewCreateInfo createInfo{
        .viewType = vk::ImageViewType::e2D,
        .format = swapChainSurfaceFormat.format,

        .components = components,

        .subresourceRange = subresourceRange,
    };

    for (const vk::Image& image : swapChainImages) {
        createInfo.image = image;

        imageViews.emplace_back(device, createInfo);
    }

    return imageViews;
}
