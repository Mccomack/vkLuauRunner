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
export import :drawBatch;
import :image;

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
   public:
    using TargetId = uint32_t;

   private:
    // 창 하나의 그리기 자원. surface가 맨 앞이라 맨 나중에 해제된다
    struct Target {
        Window* window = nullptr;
        vk::raii::SurfaceKHR surface = nullptr;

        vk::raii::SwapchainKHR swapChain = nullptr;
        std::vector<vk::Image> swapChainImages;
        vk::SurfaceFormatKHR swapChainSurfaceFormat;
        vk::Extent2D swapChainExtent;
        std::vector<vk::raii::ImageView> swapChainImageViews;

        vk::raii::DescriptorPool descriptorPool = nullptr;
        std::vector<vk::raii::DescriptorSet> descriptorSets;

        std::vector<vk::raii::Buffer> uniformBuffers;
        std::vector<vk::raii::DeviceMemory> uniformBufferMemories;
        std::vector<void*> uniformBufferMapped;

        std::vector<vk::raii::CommandBuffer> commandBuffers;

        std::vector<vk::raii::Semaphore> imageAvaliableSemaphores;
        std::vector<vk::raii::Semaphore> renderFinishedSemaphores;
        std::vector<vk::raii::Fence> inFlightFences;
        std::vector<vk::raii::Fence> presentFences;

        std::optional<graphic::text::Renderer> textRenderer;

        uint32_t currentFrame = 0;
    };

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

    vk::raii::DebugUtilsMessengerEXT debugMessenger = nullptr;

    vk::raii::PhysicalDevice physicalDevice = nullptr;
    vk::raii::Device device = nullptr;
    vk::raii::Queue graphicsQueue = nullptr;
    vk::raii::Queue presentQueue = nullptr;

    vk::raii::DescriptorSetLayout descriptorSetLayout = nullptr;

    vk::raii::PipelineLayout pipelineLayout = nullptr;
    vk::raii::Pipeline graphicsPipeline = nullptr;
    vk::Format pipelineFormat = vk::Format::eUndefined;
    // 첫 창이 생길 때 그 surface로 장치를 고름
    bool deviceReady = false;

    vk::raii::CommandPool commandPool = nullptr;

    graphic::Buffer indexBuffers;
    graphic::Buffer vertexBuffers;

    // targets 다음, 장치보다 먼저 해제
    std::optional<image::Cache> images;

    // 해제가 인스턴스와 장치보다 먼저여야 해서 맨 아래에 선언
    std::map<TargetId, std::unique_ptr<Target>> targets;
    TargetId nextTargetId = 0;

    void createInstance();

    void recreateSwapchain(Target& target, bool forced = false);

    void initVulkan();
    void initDevice(const vk::raii::SurfaceKHR& firstSurface);

    void initSwapchain(Target& target);
    void initFrameResources(Target& target, bool withText);

    void drawTarget(Target& target);

   public:
    // Window::initVideo 뒤에 생성
    app() { initVulkan(); };
    ~app() { cleanup(); };

    // 창은 target이 살아 있는 동안 유지. 첫 창과 표면 형식이 다르면 예외
    TargetId addTarget(Window& targetWindow);
    void removeTarget(TargetId id);

    void drawFrame();
    void drawFrame(TargetId id);

    void drawText(
        std::string_view utf8,
        glm::vec2 pos,
        float pixelSize,
        glm::vec4 color = glm::vec4(1.0f)
    );
    // 한 창에만: 창별로 다른 내용(메뉴 등)을 그릴 때. 모르는 id는 무시
    void drawText(
        TargetId id,
        std::string_view utf8,
        glm::vec2 pos,
        float pixelSize,
        glm::vec4 color = glm::vec4(1.0f)
    );
    // 글자와 같은 목록에 쌓여서 그린 순서대로 겹침. 좌표는 swapchain 픽셀
    void drawRect(TargetId id, glm::vec2 pos, glm::vec2 size, glm::vec4 color);
    // 반지름(px)은 짧은 변의 절반으로 자름. 테두리는 바깥쪽
    void drawRoundedRect(
        TargetId id,
        glm::vec2 pos,
        glm::vec2 size,
        glm::vec4 color,
        float radius,
        float strokeWidth = 0.0f,
        glm::vec4 strokeColor = glm::vec4(0.0f)
    );
    // 콘텐츠 루트 기준 PNG. 처음 그릴 때 읽어 올리고, 못 읽으면 그리지 않음
    void drawImage(
        TargetId id,
        std::string_view path,
        glm::vec2 pos,
        glm::vec2 size,
        glm::vec4 color,
        float radius
    );
    // 이후 그리기를 x, y, 폭, 높이(px)로 자름. clearText가 풂
    void setClip(TargetId id, std::optional<glm::vec4> clip);
    void clearText();
    void clearText(TargetId id);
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
        Window::getRequiredInstanceExtensions();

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


