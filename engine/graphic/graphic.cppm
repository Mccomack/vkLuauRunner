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
export import :imageSlots;
export import :acquireAhead;

import projinfo;
import osinfo;
import logger;
import profiler;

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
    const std::filesystem::path contentRoot;

    // FIFO 창의 펜스 대기와 acquire를 메인 밖에서 미리 하는 스레드
    struct AcquireAhead {
        acquire::Token token;
        // 획득 스레드가 세움. 메인이 토큰을 되찾은 뒤 retirePresent
        std::atomic<bool> presentTimedOut{false};
        std::thread thread;

        explicit AcquireAhead(std::function<void()> wake)
            : token(std::move(wake)) {}
        // 획득 중이면 끝날 때까지 막힘(최대 펜스 둘과 acquire의 시간 제한)
        ~AcquireAhead() {
            token.stop();
            if (thread.joinable())
                thread.join();
        }
    };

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
        // 0은 아직 제출 없음
        std::array<std::uint64_t, MAX_FRAMES_IN_FLIGHT> submitSerials{};

        // present가 끝내 쓰지 않을 수 있어 파괴 보류. Target과 함께 해제
        std::vector<vk::raii::Fence> retiredFences;
        std::vector<vk::raii::Semaphore> retiredSemaphores;
        // acquire 뒤 예외: 다음 그리기 전에 recoverPresentation
        bool needsRecovery = false;
        std::optional<uint32_t> abandonedAcquire;
        // 다시 만들기가 필요하지만 최소화 등으로 미룸
        bool swapchainStale = false;
        bool vsync = true;
        // 요청 기준: 미지원으로 대체돼도 매 프레임 재생성하지 않게
        bool swapchainVsync = true;
        bool vsyncFallbackWarned = false;

        std::optional<graphic::text::Renderer> textRenderer;

        // 프레임 슬롯마다. 타임스탬프 미지원이면 비어 있음
        std::vector<vk::raii::QueryPool> timestampPools;
        struct GpuPending {
            std::uint64_t frame = 0;
            std::int64_t submitNs = 0;
        };
        std::array<std::optional<GpuPending>, MAX_FRAMES_IN_FLIGHT>
            gpuPending{};

        uint32_t currentFrame = 0;

        // 맨 뒤: 스왑체인과 동기화 객체보다 먼저 멈춤. swapchainVsync일 때만.
        // 토큰이 MainOwned가 아니면 currentFrame, 그 슬롯의 펜스와
        // imageAvaliableSemaphore, swapChain 교체 금지
        std::unique_ptr<AcquireAhead> ahead;
    };

    mutable std::mutex renderMutex;
    // renderMutex와 따로: 획득 스레드가 부름
    std::mutex wakerMutex;
    std::function<void()> imageReadyWaker;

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
    device::TimestampCaps timestampCaps;

    vk::raii::CommandPool commandPool = nullptr;

    graphic::Buffer indexBuffers;
    graphic::Buffer vertexBuffers;

    // targets 다음, 장치보다 먼저 해제
    std::optional<image::Cache> images;

    // 해제가 인스턴스와 장치보다 먼저여야 해서 맨 아래에 선언
    std::map<TargetId, std::unique_ptr<Target>> targets;
    TargetId nextTargetId = 0;
    // 모든 Target이 graphicsQueue에 낸 제출의 번호
    std::uint64_t submitCount = 0;
    std::uint64_t measureGen = 0;

    void createInstance();

    void recreateSwapchain(Target& target, bool forced = false);

    void initVulkan();
    void initDevice(const vk::raii::SurfaceKHR& firstSurface);

    void initSwapchain(Target& target);
    void warnIfVsyncUnavailable(
        Target& target,
        const std::vector<vk::PresentModeKHR>& presentModes
    );
    void initFrameResources(Target& target, bool withText);

    struct Prepared {
        enum class Status : std::uint8_t {
            Acquired,
            Skipped,
            NeedsRecreate,
            NotAcquired,
            // 획득 스레드가 아직 이미지를 얻지 못함
            NotReady
        };
        Status status;
        uint32_t imageIndex = 0;
    };

    // present까지 마쳤으면 true
    bool drawTarget(Target& target);
    Prepared prepare(Target& target);
    bool maintain(Target& target);
    Prepared acquireInline(Target& target);
    Prepared takeAhead(Target& target);
    bool wantsOwnership(const Target& target) const;
    void reclaimAhead(Target& target);
    void requestNextImage(Target& target);
    void syncAhead(Target& target);
    void acquireLoop(Target& target, AcquireAhead& ahead);
    acquire::Result acquireAhead(Target& target, AcquireAhead& ahead);
    void notifyImageReady();

    enum class FenceWait : std::uint8_t {
        Signaled,
        PresentTimedOut,
        FrameTimedOut
    };
    FenceWait waitFrameFences(const Target& target);
    bool waitInFlight(const Target& target);
    Prepared acquireImage(Target& target);
    bool render(Target& target, Prepared prepared);
    void collectGpuTimes(Target& target, uint32_t slot);
    void recoverPresentation(Target& target);
    bool settleTarget(Target& target);
    void retirePresent(Target& target);
    void purgeRetired(Target& target);
    std::uint64_t completedSerial() const;

   public:
    // VideoSystem 뒤에 생성
    explicit app(std::filesystem::path contentRoot)
        : contentRoot(std::move(contentRoot)) {
        initVulkan();
    };
    ~app() { cleanup(); };

    // 창은 target이 살아 있는 동안 유지. 첫 창과 표면 형식이 다르면 예외
    TargetId addTarget(Window& targetWindow);
    void removeTarget(TargetId id);

    // 획득 스레드에서 부름: 이미지가 준비되거나 메인이 손볼 일이 생기면
    void setImageReadyWaker(std::function<void()> waker);
    // 그려도 이미지를 기다리지 않으면 true. 모르는 id는 true
    bool readyToDraw(TargetId id, bool vsync) const;

    void drawFrame();
    // 모르는 id는 false. vsync가 바뀌면 스왑체인 재생성
    bool drawFrame(TargetId id, bool vsync);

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
    // 창이 생기거나 사라져 measureText를 맡는 렌더러가 바뀔 수 있으면 증가
    std::uint64_t measureGeneration() const;

    // 장치를 고르기 전에는 false
    bool gpuTimestampsSupported() const;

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

    vk::DebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
    if (validationLayer::enableValidationLayers) {
        validationLayer::populateDebugMessengerCreateInfo(debugCreateInfo);
        createInfo.pNext = &debugCreateInfo;
    } else {
        createInfo.pNext = nullptr;
    }

    std::vector<const char*> requiredExtensions;

    std::span<const char*> windowExtensions =
        Window::getRequiredInstanceExtensions();

    for (int i = 0; i < windowExtensions.size(); i++)
        requiredExtensions.push_back(windowExtensions[i]);

    validationLayer::pushRequiredInstanceExtensions(requiredExtensions);

    requiredExtensions.push_back(vk::KHRGetSurfaceCapabilities2ExtensionName);
    requiredExtensions.push_back(vk::EXTSurfaceMaintenance1ExtensionName);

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

    createInfo.enabledExtensionCount = (uint32_t)requiredExtensions.size();
    createInfo.ppEnabledExtensionNames = requiredExtensions.data();

    Logger::Debug("Enabled instance extensions: ");

    for (const char* extension : requiredExtensions)
        Logger::Debugf("\t{}", extension);

    instance = vk::raii::Instance(context, createInfo);
}


