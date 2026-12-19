module;
#include <cstdint>

export module graphic:device;
import :common;
import osinfo;
import logger;

import std;

import vulkan;

export namespace graphic::device {
    const std::vector<const char*> deviceExtensions = {
        vk::KHRSwapchainExtensionName,
        vk::EXTSwapchainMaintenance1ExtensionName
    };

    bool checkDeviceExtensionSupport(
        const vk::raii::PhysicalDevice& physicalDevice
    );
    bool checkDeviceFeatureSupport(
        const vk::raii::PhysicalDevice& physicalDevice
    );
    bool isDeviceSuitable(
        const vk::raii::PhysicalDevice& physicalDevice,
        const vk::raii::SurfaceKHR& surface
    );

    vk::raii::PhysicalDevice pickPhysicalDevice(
        const vk::raii::Instance& instance,
        const vk::raii::SurfaceKHR& surface
    );
    bool supportsPresentWait(const vk::raii::PhysicalDevice& physicalDevice);

    std::tuple<vk::raii::Device, vk::raii::Queue, vk::raii::Queue>
    createLogicalDevice(
        const vk::raii::PhysicalDevice& physicalDevice,
        const vk::raii::SurfaceKHR& surface,
        bool enablePresentWait = false
    );

    struct TimestampCaps {
        bool supported = false;
        double periodNs = 0;
        uint32_t validBits = 0;
    };
    // 그래픽 큐 기준
    TimestampCaps queryTimestampCaps(
        const vk::raii::PhysicalDevice& physicalDevice,
        const vk::raii::SurfaceKHR& surface
    );
}

bool graphic::device::checkDeviceExtensionSupport(
    const vk::raii::PhysicalDevice& physicalDevice
) {
    std::vector<vk::ExtensionProperties> availableExtensions =
        physicalDevice.enumerateDeviceExtensionProperties();

    std::set<std::string> requiredExtensions(
        deviceExtensions.begin(), deviceExtensions.end()
    );

    for (const vk::ExtensionProperties& extension : availableExtensions) {
        requiredExtensions.erase(extension.extensionName);
    }

    return requiredExtensions.empty();
}

bool graphic::device::checkDeviceFeatureSupport(
    const vk::raii::PhysicalDevice& physicalDevice
) {
    vk::StructureChain<
        vk::PhysicalDeviceFeatures2,
        vk::PhysicalDeviceVulkan13Features,
        vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT,
        vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT>
        features = physicalDevice.template getFeatures2<
            vk::PhysicalDeviceFeatures2,
            vk::PhysicalDeviceVulkan13Features,
            vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT,
            vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT>();

    bool dynamicRendering =
        features.template get<vk::PhysicalDeviceVulkan13Features>()
            .dynamicRendering;
    bool extDynamicState =
        features
            .template get<vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>()
            .extendedDynamicState;
    bool swapMaintenance1 =
        features
            .template get<vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT>()
            .swapchainMaintenance1;

    bool supportsRequiredFeatures =
        dynamicRendering && extDynamicState && swapMaintenance1;

    Logger::Debugf(
        "dynamicRendering: {}, extendedDynamicState: {}, "
        "swapchainMaintenance1: {}",
        dynamicRendering,
        extDynamicState,
        swapMaintenance1
    );

    return supportsRequiredFeatures;
}

namespace {
    bool isKosmicKrisp(const vk::raii::PhysicalDevice& physicalDevice) {
        auto chain = physicalDevice.getProperties2<
            vk::PhysicalDeviceProperties2,
            vk::PhysicalDeviceDriverProperties>();
        return chain.get<vk::PhysicalDeviceDriverProperties>().driverID ==
               vk::DriverId::eMesaKosmickrisp;
    }
}

bool graphic::device::isDeviceSuitable(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::SurfaceKHR& surface
) {
    auto props = physicalDevice.getProperties();

    Logger::Debugf(
        "Device: {}, API: {}.{}.{}",
        props.deviceName.data(),
        vk::apiVersionMajor(props.apiVersion),
        vk::apiVersionMinor(props.apiVersion),
        vk::apiVersionPatch(props.apiVersion)
    );

    if (props.apiVersion < vk::ApiVersion14) {
        return false;
    }

    if (os::os == os::macOS && !isKosmicKrisp(physicalDevice)) {
        return false;
    }

    graphic::QueueFamilyIndices indices =
        graphic::findQueueFamilies(physicalDevice, surface);
    if (!indices.isComplete()) {
        return false;
    }

    bool extensionsSupported = checkDeviceExtensionSupport(physicalDevice);
    bool featuresSupported = checkDeviceFeatureSupport(physicalDevice);
    if (!(extensionsSupported && featuresSupported)) {
        return false;
    }

    bool swapChainAdequate = false;
    if (extensionsSupported) {
        graphic::SwapChainSupportDetails swapChainSupport =
            graphic::querySwapChainSupport(physicalDevice, surface);

        swapChainAdequate = !swapChainSupport.formats.empty() &&
                            !swapChainSupport.presentModes.empty();
    }

    return swapChainAdequate;
}

vk::raii::PhysicalDevice graphic::device::pickPhysicalDevice(
    const vk::raii::Instance& instance,
    const vk::raii::SurfaceKHR& surface
) {
    vk::raii::PhysicalDevice physicalDevice = nullptr;

    std::vector<vk::raii::PhysicalDevice> devices =
        instance.enumeratePhysicalDevices();

    if (devices.empty()) {
        throw std::runtime_error("Cannot find GPUs with vulkan support. ");
    }

    for (const auto& device : devices) {
        if (isDeviceSuitable(device, surface)) {
            physicalDevice = device;
            break;
        }
    }

    if (physicalDevice == nullptr) {
        throw std::runtime_error("Cannot find a suitable device. ");
    }

    return physicalDevice;
}