void graphic::app::recreateSwapchain(Target& target, bool forced) {
    Window& win = *target.window;

    if (win.isMinimizedFlagSet())
        return;

    if (not forced) {
        if (not win.isSizeChangedFlagSet())
            return;
    }

    win.resetSizeChangedFlag();

    device.waitIdle();

    target.swapChainImageViews.clear();

    // oldSwapchain 인계 금지: 스케일링 사용 시 MoltenVK에서 화면이 검게 됨
    target.swapChain = nullptr;
    // 생성에 쓴 extent 그대로: currentExtent는 호출마다 달라질 수 있음
    std::tie(target.swapChain, target.swapChainExtent) =
        swapchain::createSwapChain(
            physicalDevice, device, target.surface, win
        );

    SwapChainSupportDetails swapchainSupport =
        querySwapChainSupport(physicalDevice, target.surface);
    target.swapChainSurfaceFormat =
        swapchain::chooseSwapSurfaceFormat(swapchainSupport.formats);

    target.swapChainImages =
        swapchain::createImages(device, target.swapChain);
    target.swapChainImageViews = swapchain::createImageViews(
        device, target.swapChainImages, target.swapChainSurfaceFormat
    );

    if (target.swapChainImages.size() != target.renderFinishedSemaphores.size()) {
        target.renderFinishedSemaphores.clear();

        for (size_t i = 0; i < target.swapChainImages.size(); i++) {
            target.renderFinishedSemaphores.push_back(
                std::move(synchronization::craeteSemaphore(device))
            );
        }
    }
}

void graphic::app::drawFrame() {
    std::scoped_lock lock(renderMutex);

    for (auto& [id, target] : targets)
        drawTarget(*target);
}

void graphic::app::drawFrame(TargetId id) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it != targets.end())
        drawTarget(*it->second);
}

void graphic::app::drawTarget(Target& target) {
    Window& win = *target.window;
    uint32_t& currentFrame = target.currentFrame;

    if (win.isMinimizedFlagSet())
        return;

    {
        auto result = device.waitForFences(
            *target.presentFences[currentFrame], vk::True, UINT64_MAX
        );

        if (result != vk::Result::eSuccess)
            throw std::runtime_error("cannot wait for fence(presentFence)");
    }

    recreateSwapchain(target);

    auto [result, imageIndex] = target.swapChain.acquireNextImage(
        UINT64_MAX, *target.imageAvaliableSemaphores[currentFrame], nullptr
    );
    if (result == vk::Result::eErrorOutOfDateKHR) {
        recreateSwapchain(target, true);

        return;
    } else if (
        result == vk::Result::eSuboptimalKHR || win.isSizeChangedFlagSet()
    ) {
        // 이번 프레임은 그대로 그리고 present 뒤에 재생성
    } else if (result != vk::Result::eSuccess) {
        assert(
            result == vk::Result::eTimeout || result == vk::Result::eNotReady
        );

        throw std::runtime_error("cannot acquire swapchain image");
    }

    device.resetFences(*target.presentFences[currentFrame]);

    std::ignore = device.waitForFences(
        *target.inFlightFences[currentFrame], vk::True, UINT64_MAX
    );
    device.resetFences(*target.inFlightFences[currentFrame]);

    target.commandBuffers[currentFrame].reset();

    uniformBufferObject::updateUniformBuffer(
        target.swapChainExtent, target.uniformBufferMapped[currentFrame]
    );

    RenderStateView renderState{
        .graphicsPipeline = graphicsPipeline,
        .pipelineLayout = pipelineLayout,
        .vertexBuffer = vertexBuffers.buffer,
        .indexBuffer = indexBuffers.buffer,
        .descriptorSet = target.descriptorSets[currentFrame],
        .vertices = vertices,
        .indices = indices
    };

    FrameTargetView frameTarget{
        .image = target.swapChainImages[imageIndex],
        .imageView = target.swapChainImageViews[imageIndex],
        .extent = target.swapChainExtent
    };

    if (target.textRenderer)
        target.textRenderer->flushAtlas(
            physicalDevice, commandPool, graphicsQueue
        );

    command::recordCommandBuffer(
        target.commandBuffers[currentFrame],
        renderState,
        frameTarget,
        [this, &target, currentFrame](const vk::raii::CommandBuffer& commandBuffer) {
            if (target.textRenderer)
                target.textRenderer->record(
                    commandBuffer, currentFrame, target.swapChainExtent, *images
                );
        }
    );

    vk::Semaphore waitSemaphores[] = {
        *target.imageAvaliableSemaphores[currentFrame]
    };
    vk::PipelineStageFlags waitStages[] = {
        vk::PipelineStageFlagBits::eColorAttachmentOutput
    };
    vk::Semaphore signalSemaphores[] = {
        *target.renderFinishedSemaphores[imageIndex]
    };

    vk::SubmitInfo submitInfo{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = waitSemaphores,
        .pWaitDstStageMask = waitStages,
        .commandBufferCount = 1,
        .pCommandBuffers = &*target.commandBuffers[currentFrame],
        .signalSemaphoreCount = 1,
        .pSignalSemaphores = signalSemaphores
    };
    graphicsQueue.submit(submitInfo, *target.inFlightFences[currentFrame]);

    vk::SwapchainKHR swapChains[] = {*target.swapChain};

    vk::SwapchainPresentFenceInfoKHR presentFenceInfo{
        .swapchainCount = 1, .pFences = &*target.presentFences[currentFrame]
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
        result == vk::Result::eSuboptimalKHR || win.isSizeChangedFlagSet()) {
        recreateSwapchain(target, true);

        return;
    } else if (result != vk::Result::eSuccess)
        throw std::runtime_error("cannot present swapchain image");

    currentFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
}