namespace {
    // present 엔진이 멈춰도 그리기 스레드가 이보다 오래 막히지 않음
    constexpr uint64_t kWaitTimeoutNs = 1'000'000'000;
    // 넘으면 가장 오래된 것부터 파괴(스펙이 허용하는지 불명)
    constexpr size_t kMaxRetired = 16;
}

void graphic::app::recreateSwapchain(Target& target, bool forced) {
    Window& win = *target.window;

    if (forced)
        target.swapchainStale = true;

    if (win.isMinimizedFlagSet())
        return;

    if (not target.swapchainStale && not win.isSizeChangedFlagSet())
        return;

    // 최소화 플래그보다 먼저 0이 될 수 있고 0 크기 스왑체인은 만들 수 없음
    vk::Extent2D current =
        physicalDevice.getSurfaceCapabilitiesKHR(*target.surface).currentExtent;
    if (current.width == 0 || current.height == 0) {
        target.swapchainStale = true;
        return;
    }

    win.resetSizeChangedFlag();
    target.swapchainStale = true;

    if (!settleTarget(target))
        return;

    target.swapChainImageViews.clear();
    target.swapChainImages.clear();

    // oldSwapchain 인계 금지: 스케일링 사용 시 MoltenVK에서 화면이 검게 됨
    target.swapChain = nullptr;
    target.swapchainVsync = target.vsync;
    syncAhead(target);
    // 생성에 쓴 extent 그대로: currentExtent는 호출마다 달라질 수 있음
    std::tie(target.swapChain, target.swapChainExtent) =
        swapchain::createSwapChain(
            physicalDevice, device, target.surface, win, target.swapchainVsync
        );

    SwapChainSupportDetails swapchainSupport =
        querySwapChainSupport(physicalDevice, target.surface);
    target.swapChainSurfaceFormat =
        swapchain::chooseSwapSurfaceFormat(swapchainSupport.formats);
    warnIfVsyncUnavailable(target, swapchainSupport.presentModes);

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

    target.swapchainStale = false;
}

