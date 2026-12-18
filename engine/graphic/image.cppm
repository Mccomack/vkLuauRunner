module;
#include <cstring>

export module graphic:image;
import :common;
import :buffer;
export import :imageSlots;
import vfs;
import pngImage;
import logger;

import std;

import vulkan;

export namespace graphic::image {
    // 장치마다 하나. 슬롯이 차면 LRU로 축출하고 GPU가 끝난 뒤 해제
    class Cache {
       public:
        static constexpr std::uint32_t MAX_IMAGES = 256;
        static constexpr int MAX_SIDE = 4096;

        Cache(
            const vk::raii::PhysicalDevice& physicalDevice,
            const vk::raii::Device& device,
            const vk::raii::CommandPool& commandPool,
            const vk::raii::Queue& queue,
            std::filesystem::path contentRoot
        );

        const vk::raii::DescriptorSetLayout& layout() const { return setLayout; }

        // 콘텐츠 루트 기준 PNG. 실패 로그 한 번, 재시도 간격 증가. 큐 대기
        std::optional<std::uint32_t> load(
            std::string_view path,
            std::uint64_t lastSubmitted,
            const std::function<std::uint64_t()>& completedSerial
        );

        // completed 이하 제출이 끝났을 때 축출한 텍스처 해제
        void collect(std::uint64_t completed);
        bool hasPending() const { return slots.pending() > 0; }

        // 0, 축출된 번호, 모르는 번호는 흰 1x1
        vk::DescriptorSet set(std::uint32_t index) const;

       private:
        struct Texture {
            vk::raii::DeviceMemory memory = nullptr;
            vk::raii::Image image = nullptr;
            vk::raii::ImageView view = nullptr;
            vk::raii::DescriptorSet set = nullptr;
        };

        const vk::raii::PhysicalDevice& physicalDevice;
        const vk::raii::Device& device;
        const vk::raii::CommandPool& commandPool;
        const vk::raii::Queue& queue;
        const std::filesystem::path contentRoot;

        vk::raii::Sampler sampler = nullptr;
        vk::raii::DescriptorSetLayout setLayout = nullptr;
        vk::raii::DescriptorPool pool = nullptr;
        // pool보다 먼저 해제. 0은 흰색, slot + 1이 슬롯
        std::vector<Texture> textures;
        std::vector<std::string> keyOf;
        SlotLru slots{MAX_IMAGES};
        struct Entry {
            std::optional<std::uint32_t> index;
            std::chrono::steady_clock::time_point retryAt;
            std::chrono::seconds retryDelay{0};
        };

        // 키는 정규화한 경로: "a.png", "./a.png"가 슬롯 하나를 공유
        std::unordered_map<std::string, Entry> byPath;

        Texture upload(
            std::span<const std::uint8_t> rgba,
            std::uint32_t width,
            std::uint32_t height
        );
        void allocateSet(Texture& tex);
    };
}

namespace {
    void transition(
        const vk::raii::CommandBuffer& cmd,
        vk::Image image,
        vk::ImageLayout from,
        vk::ImageLayout to,
        vk::AccessFlags srcAccess,
        vk::AccessFlags dstAccess,
        vk::PipelineStageFlags srcStage,
        vk::PipelineStageFlags dstStage
    ) {
        vk::ImageMemoryBarrier barrier{
            .srcAccessMask = srcAccess,
            .dstAccessMask = dstAccess,
            .oldLayout = from,
            .newLayout = to,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image = image,
            .subresourceRange = {
                .aspectMask = vk::ImageAspectFlagBits::eColor,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1
            }
        };
        cmd.pipelineBarrier(srcStage, dstStage, {}, {}, {}, barrier);
    }
}