void graphic::app::initSwapchain(Target& target) {
    std::tie(target.swapChain, target.swapChainExtent) =
        swapchain::createSwapChain(
            physicalDevice, device, target.surface, *target.window
        );
    target.swapChainImages =
        swapchain::createImages(device, target.swapChain);

    SwapChainSupportDetails swapchainSupport =
        querySwapChainSupport(physicalDevice, target.surface);
    target.swapChainSurfaceFormat =
        swapchain::chooseSwapSurfaceFormat(swapchainSupport.formats);

    target.swapChainImageViews = swapchain::createImageViews(
        device, target.swapChainImages, target.swapChainSurfaceFormat
    );
}

void graphic::app::initFrameResources(Target& target, bool withText) {
    std::tie(
        target.uniformBuffers,
        target.uniformBufferMemories,
        target.uniformBufferMapped
    ) = buffer::createUniformBuffer(
        physicalDevice, device, commandPool, graphicsQueue
    );

    target.descriptorPool = descriptor::createDescriptorPool(device);
    target.descriptorSets = descriptor::createDescriptorSets(
        device, descriptorSetLayout, target.descriptorPool, target.uniformBuffers
    );

    if (withText) {
        try {
            target.textRenderer.emplace(
                physicalDevice,
                device,
                commandPool,
                graphicsQueue,
                target.swapChainSurfaceFormat.format,
                content::root() / "asset" / "font" / "Inter.ttf",
                images->layout()
            );
        } catch (const std::exception& e) {
            Logger::Debug(std::format("text rendering disabled: {}", e.what()));
        }
    }

    target.commandBuffers = command::createCommandBuffer(device, commandPool);

    for (size_t i = 0; i < target.swapChainImages.size(); i++)
        target.renderFinishedSemaphores.push_back(
            std::move(synchronization::craeteSemaphore(device))
        );

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        target.imageAvaliableSemaphores.push_back(
            std::move(synchronization::craeteSemaphore(device))
        );

        target.inFlightFences.push_back(
            std::move(synchronization::createFence(device))
        );
        target.presentFences.push_back(
            std::move(synchronization::createFence(device))
        );
    }
}

void graphic::app::initVulkan() {
    createInstance();

    if (validationLayer::enableValidationLayers)
        debugMessenger = validationLayer::createDebugMessenger(instance);
}

void graphic::app::initDevice(const vk::raii::SurfaceKHR& firstSurface) {
    physicalDevice = device::pickPhysicalDevice(instance, firstSurface);

    std::tie(device, graphicsQueue, presentQueue) =
        device::createLogicalDevice(physicalDevice, firstSurface);

    commandPool =
        command::createCommandPool(physicalDevice, device, firstSurface);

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

    descriptorSetLayout = descriptor::createDescriptorSetLayout(device);

    images.emplace(physicalDevice, device, commandPool, graphicsQueue);

    deviceReady = true;
}