void graphic::app::retirePresent(Target& target) {
    for (vk::raii::Fence& fence : target.presentFences) {
        if (fence.getStatus() == vk::Result::eSuccess)
            continue;
        target.retiredFences.push_back(std::move(fence));
        fence = synchronization::createFence(device);
    }
    for (vk::raii::Semaphore& s : target.renderFinishedSemaphores)
        target.retiredSemaphores.push_back(std::move(s));
    target.renderFinishedSemaphores.clear();
    target.swapchainStale = true;
}

// device.waitIdle은 present까지 기다려 끝나지 않을 수 있음. 시간 초과면 false
bool graphic::app::settleTarget(Target& target) {
    if (!waitInFlight(target))
        return false;

    std::vector<vk::Fence> present;
    for (const vk::raii::Fence& f : target.presentFences)
        present.push_back(*f);
    if (!present.empty() &&
        device.waitForFences(present, vk::True, kWaitTimeoutNs) ==
            vk::Result::eTimeout) {
        Logger::Log(
            "present fences timed out; recreating the swapchain", "Warn"
        );
        retirePresent(target);
    }
    return true;
}

bool graphic::app::waitInFlight(const Target& target) {
    std::vector<vk::Fence> inFlight;
    for (const vk::raii::Fence& f : target.inFlightFences)
        inFlight.push_back(*f);
    if (!inFlight.empty() &&
        device.waitForFences(inFlight, vk::True, kWaitTimeoutNs) ==
            vk::Result::eTimeout) {
        Logger::Log("frame fences timed out", "Warn");
        return false;
    }
    return true;
}

void graphic::app::recoverPresentation(Target& target) {
    if (!settleTarget(target))
        return;

    // signal 예정인 채 아무도 기다리지 않는 세마포어는 재사용 불가
    if (target.abandonedAcquire) {
        vk::raii::Semaphore& s =
            target.imageAvaliableSemaphores[*target.abandonedAcquire];
        target.retiredSemaphores.push_back(std::move(s));
        s = synchronization::craeteSemaphore(device);
        target.abandonedAcquire.reset();
    }

    target.needsRecovery = false;
    target.swapchainStale = true;
    purgeRetired(target);
}