graphic::image::Cache::Cache(
    const vk::raii::PhysicalDevice& physicalDevice_,
    const vk::raii::Device& device_,
    const vk::raii::CommandPool& commandPool_,
    const vk::raii::Queue& queue_,
    std::filesystem::path contentRoot_
)
    : physicalDevice(physicalDevice_),
      device(device_),
      commandPool(commandPool_),
      queue(queue_),
      contentRoot(std::move(contentRoot_)) {
    sampler = vk::raii::Sampler(
        device,
        vk::SamplerCreateInfo{
            .magFilter = vk::Filter::eLinear,
            .minFilter = vk::Filter::eLinear,
            .mipmapMode = vk::SamplerMipmapMode::eNearest,
            .addressModeU = vk::SamplerAddressMode::eClampToEdge,
            .addressModeV = vk::SamplerAddressMode::eClampToEdge,
            .addressModeW = vk::SamplerAddressMode::eClampToEdge,
            .anisotropyEnable = vk::False,
            .compareEnable = vk::False,
            .minLod = 0.0f,
            .maxLod = 0.0f,
            .borderColor = vk::BorderColor::eFloatTransparentBlack,
            .unnormalizedCoordinates = vk::False
        }
    );

    vk::DescriptorSetLayoutBinding binding{
        .binding = 0,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
    };
    setLayout = vk::raii::DescriptorSetLayout(
        device,
        vk::DescriptorSetLayoutCreateInfo{.bindingCount = 1, .pBindings = &binding}
    );

    vk::DescriptorPoolSize poolSize{
        .type = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = MAX_IMAGES + 1
    };
    pool = vk::raii::DescriptorPool(
        device,
        vk::DescriptorPoolCreateInfo{
            .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
            .maxSets = MAX_IMAGES + 1,
            .poolSizeCount = 1,
            .pPoolSizes = &poolSize
        }
    );

    textures.resize(MAX_IMAGES + 1);
    keyOf.resize(MAX_IMAGES + 1);
    const std::array<std::uint8_t, 4> white{255, 255, 255, 255};
    textures[0] = upload(white, 1, 1);
    allocateSet(textures[0]);
}

std::optional<std::uint32_t> graphic::image::Cache::load(
    std::string_view path,
    std::uint64_t lastSubmitted,
    const std::function<std::uint64_t()>& completedSerial
) {
    using namespace std::chrono_literals;
    constexpr std::chrono::seconds kMaxRetryDelay = 60s;

    // std::filesystem::path 금지: Windows에서 UTF-8이 ANSI로 깨짐
    std::string slashed(path);
    std::ranges::replace(slashed, '\\', '/');
    std::vector<std::string_view> parts;
    for (auto part : std::views::split(slashed, '/')) {
        std::string_view s(part.begin(), part.end());
        if (s.empty() || s == ".")
            continue;
        if (s == ".." && !parts.empty() && parts.back() != "..")
            parts.pop_back();
        else
            parts.push_back(s);
    }
    std::string key;
    for (std::string_view s : parts) {
        if (!key.empty())
            key += '/';
        key += s;
    }

    const auto now = std::chrono::steady_clock::now();
    auto it = byPath.find(key);
    if (it != byPath.end() && it->second.index) {
        slots.touch(*it->second.index - 1);
        return it->second.index;
    }
    if (it != byPath.end() && now < it->second.retryAt)
        return std::nullopt;

    std::optional<std::uint32_t> slot = slots.take();
    if (!slot) {
        // 축출한 슬롯이 해제되기 전에는 더 축출하지 않음: 매 프레임 비우지 않게
        if (slots.pending() == 0) {
            if (std::optional<std::uint32_t> victim = slots.evict(lastSubmitted))
                byPath.erase(keyOf[*victim + 1]);
        }
        collect(completedSerial());
        slot = slots.take();
        // 앞 프레임이 아직 씀: 실패로 치지 않고 다음 그리기에서 다시
        if (!slot)
            return std::nullopt;
    }

    std::optional<std::uint32_t> result;
    try {
        std::optional<std::string> bytes = VFS(contentRoot).readFile(path);
        if (!bytes)
            throw std::runtime_error("file not found in content");
        png::Image img = png::decode(*bytes, MAX_SIDE);
        Texture tex = upload(
            img.rgba,
            static_cast<std::uint32_t>(img.width),
            static_cast<std::uint32_t>(img.height)
        );
        allocateSet(tex);
        textures[*slot + 1] = std::move(tex);
        keyOf[*slot + 1] = key;
        result = *slot + 1;
    } catch (const std::exception& e) {
        slots.cancel(*slot);
        if (it == byPath.end())
            Logger::Log(std::format("cannot load image \"{}\": {}", key, e.what()), "Error");
    }

    if (it == byPath.end())
        it = byPath.emplace(std::move(key), Entry{}).first;
    Entry& entry = it->second;
    entry.index = result;
    if (!result) {
        entry.retryDelay =
            std::min(std::max(entry.retryDelay * 2, std::chrono::seconds(1)),
                     kMaxRetryDelay);
        entry.retryAt = now + entry.retryDelay;
    }
    return result;
}

void graphic::image::Cache::collect(std::uint64_t completed) {
    for (std::uint32_t slot : slots.reclaim(completed)) {
        textures[slot + 1] = Texture{};
        keyOf[slot + 1].clear();
    }
}

