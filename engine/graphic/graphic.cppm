module;
#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

export module graphic;

import :validationLayer;
import :device;
export import :swapchain;
import :pipeline;
import :command;
import :synchronization;
import :buffer;
import :descriptor;
import :uniformBufferObject;
export import :common;
export import :text;

import projinfo;
import osinfo;
import content;
import logger;

import window;

import std;

import vulkan;

export namespace graphic {
    class app;
}

class graphic::app {
    uint32_t currentFrame = 0;
    mutable std::mutex renderMutex;

    const std::vector<graphic::Vertex> vertices = {
        {{-0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}},
        {{0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        {{0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
        {{-0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}}
    };

    const std::vector<uint16_t> indices = {0, 1, 2, 2, 3, 0};

    vk::raii::Context context;
    vk::raii::Instance instance = nullptr;
    vk::raii::SurfaceKHR surface = nullptr;

    vk::raii::DebugUtilsMessengerEXT debugMessenger = nullptr;

    vk::raii::PhysicalDevice physicalDevice = nullptr;
    vk::raii::Device device = nullptr;
    vk::raii::Queue graphicsQueue = nullptr;
    vk::raii::Queue presentQueue = nullptr;

    vk::raii::SwapchainKHR swapChain = nullptr;
    std::vector<vk::Image> swapChainImages;
    vk::SurfaceFormatKHR swapChainSurfaceFormat;
    vk::Extent2D swapChainExtent;
    std::vector<vk::raii::ImageView> swapChainImageViews;

    vk::raii::DescriptorSetLayout descriptorSetLayout = nullptr;
    vk::raii::DescriptorPool descriptorPool = nullptr;
    std::vector<vk::raii::DescriptorSet> descriptorSets;

    vk::raii::PipelineLayout pipelineLayout = nullptr;
    vk::raii::Pipeline graphicsPipeline = nullptr;

    vk::raii::CommandPool commandPool = nullptr;

    graphic::Buffer indexBuffers;
    graphic::Buffer vertexBuffers;

    std::vector<vk::raii::Buffer> uniformBuffers;
    std::vector<vk::raii::DeviceMemory> uniformBufferMemories;
    std::vector<void*> uniformBufferMapped;

    std::vector<vk::raii::CommandBuffer> commandBuffers;

    std::vector<vk::raii::Semaphore> imageAvaliableSemaphores;
    std::vector<vk::raii::Semaphore> renderFinishedSemaphores;
    std::vector<vk::raii::Fence> inFlightFences;
    std::vector<vk::raii::Fence> presentFences;

    std::optional<graphic::text::Renderer> textRenderer;

    void createInstance();

    void recreateSwapchain(bool forced = false);

    void initVulkan();

    void cleanupSwapchain();

   public:
    Window& window;

    app(Window& window_)
        : window(window_) {
        initVulkan();
    };
    ~app() { cleanup(); };

    void drawFrame();

    void drawText(
        std::string_view utf8,
        glm::vec2 pos,
        float pixelSize,
        glm::vec4 color = glm::vec4(1.0f)
    );
    void clearText();
    glm::vec2 measureText(std::string_view utf8, float pixelSize) const;

    void cleanup();
};

void graphic::app::createInstance() {
    if (validationLayer::enableValidationLayers &&
        !validationLayer::checkValidationLayerSupport(context))
        throw std::runtime_error(
            "validation layers requested, but not available!"
        );

    constexpr vk::ApplicationInfo appInfo{
        .pApplicationName = "Hello Quadrangle",
        .applicationVersion = vk::makeVersion(1, 0, 0),
        .pEngineName = project::name.data(),
        .engineVersion = vk::makeVersion(
            project::versionMajor, project::versionMinor, project::versionPatch
        ),
        .apiVersion = vk::ApiVersion14
    };

    vk::InstanceCreateInfo createInfo{};
    createInfo.pApplicationInfo = &appInfo;

    // instance layers
    std::vector<const char*> requiredLayers;
    if (validationLayer::enableValidationLayers)
        requiredLayers.assign(
            validationLayer::validationLayers.begin(),
            validationLayer::validationLayers.end()
        );

    auto layerProperties = context.enumerateInstanceLayerProperties();
    auto unsupportedLayer = std::ranges::find_if(
        requiredLayers, [&layerProperties](auto const& requiredLayer) {
            return std::ranges::none_of(
                layerProperties, [requiredLayer](auto const& layerProperty) {
                    return strcmp(layerProperty.layerName, requiredLayer) == 0;
                }
            );
        }
    );

    if (unsupportedLayer != requiredLayers.end())
        throw std::runtime_error(
            std::format(
                "Required layer not supported: {}",
                std::string(*unsupportedLayer)
            )
        );

    createInfo.enabledLayerCount = static_cast<uint32_t>(requiredLayers.size());
    createInfo.ppEnabledLayerNames = requiredLayers.data();

    // vaildation layer support
    vk::DebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
    if (validationLayer::enableValidationLayers) {
        validationLayer::populateDebugMessengerCreateInfo(debugCreateInfo);
        createInfo.pNext = &debugCreateInfo;
    } else {
        createInfo.pNext = nullptr;
    }

    // instance extensions
    std::vector<const char*> requiredExtensions;

    std::span<const char*> windowExtensions =
        window.getRequiredInstanceExtensions();

    for (int i = 0; i < windowExtensions.size(); i++)
        requiredExtensions.push_back(windowExtensions[i]);

    validationLayer::pushRequiredInstanceExtensions(requiredExtensions);

    requiredExtensions.push_back(vk::KHRGetSurfaceCapabilities2ExtensionName);
    requiredExtensions.push_back(vk::EXTSurfaceMaintenance1ExtensionName);

    // macOS Settings
    if (os::os == os::macOS) {
        requiredExtensions.push_back(
            vk::KHRPortabilityEnumerationExtensionName
        );
        requiredExtensions.push_back(
            vk::KHRGetPhysicalDeviceProperties2ExtensionName
        );

        createInfo.flags |=
            vk::InstanceCreateFlagBits::eEnumeratePortabilityKHR;
    }

    // put instance extensions
    createInfo.enabledExtensionCount = (uint32_t)requiredExtensions.size();
    createInfo.ppEnabledExtensionNames = requiredExtensions.data();

    Logger::Debug("Enabled instance extensions: ");

    for (const char* extension : requiredExtensions)
        Logger::Debugf("\t{}", extension);

    instance = vk::raii::Instance(context, createInfo);
}

void graphic::app::recreateSwapchain(bool forced) {
    // TODO: return when window.isMinimumFlagSet() after window impl
    // 주석을 주석 처리할 수는 없나

    if (window.isMinimizedFlagSet())
        return;

    if (not forced) {
        if (not window.isSizeChangedFlagSet())
            return;
    }

    window.resetSizeChangedFlag();

    auto [width, height] = window.getPixelSize();
    // while (width == 0 || height == 0) {
    //     device.waitIdle();
    //     std::tie(width, height) = window.getPixelSize();
    // }

    device.waitIdle();

    cleanupSwapchain();

    swapChain = swapchain::createSwapChain(
        physicalDevice, device, surface, window, swapChain
    );

    SwapChainSupportDetails swapchainSupport =
        querySwapChainSupport(physicalDevice, surface);
    swapChainSurfaceFormat =
        swapchain::chooseSwapSurfaceFormat(swapchainSupport.formats);
    swapChainExtent =
        swapchain::chooseSwapExtent(swapchainSupport.capabilities, window);

    swapChainImages = swapchain::createImages(device, swapChain);
    swapChainImageViews = swapchain::createImageViews(
        device, swapChainImages, swapChainSurfaceFormat
    );

    if (swapChainImages.size() != renderFinishedSemaphores.size()) {
        // for (size_t i = 0; i < imageAvaliableSemaphores.size(); i++) {
        //     vkDestroySemaphore(device, renderFinishedSemaphores[i], nullptr);
        // }

        renderFinishedSemaphores.clear();

        for (size_t i = 0; i < swapChainImages.size(); i++) {
            renderFinishedSemaphores.push_back(
                std::move(synchronization::craeteSemaphore(device))
            );
        }
    }
}

void graphic::app::drawFrame() {
    std::scoped_lock lock(renderMutex);

    if (window.isMinimizedFlagSet())
        return;

    {
        auto result = device.waitForFences(
            *presentFences[currentFrame], vk::True, UINT64_MAX
        );

        if (result != vk::Result::eSuccess)
            throw std::runtime_error("cannot wait for fence(presentFence)");
    }

    recreateSwapchain();

    auto [result, imageIndex] = swapChain.acquireNextImage(
        UINT64_MAX, *imageAvaliableSemaphores[currentFrame], nullptr
    );
    if (result == vk::Result::eErrorOutOfDateKHR) {
        recreateSwapchain(true);

        return;
    } else if (
        result == vk::Result::eSuboptimalKHR || window.isSizeChangedFlagSet()
    ) {
        // vk::PipelineStageFlags waitStage =
        //     vk::PipelineStageFlagBits::eBottomOfPipe;
        // vk::SubmitInfo submitInfo{
        //     .waitSemaphoreCount = 1,
        //     .pWaitSemaphores = &*imageAvaliableSemaphores[currentFrame],
        //     .pWaitDstStageMask = &waitStage
        // };

        // graphicsQueue.submit(submitInfo, nullptr);
        // graphicsQueue.waitIdle();

        // recreateSwapchain();
        // currentFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;

        // return drawFrame();
        // // return;
    } else if (result != vk::Result::eSuccess) {
        assert(
            result == vk::Result::eTimeout || result == vk::Result::eNotReady
        );

        throw std::runtime_error("cannot acquire swapchain image");
    }

    device.resetFences(*presentFences[currentFrame]);

    std::ignore = device.waitForFences(
        *inFlightFences[currentFrame], vk::True, UINT64_MAX
    );
    device.resetFences(*inFlightFences[currentFrame]);

    commandBuffers[currentFrame].reset();

    uniformBufferObject::updateUniformBuffer(
        swapChainExtent, uniformBufferMapped[currentFrame]
    );

    RenderStateView renderState{
        .graphicsPipeline = graphicsPipeline,
        .pipelineLayout = pipelineLayout,
        .vertexBuffer = vertexBuffers.buffer,
        .indexBuffer = indexBuffers.buffer,
        .descriptorSet = descriptorSets[currentFrame],
        .vertices = vertices,
        .indices = indices
    };

    FrameTargetView frameTarget{
        .image = swapChainImages[imageIndex],
        .imageView = swapChainImageViews[imageIndex],
        .extent = swapChainExtent
    };

    command::recordCommandBuffer(
        commandBuffers[currentFrame],
        renderState,
        frameTarget,
        [this](const vk::raii::CommandBuffer& commandBuffer) {
            if (textRenderer)
                textRenderer->record(
                    commandBuffer, currentFrame, swapChainExtent
                );
        }
    );

    vk::Semaphore waitSemaphores[] = {*imageAvaliableSemaphores[currentFrame]};
    vk::PipelineStageFlags waitStages[] = {
        vk::PipelineStageFlagBits::eColorAttachmentOutput
    };
    vk::Semaphore signalSemaphores[] = {*renderFinishedSemaphores[imageIndex]};

    vk::SubmitInfo submitInfo{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = waitSemaphores,
        .pWaitDstStageMask = waitStages,
        .commandBufferCount = 1,
        .pCommandBuffers = &*commandBuffers[currentFrame],
        .signalSemaphoreCount = 1,
        .pSignalSemaphores = signalSemaphores
    };
    graphicsQueue.submit(submitInfo, *inFlightFences[currentFrame]);

    vk::SwapchainKHR swapChains[] = {*swapChain};

    vk::SwapchainPresentFenceInfoKHR presentFenceInfo{
        .swapchainCount = 1, .pFences = &*presentFences[currentFrame]
    };

    vk::PresentInfoKHR presentInfo{
        .pNext = &presentFenceInfo,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = signalSemaphores,
        .swapchainCount = 1,
        .pSwapchains = swapChains,
        .pImageIndices = &imageIndex,
        .pResults = nullptr
    };

    result = presentQueue.presentKHR(presentInfo);
    if (result == vk::Result::eErrorOutOfDateKHR ||
        result == vk::Result::eSuboptimalKHR || window.isSizeChangedFlagSet()) {
        recreateSwapchain(true);

        return;
    } else if (result != vk::Result::eSuccess)
        throw std::runtime_error("cannot present swapchain image");

    currentFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
}

void graphic::app::initVulkan() {
    createInstance();

    if (validationLayer::enableValidationLayers)
        debugMessenger = validationLayer::createDebugMessenger(instance);

    surface = window.createSurface(instance);

    physicalDevice = device::pickPhysicalDevice(instance, surface);

    std::tie(device, graphicsQueue, presentQueue) =
        device::createLogicalDevice(physicalDevice, surface);

    swapChain =
        swapchain::createSwapChain(physicalDevice, device, surface, window);
    swapChainImages = swapchain::createImages(device, swapChain);

    SwapChainSupportDetails swapchainSupport =
        querySwapChainSupport(physicalDevice, surface);
    swapChainSurfaceFormat =
        swapchain::chooseSwapSurfaceFormat(swapchainSupport.formats);
    swapChainExtent =
        swapchain::chooseSwapExtent(swapchainSupport.capabilities, window);

    swapChainImageViews = swapchain::createImageViews(
        device, swapChainImages, swapChainSurfaceFormat
    );

    commandPool = command::createCommandPool(physicalDevice, device, surface);

    auto [vertShaderModule, fragShaderModule] =
        pipeline::getShaderModule(device);

    vk::DeviceSize size = sizeof(vertices[0]) * vertices.size();
    vk::DeviceSize indSize = sizeof(indices[0]) * indices.size();

    vertexBuffers = buffer::createVertexBuffer(
        physicalDevice,
        device,
        commandPool,
        graphicsQueue,
        vertices.data(),
        size
    );
    indexBuffers = buffer::createIndexBffer(
        physicalDevice,
        device,
        commandPool,
        graphicsQueue,
        indices.data(),
        indSize
    );

    std::tie(uniformBuffers, uniformBufferMemories, uniformBufferMapped) =
        buffer::createUniformBuffer(
            physicalDevice, device, commandPool, graphicsQueue
        );

    descriptorSetLayout = descriptor::createDescriptorSetLayout(device);
    descriptorPool = descriptor::createDescriptorPool(device);
    descriptorSets = descriptor::createDescriptorSets(
        device, descriptorSetLayout, descriptorPool, uniformBuffers
    );

    pipelineLayout = pipeline::createPipelineLayout(
        device, descriptorSetLayout, vertShaderModule, fragShaderModule
    );
    graphicsPipeline = pipeline::createGraphicsPipeline(
        device,
        pipelineLayout,
        swapChainSurfaceFormat.format,
        vertShaderModule,
        fragShaderModule,
        swapChainExtent
    );

    try {
        textRenderer.emplace(
            physicalDevice,
            device,
            commandPool,
            graphicsQueue,
            swapChainSurfaceFormat.format,
            content::root() / "asset" / "font" / "Inter.ttf"
        );
    } catch (const std::exception& e) {
        Logger::Debug(std::format("text rendering disabled: {}", e.what()));
    }

    commandBuffers = command::createCommandBuffer(device, commandPool);

    for (size_t i = 0; i < swapChainImages.size(); i++)
        renderFinishedSemaphores.push_back(
            std::move(synchronization::craeteSemaphore(device))
        );

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        imageAvaliableSemaphores.push_back(
            std::move(synchronization::craeteSemaphore(device))
        );

        inFlightFences.push_back(
            std::move(synchronization::createFence(device))
        );
        presentFences.push_back(
            std::move(synchronization::createFence(device))
        );
    }
}

void graphic::app::drawText(
    std::string_view utf8,
    glm::vec2 pos,
    float pixelSize,
    glm::vec4 color
) {
    std::scoped_lock lock(renderMutex);

    if (textRenderer)
        textRenderer->draw(utf8, pos, pixelSize, color);
}

void graphic::app::clearText() {
    std::scoped_lock lock(renderMutex);

    if (textRenderer)
        textRenderer->clear();
}

glm::vec2 graphic::app::measureText(
    std::string_view utf8,
    float pixelSize
) const {
    std::scoped_lock lock(renderMutex);

    if (!textRenderer)
        return glm::vec2(0.0f);

    return textRenderer->measure(utf8, pixelSize);
}

void graphic::app::cleanupSwapchain() {
    swapChainImageViews.clear();
}

void graphic::app::cleanup() {
    device.waitIdle();
}