void graphic::app::purgeRetired(Target& target) {
    std::erase_if(target.retiredFences, [](const vk::raii::Fence& f) {
        return f.getStatus() == vk::Result::eSuccess;
    });
    if (target.retiredFences.empty())
        target.retiredSemaphores.clear();

    if (target.retiredFences.size() > kMaxRetired) {
        Logger::Log(
            "present fences never signaled; destroying the oldest", "Warn"
        );
        target.retiredFences.erase(target.retiredFences.begin());
    }
    if (target.retiredSemaphores.size() > kMaxRetired * 4)
        target.retiredSemaphores.erase(
            target.retiredSemaphores.begin(),
            target.retiredSemaphores.end() - kMaxRetired * 4
        );
}

std::uint64_t graphic::app::completedSerial() const {
    std::uint64_t done = submitCount;
    for (const auto& [id, target] : targets)
        for (size_t i = 0; i < target->inFlightFences.size(); i++) {
            std::uint64_t serial = target->submitSerials[i];
            if (serial != 0 && serial <= done &&
                target->inFlightFences[i].getStatus() != vk::Result::eSuccess)
                done = serial - 1;
        }
    return done;
}

void graphic::app::drawFrame() {
    std::scoped_lock lock(renderMutex);

    for (auto& [id, target] : targets)
        drawTarget(*target);
}

bool graphic::app::drawFrame(TargetId id, bool vsync) {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it == targets.end())
        return false;
    it->second->vsync = vsync;
    return drawTarget(*it->second);
}

bool graphic::app::drawTarget(Target& target) {
    bool presented = render(target, prepare(target));
    if (presented)
        requestNextImage(target);
    return presented;
}

graphic::app::Prepared graphic::app::prepare(Target& target) {
    using enum Prepared::Status;

    if (target.window->isMinimizedFlagSet())
        return {Skipped};

    Prepared prepared =
        target.ahead ? takeAhead(target) : acquireInline(target);
    if (prepared.status != Acquired)
        return prepared;

    collectGpuTimes(target, target.currentFrame);
    if (images && images->hasPending())
        images->collect(completedSerial());
    return prepared;
}

// 펜스 대기 앞: recreateSwapchain이 모든 펜스를 기다림. 토큰을 쥔 동안만.
// 획득해도 되면 true
bool graphic::app::maintain(Target& target) {
    purgeRetired(target);
    if (target.ahead && target.ahead->presentTimedOut.exchange(false))
        retirePresent(target);
    if (target.needsRecovery) {
        recoverPresentation(target);
        if (target.needsRecovery)
            return false;
    }

    // 직전 재생성이 중간에 throw했으면 다시 시도
    bool incomplete = not *target.swapChain ||
                      target.swapChainImageViews.empty() ||
                      target.renderFinishedSemaphores.size() !=
                          target.swapChainImages.size();
    bool presentModeStale = target.vsync != target.swapchainVsync;
    recreateSwapchain(target, incomplete || presentModeStale);
    return !target.swapchainStale;
}

graphic::app::Prepared graphic::app::acquireInline(Target& target) {
    using enum Prepared::Status;

    if (!maintain(target))
        return {Skipped};
    switch (waitFrameFences(target)) {
        case FenceWait::PresentTimedOut:
            retirePresent(target);
            return {Skipped};
        case FenceWait::FrameTimedOut:
            return {Skipped};
        case FenceWait::Signaled:
            break;
    }
    return acquireImage(target);
}

// 토큰을 쥐고 있으면(첫 프레임, 재생성 뒤) 메인에서 바로 얻음
graphic::app::Prepared graphic::app::takeAhead(Target& target) {
    using enum Prepared::Status;

    acquire::Token& token = target.ahead->token;
    if (token.phase() != acquire::Phase::MainOwned) {
        if (!wantsOwnership(target)) {
            std::optional<acquire::Taken> taken = token.tryTake();
            if (!taken)
                return {NotReady};
            if (auto* image = std::get_if<acquire::Image>(&*taken))
                return {Acquired, image->index};
            return {NeedsRecreate};
        }
        reclaimAhead(target);
    }
    return acquireInline(target);
}