bool graphic::device::supportsPresentWait(
    const vk::raii::PhysicalDevice& physicalDevice
) {
    bool hasId = false;
    bool hasWait = false;
    for (const auto& ext : physicalDevice.enumerateDeviceExtensionProperties()) {
        std::string_view name(ext.extensionName);
        hasId |= name == vk::KHRPresentIdExtensionName;
        hasWait |= name == vk::KHRPresentWaitExtensionName;
    }
    if (!hasId || !hasWait)
        return false;

    auto chain = physicalDevice.getFeatures2<
        vk::PhysicalDeviceFeatures2,
        vk::PhysicalDevicePresentIdFeaturesKHR,
        vk::PhysicalDevicePresentWaitFeaturesKHR>();
    return chain.get<vk::PhysicalDevicePresentIdFeaturesKHR>().presentId &&
           chain.get<vk::PhysicalDevicePresentWaitFeaturesKHR>().presentWait;
}

std::tuple<vk::raii::Device, vk::raii::Queue, vk::raii::Queue> graphic::device::
    createLogicalDevice(
        const vk::raii::PhysicalDevice& physicalDevice,
        const vk::raii::SurfaceKHR& surface,
        bool enablePresentWait
    ) {
    vk::raii::Device device = nullptr;
    vk::raii::Queue graphicsQueue = nullptr;
    vk::raii::Queue presentQueue = nullptr;

    graphic::QueueFamilyIndices indices =
        graphic::findQueueFamilies(physicalDevice, surface);

    std::vector<vk::DeviceQueueCreateInfo> queueCreateInfos;
    std::set<uint32_t> uniqueQueueFamilies = {
        indices.graphicsFamily.value(), indices.presentFamily.value()
    };

    float queuePriority = 1.0f;
    for (uint32_t queueFamily : uniqueQueueFamilies) {
        vk::DeviceQueueCreateInfo queueCreateInfo{
            .queueFamilyIndex = queueFamily,
            .queueCount = 1,
            .pQueuePriorities = &queuePriority
        };

        queueCreateInfos.push_back(queueCreateInfo);
    }

    vk::PhysicalDeviceFeatures deviceFeatures{};
    // add some things later

    vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT maintenance1Features{
        .swapchainMaintenance1 = vk::True
    };

    vk::PhysicalDeviceVulkan13Features features13{
        .dynamicRendering = vk::True
    };
    maintenance1Features.pNext = &features13;

    vk::PhysicalDevicePresentWaitFeaturesKHR presentWaitFeatures{
        .presentWait = vk::True
    };
    vk::PhysicalDevicePresentIdFeaturesKHR presentIdFeatures{
        .pNext = &presentWaitFeatures, .presentId = vk::True
    };
    if (enablePresentWait)
        features13.pNext = &presentIdFeatures;

    vk::DeviceCreateInfo createInfo{};

    createInfo.queueCreateInfoCount =
        static_cast<uint32_t>(queueCreateInfos.size());
    createInfo.pQueueCreateInfos = queueCreateInfos.data();

    createInfo.pEnabledFeatures = &deviceFeatures;
    createInfo.pNext = &maintenance1Features;

    std::vector<const char*> extensions(deviceExtensions);

    // 적합성 통과 드라이버(KosmicKrisp)는 이 확장을 노출하지 않음
    for (const auto& ext : physicalDevice.enumerateDeviceExtensionProperties()) {
        if (std::string_view(ext.extensionName) ==
            "VK_KHR_portability_subset") {
            extensions.push_back("VK_KHR_portability_subset");
            break;
        }
    }
    if (enablePresentWait) {
        extensions.push_back(vk::KHRPresentIdExtensionName);
        extensions.push_back(vk::KHRPresentWaitExtensionName);
    }

    createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();

#ifndef NDEBUG
    Logger::Debug("Enabled device extensions: ");

    for (const char* extensionName : extensions) {
        Logger::Debugf("\t{}", extensionName);
    }
#endif

    device = vk::raii::Device(physicalDevice, createInfo);

    graphicsQueue = vk::raii::Queue(device, indices.graphicsFamily.value(), 0);
    presentQueue = vk::raii::Queue(device, indices.presentFamily.value(), 0);

    std::tuple<vk::raii::Device, vk::raii::Queue, vk::raii::Queue> tup =
        std::make_tuple(
            std::move(device), std::move(graphicsQueue), std::move(presentQueue)
        );

    return tup;
}

graphic::device::TimestampCaps graphic::device::queryTimestampCaps(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::SurfaceKHR& surface
) {
    graphic::QueueFamilyIndices indices =
        graphic::findQueueFamilies(physicalDevice, surface);
    vk::PhysicalDeviceLimits limits = physicalDevice.getProperties().limits;

    TimestampCaps caps;
    caps.periodNs = limits.timestampPeriod;
    if (indices.graphicsFamily)
        caps.validBits = physicalDevice.getQueueFamilyProperties()
                             [*indices.graphicsFamily]
                                 .timestampValidBits;
    caps.supported = caps.validBits > 0 && caps.periodNs > 0;

    Logger::Debugf(
        "timestamps: validBits {}, period {} ns, computeAndGraphics {}",
        caps.validBits,
        caps.periodNs,
        static_cast<bool>(limits.timestampComputeAndGraphics)
    );
    return caps;
}