graphic::app::TargetId graphic::app::addTarget(Window& targetWindow) {
    std::scoped_lock lock(renderMutex);

    auto target = std::make_unique<Target>();
    target->window = &targetWindow;
    target->surface = targetWindow.createSurface(instance);

    if (!deviceReady) {
        initDevice(target->surface);
    } else {
        graphic::QueueFamilyIndices indices =
            graphic::findQueueFamilies(physicalDevice, target->surface);
        if (!indices.isComplete() ||
            !physicalDevice.getSurfaceSupportKHR(
                indices.presentFamily.value(), target->surface
            ))
            throw std::runtime_error(
                "new window cannot present with this device"
            );
    }

    initSwapchain(*target);

    // 앞선 시도가 파이프라인 단계에서 실패했으면 다시 만듦
    if (pipelineFormat == vk::Format::eUndefined) {
        auto [vertShaderModule, fragShaderModule] =
            pipeline::getShaderModule(device);

        pipelineLayout = pipeline::createPipelineLayout(
            device, descriptorSetLayout, vertShaderModule, fragShaderModule
        );
        const vk::Format format = target->swapChainSurfaceFormat.format;
        graphicsPipeline = pipeline::createGraphicsPipeline(
            device,
            pipelineLayout,
            format,
            vertShaderModule,
            fragShaderModule,
            target->swapChainExtent
        );
        pipelineFormat = format;
    } else if (target->swapChainSurfaceFormat.format != pipelineFormat) {
        // 파이프라인은 첫 창의 형식으로 만들어짐
        throw std::runtime_error("new window has a different surface format");
    }

    initFrameResources(*target, true);

    TargetId id = nextTargetId++;
    targets.emplace(id, std::move(target));

    return id;
}

void graphic::app::removeTarget(TargetId id) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it == targets.end())
        return;

    device.waitIdle();
    targets.erase(it);
}

void graphic::app::drawText(
    std::string_view utf8,
    glm::vec2 pos,
    float pixelSize,
    glm::vec4 color
) {
    std::scoped_lock lock(renderMutex);

    for (auto& [id, target] : targets)
        if (target->textRenderer)
            target->textRenderer->draw(utf8, pos, pixelSize, color);
}

void graphic::app::drawText(
    TargetId id,
    std::string_view utf8,
    glm::vec2 pos,
    float pixelSize,
    glm::vec4 color
) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it != targets.end() && it->second->textRenderer)
        it->second->textRenderer->draw(utf8, pos, pixelSize, color);
}

void graphic::app::drawRect(
    TargetId id,
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color
) {
    drawRoundedRect(id, pos, size, color, 0.0f);
}

void graphic::app::drawRoundedRect(
    TargetId id,
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color,
    float radius,
    float strokeWidth,
    glm::vec4 strokeColor
) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it != targets.end() && it->second->textRenderer)
        it->second->textRenderer->drawRoundedRect(
            pos, size, color, radius, strokeWidth, strokeColor
        );
}

void graphic::app::drawImage(
    TargetId id,
    std::string_view path,
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color,
    float radius
) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it == targets.end() || !it->second->textRenderer || !images)
        return;
    if (std::optional<std::uint32_t> image = images->load(path))
        it->second->textRenderer->drawImage(*image, pos, size, color, radius);
}

void graphic::app::setClip(TargetId id, std::optional<glm::vec4> clip) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it != targets.end() && it->second->textRenderer)
        it->second->textRenderer->setClip(clip);
}

void graphic::app::clearText() {
    std::scoped_lock lock(renderMutex);

    for (auto& [id, target] : targets)
        if (target->textRenderer)
            target->textRenderer->clear();
}

void graphic::app::clearText(TargetId id) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it != targets.end() && it->second->textRenderer)
        it->second->textRenderer->clear();
}

glm::vec2 graphic::app::measureText(
    std::string_view utf8,
    float pixelSize
) const {
    std::scoped_lock lock(renderMutex);

    for (const auto& [id, target] : targets)
        if (target->textRenderer)
            return target->textRenderer->measure(utf8, pixelSize);

    return glm::vec2(0.0f);
}

void graphic::app::cleanup() {
    if (deviceReady)
        device.waitIdle();
}