// 나머지 재생성 조건은 손본 뒤에만 넘기므로 획득 스레드가 쥔 동안 생기지 않음
bool graphic::app::wantsOwnership(const Target& target) const {
    return target.vsync != target.swapchainVsync ||
           target.window->isSizeChangedFlagSet() ||
           target.ahead->presentTimedOut;
}

// 얻어 둔 채 버린 이미지는 currentFrame 슬롯이라 abandonedAcquire로 처리
void graphic::app::reclaimAhead(Target& target) {
    if (!target.ahead->token.invalidate())
        return;
    target.abandonedAcquire = target.currentFrame;
    target.needsRecovery = true;
}

// 다음 이미지의 펜스 대기와 acquire를 메인의 다른 일과 겹침
void graphic::app::requestNextImage(Target& target) {
    if (target.ahead && !target.swapchainStale && !target.needsRecovery)
        target.ahead->token.release();
}

// 토큰이 MainOwned일 때만: 멈출 때 기다리지 않음
void graphic::app::syncAhead(Target& target) {
    if (target.swapchainVsync == static_cast<bool>(target.ahead))
        return;
    if (!target.swapchainVsync) {
        target.ahead.reset();
        return;
    }
    auto ahead =
        std::make_unique<AcquireAhead>([this] { notifyImageReady(); });
    ahead->thread = std::thread([this, &target, &a = *ahead] {
        acquireLoop(target, a);
    });
    target.ahead = std::move(ahead);
}

// 획득 스레드. renderMutex 금지: Target은 토큰을 쥔 동안만 만짐
void graphic::app::acquireLoop(Target& target, AcquireAhead& ahead) {
    while (ahead.token.waitToAcquire())
        ahead.token.finishAcquire(acquireAhead(target, ahead));
}

// 획득 스레드. 시간 초과의 뒤처리는 메인이 maintain에서
graphic::acquire::Result graphic::app::acquireAhead(
    Target& target,
    AcquireAhead& ahead
) {
    using acquire::Outcome;
    using enum Prepared::Status;
    try {
        switch (waitFrameFences(target)) {
            case FenceWait::PresentTimedOut:
                ahead.presentTimedOut = true;
                notifyImageReady();
                return {Outcome::Timeout};
            case FenceWait::FrameTimedOut:
                return {Outcome::Timeout};
            case FenceWait::Signaled:
                break;
        }
        Prepared prepared = acquireImage(target);
        switch (prepared.status) {
            case Acquired:
                return {Outcome::Acquired, prepared.imageIndex};
            case NeedsRecreate:
                return {Outcome::OutOfDate};
            default:
                Logger::Log("swapchain image acquire timed out", "Warn");
                return {Outcome::NotReady};
        }
    } catch (const std::exception& e) {
        // 메인이 재생성하며 같은 오류를 자기 스레드에서 다시 만남
        Logger::Log(e.what(), "Error");
        return {Outcome::OutOfDate};
    }
}

void graphic::app::notifyImageReady() {
    std::scoped_lock lock(wakerMutex);
    if (imageReadyWaker)
        imageReadyWaker();
}

void graphic::app::setImageReadyWaker(std::function<void()> waker) {
    std::scoped_lock lock(wakerMutex);
    imageReadyWaker = std::move(waker);
}

bool graphic::app::readyToDraw(TargetId id, bool vsync) const {
    std::scoped_lock lock(renderMutex);

    auto it = targets.find(id);
    if (it == targets.end() || !it->second->ahead)
        return true;
    const Target& target = *it->second;
    acquire::Phase phase = target.ahead->token.phase();
    bool acquiring =
        phase == acquire::Phase::Pending || phase == acquire::Phase::Acquiring;
    return !acquiring || vsync != target.swapchainVsync ||
           wantsOwnership(target);
}