vk::DescriptorSet graphic::image::Cache::set(std::uint32_t index) const {
    if (index == 0 || !slots.isLive(index - 1))
        index = 0;
    return *textures[index].set;
}

graphic::image::Cache::Texture graphic::image::Cache::upload(
    std::span<const std::uint8_t> rgba,
    std::uint32_t width,
    std::uint32_t height
) {
    vk::DeviceSize size = rgba.size();
    graphic::Buffer staging = graphic::buffer::createBuffer(
        physicalDevice,
        device,
        size,
        vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible |
            vk::MemoryPropertyFlagBits::eHostCoherent
    );
    void* mapped = staging.bufferMemory.mapMemory(0, size);
    std::memcpy(mapped, rgba.data(), rgba.size());
    staging.bufferMemory.unmapMemory();

    // PNG는 sRGB. 샘플하면 선형 값
    constexpr vk::Format format = vk::Format::eR8G8B8A8Srgb;
    Texture tex;
    tex.image = vk::raii::Image(
        device,
        vk::ImageCreateInfo{
            .imageType = vk::ImageType::e2D,
            .format = format,
            .extent = {width, height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = vk::SampleCountFlagBits::e1,
            .tiling = vk::ImageTiling::eOptimal,
            .usage = vk::ImageUsageFlagBits::eTransferDst |
                     vk::ImageUsageFlagBits::eSampled,
            .sharingMode = vk::SharingMode::eExclusive,
            .initialLayout = vk::ImageLayout::eUndefined
        }
    );
    vk::MemoryRequirements req = tex.image.getMemoryRequirements();
    tex.memory = vk::raii::DeviceMemory(
        device,
        vk::MemoryAllocateInfo{
            .allocationSize = req.size,
            .memoryTypeIndex = graphic::findMemoryType(
                physicalDevice,
                req.memoryTypeBits,
                vk::MemoryPropertyFlagBits::eDeviceLocal
            )
        }
    );
    tex.image.bindMemory(*tex.memory, 0);

    vk::raii::CommandBuffer cmd = std::move(
        device
            .allocateCommandBuffers(
                vk::CommandBufferAllocateInfo{
                    .commandPool = *commandPool,
                    .level = vk::CommandBufferLevel::ePrimary,
                    .commandBufferCount = 1
                }
            )
            .front()
    );
    cmd.begin(
        vk::CommandBufferBeginInfo{
            .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit
        }
    );
    transition(
        cmd,
        *tex.image,
        vk::ImageLayout::eUndefined,
        vk::ImageLayout::eTransferDstOptimal,
        {},
        vk::AccessFlagBits::eTransferWrite,
        vk::PipelineStageFlagBits::eTopOfPipe,
        vk::PipelineStageFlagBits::eTransfer
    );
    cmd.copyBufferToImage(
        *staging.buffer,
        *tex.image,
        vk::ImageLayout::eTransferDstOptimal,
        vk::BufferImageCopy{
            .imageSubresource = {
                .aspectMask = vk::ImageAspectFlagBits::eColor,
                .mipLevel = 0,
                .baseArrayLayer = 0,
                .layerCount = 1
            },
            .imageExtent = {width, height, 1}
        }
    );
    transition(
        cmd,
        *tex.image,
        vk::ImageLayout::eTransferDstOptimal,
        vk::ImageLayout::eShaderReadOnlyOptimal,
        vk::AccessFlagBits::eTransferWrite,
        vk::AccessFlagBits::eShaderRead,
        vk::PipelineStageFlagBits::eTransfer,
        vk::PipelineStageFlagBits::eFragmentShader
    );
    cmd.end();
    graphic::submitAndWait(device, queue, cmd);

    tex.view = vk::raii::ImageView(
        device,
        vk::ImageViewCreateInfo{
            .image = *tex.image,
            .viewType = vk::ImageViewType::e2D,
            .format = format,
            .subresourceRange = {
                .aspectMask = vk::ImageAspectFlagBits::eColor,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1
            }
        }
    );

    return tex;
}

void graphic::image::Cache::allocateSet(Texture& tex) {
    tex.set = std::move(
        device
            .allocateDescriptorSets(
                vk::DescriptorSetAllocateInfo{
                    .descriptorPool = *pool,
                    .descriptorSetCount = 1,
                    .pSetLayouts = &*setLayout
                }
            )
            .front()
    );
    vk::DescriptorImageInfo info{
        .sampler = *sampler,
        .imageView = *tex.view,
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal
    };
    device.updateDescriptorSets(
        vk::WriteDescriptorSet{
            .dstSet = *tex.set,
            .dstBinding = 0,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = &info
        },
        {}
    );
}