// 획득 스레드에서도 부름: Target을 바꾸지 않음
graphic::app::FenceWait graphic::app::waitFrameFences(const Target& target) {
    uint32_t currentFrame = target.currentFrame;
    profiler::Scope wait("Wait fences");
    if (device.waitForFences(
            *target.presentFences[currentFrame], vk::True, kWaitTimeoutNs
        ) == vk::Result::eTimeout) {
        Logger::Log(
            "present fence timed out; recreating the swapchain", "Warn"
        );
        return FenceWait::PresentTimedOut;
    }

    // acquire 전에 기다림: 시간 초과로 건너뛸 때 얻은 이미지가 남지 않게
    if (device.waitForFences(
            *target.inFlightFences[currentFrame], vk::True, kWaitTimeoutNs
        ) == vk::Result::eTimeout) {
        Logger::Log("frame fence timed out; skipping this frame", "Warn");
        return FenceWait::FrameTimedOut;
    }
    return FenceWait::Signaled;
}

graphic::app::Prepared graphic::app::acquireImage(Target& target) {
    using enum Prepared::Status;

    std::optional<profiler::Scope> acquireScope(std::in_place, "Acquire");
    auto [result, imageIndex] = target.swapChain.acquireNextImage(
        kWaitTimeoutNs,
        *target.imageAvaliableSemaphores[target.currentFrame],
        nullptr
    );
    acquireScope.reset();
    if (result == vk::Result::eErrorOutOfDateKHR)
        return {NeedsRecreate};
    if (result == vk::Result::eTimeout || result == vk::Result::eNotReady)
        return {NotAcquired};
    return {Acquired, imageIndex};
}

bool graphic::app::render(Target& target, Prepared prepared) {
    using enum Prepared::Status;

    switch (prepared.status) {
        case Skipped:
        case NotReady:
            return false;
        case NeedsRecreate:
            recreateSwapchain(target, true);
            return false;
        case NotAcquired:
            // 얻지 못하면 세마포어는 그대로
            Logger::Log(
                "swapchain image acquire timed out; skipping this frame", "Warn"
            );
            return false;
        case Acquired:
            break;
    }

    Window& win = *target.window;
    uint32_t& currentFrame = target.currentFrame;
    uint32_t imageIndex = prepared.imageIndex;
    vk::Result result;

    bool submitted = false;
    try {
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

        if (target.textRenderer) {
            profiler::Scope atlas("Flush atlas");
            target.textRenderer->flushAtlas(
                physicalDevice, commandPool, graphicsQueue
            );
        }

        std::optional<std::uint64_t> gpuFrame;
        vk::QueryPool timestamps = nullptr;
        if (!target.timestampPools.empty() && profiler::recording()) {
            gpuFrame = profiler::recorder().currentFrame();
            timestamps = *target.timestampPools[currentFrame];
        }

        std::optional<profiler::Scope> recordScope(std::in_place, "Record");
        command::recordCommandBuffer(
            target.commandBuffers[currentFrame],
            renderState,
            frameTarget,
            [this, &target, currentFrame](
                const vk::raii::CommandBuffer& commandBuffer
            ) {
                if (target.textRenderer)
                    target.textRenderer->record(
                        commandBuffer,
                        currentFrame,
                        target.swapChainExtent,
                        *images
                    );
            },
            timestamps
        );
        recordScope.reset();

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
        std::int64_t submitNs = profiler::nowNs();
        std::optional<profiler::Scope> submitScope(std::in_place, "Submit");
        // 리셋은 submit, present 직전: 사이에 throw하면 다음 프레임 영구 대기
        device.resetFences(*target.inFlightFences[currentFrame]);
        graphicsQueue.submit(submitInfo, *target.inFlightFences[currentFrame]);
        submitted = true;
        target.submitSerials[currentFrame] = ++submitCount;
        submitScope.reset();
        if (gpuFrame)
            target.gpuPending[currentFrame] =
                Target::GpuPending{*gpuFrame, submitNs};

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

        profiler::Scope presentScope("Present");
        device.resetFences(*target.presentFences[currentFrame]);
        result = presentQueue.presentKHR(presentInfo);
    } catch (...) {
        target.needsRecovery = true;
        if (!submitted) {
            target.abandonedAcquire = currentFrame;
            // 리셋 뒤 제출 못 한 펜스는 영원히 signal되지 않음
            if (target.inFlightFences[currentFrame].getStatus() !=
                vk::Result::eSuccess)
                target.inFlightFences[currentFrame] =
                    synchronization::createFence(device);
        }
        throw;
    }

    if (result == vk::Result::eErrorOutOfDateKHR ||
        result == vk::Result::eSuboptimalKHR || win.isSizeChangedFlagSet()) {
        recreateSwapchain(target, true);

        // 스펙상 거부된 present도 펜스를 signal하지만 시점은 정해지지 않음
        if (result == vk::Result::eErrorOutOfDateKHR &&
            target.presentFences[currentFrame].getStatus() !=
                vk::Result::eSuccess) {
            target.retiredFences.push_back(
                std::move(target.presentFences[currentFrame])
            );
            target.presentFences[currentFrame] =
                synchronization::createFence(device);
        }

        if (result == vk::Result::eErrorOutOfDateKHR)
            return false;
    }

    currentFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
    return true;
}

// 펜스를 기다린 슬롯만. GPU 시각은 CPU 시계와 달라 제출 시각에 맞춤
void graphic::app::collectGpuTimes(Target& target, uint32_t slot) {
    std::optional<Target::GpuPending> pending =
        std::exchange(target.gpuPending[slot], std::nullopt);
    if (!pending || target.timestampPools.empty())
        return;

    constexpr uint32_t count = command::kTimestampCount;
    // 값과 가용 여부가 번갈아 옴
    constexpr vk::DeviceSize stride = 2 * sizeof(std::uint64_t);
    std::vector<std::uint64_t> data;
    try {
        vk::Result result;
        std::tie(result, data) =
            target.timestampPools[slot].getResults<std::uint64_t>(
                0,
                count,
                count * stride,
                stride,
                vk::QueryResultFlagBits::e64 |
                    vk::QueryResultFlagBits::eWithAvailability
            );
        if (result != vk::Result::eSuccess)
            return;
    } catch (const std::exception& e) {
        // 쿼리 실패로 그리기를 막지 않음
        Logger::Debugf("timestamp query failed: {}", e.what());
        return;
    }

    std::uint64_t mask = timestampCaps.validBits >= 64
                             ? ~std::uint64_t{0}
                             : (std::uint64_t{1} << timestampCaps.validBits) - 1;
    std::array<std::int64_t, count> at{};
    for (uint32_t i = 0; i < count; i++) {
        if (data[2 * i + 1] == 0)
            return;
        std::uint64_t ticks = (data[2 * i] - data[0]) & mask;
        at[i] = pending->submitNs +
                static_cast<std::int64_t>(ticks * timestampCaps.periodNs);
    }

    const profiler::Span spans[] = {
        {"GPU frame", at[0], at[3], 0, profiler::Track::Gpu},
        {"Scene", at[0], at[1], 1, profiler::Track::Gpu},
        {"UI", at[1], at[2], 1, profiler::Track::Gpu},
    };
    profiler::recorder().addGpu(pending->frame, spans);
}

void graphic::app::initSwapchain(Target& target) {
    target.swapchainVsync = target.vsync;
    std::tie(target.swapChain, target.swapChainExtent) =
        swapchain::createSwapChain(
            physicalDevice,
            device,
            target.surface,
            *target.window,
            target.swapchainVsync
        );
    target.swapChainImages =
        swapchain::createImages(device, target.swapChain);

    SwapChainSupportDetails swapchainSupport =
        querySwapChainSupport(physicalDevice, target.surface);
    target.swapChainSurfaceFormat =
        swapchain::chooseSwapSurfaceFormat(swapchainSupport.formats);
    warnIfVsyncUnavailable(target, swapchainSupport.presentModes);

    target.swapChainImageViews = swapchain::createImageViews(
        device, target.swapChainImages, target.swapChainSurfaceFormat
    );
    syncAhead(target);
}

void graphic::app::warnIfVsyncUnavailable(
    Target& target,
    const std::vector<vk::PresentModeKHR>& presentModes
) {
    vk::PresentModeKHR chosen =
        swapchain::chooseSwapPresentMode(presentModes, target.swapchainVsync);
    if (target.swapchainVsync || chosen == vk::PresentModeKHR::eImmediate ||
        target.vsyncFallbackWarned)
        return;

    target.vsyncFallbackWarned = true;
    Logger::Log(
        std::format(
            "VSync off: IMMEDIATE present mode unsupported, using {}",
            vk::to_string(chosen)
        ),
        "Warn"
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
                contentRoot / "asset" / "font" / "Inter.ttf",
                contentRoot / "shaders" / "text.slang.spv",
                images->layout()
            );
        } catch (const std::exception& e) {
            Logger::Logf(
                Logger::Level::Error, "text rendering disabled: {}", e.what()
            );
        }
    }

    target.commandBuffers = command::createCommandBuffer(device, commandPool);

    if (timestampCaps.supported) {
        try {
            for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++)
                target.timestampPools.emplace_back(
                    device,
                    vk::QueryPoolCreateInfo{
                        .queryType = vk::QueryType::eTimestamp,
                        .queryCount = command::kTimestampCount
                    }
                );
        } catch (const std::exception& e) {
            target.timestampPools.clear();
            Logger::Debugf("GPU timestamps disabled: {}", e.what());
        }
    }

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
    timestampCaps = device::queryTimestampCaps(physicalDevice, firstSurface);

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

    images.emplace(
        physicalDevice, device, commandPool, graphicsQueue, contentRoot
    );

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
            pipeline::getShaderModule(device, contentRoot / "shaders");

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
    measureGen++;

    return id;
}

void graphic::app::removeTarget(TargetId id) {
    std::unique_ptr<Target> removed;
    {
        std::scoped_lock lock(renderMutex);
        auto it = targets.find(id);
        if (it == targets.end())
            return;
        // completedSerial에서 빠지기 전에: 제출이 쓰는 이미지가 풀리지 않게.
        // GPU가 멈춘 경우에만 전체 대기
        if (!waitInFlight(*it->second))
            device.waitIdle();
        removed = std::move(it->second);
        targets.erase(it);
        measureGen++;
    }
    // 획득이 끝날 때까지 막혀서 renderMutex 밖
    removed->ahead.reset();

    std::scoped_lock lock(renderMutex);
    if (!settleTarget(*removed))
        device.waitIdle();
    // 명령 풀 공유: 락 안에서 해제
    removed.reset();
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
    std::optional<std::uint32_t> image = images->load(
        path, submitCount, [this] { return completedSerial(); }
    );
    if (image)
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
    if (!deviceReady)
        return;
    for (auto& [id, target] : targets)
        target->ahead.reset();
    bool settled = true;
    for (auto& [id, target] : targets)
        settled = settleTarget(*target) && settled;
    if (!settled)
        device.waitIdle();
}

std::uint64_t graphic::app::measureGeneration() const {
    std::scoped_lock lock(renderMutex);
    return measureGen;
}

bool graphic::app::gpuTimestampsSupported() const {
    std::scoped_lock lock(renderMutex);
    return deviceReady && timestampCaps.supported;
}
