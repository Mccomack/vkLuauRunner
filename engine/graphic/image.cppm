module;
#include <cstring>

export module graphic:image;
import :common;
import :buffer;
import content;
import vfs;
import pngImage;
import logger;

import std;

import vulkan;

export namespace graphic::image {
    // 장치마다 하나. 앱 수명 동안 지우지 않음
    class Cache {
       public:
        static constexpr std::uint32_t MAX_IMAGES = 256;
        static constexpr int MAX_SIDE = 4096;

        Cache(
            const vk::raii::PhysicalDevice& physicalDevice,
            const vk::raii::Device& device,
            const vk::raii::CommandPool& commandPool,
            const vk::raii::Queue& queue
        );

        const vk::raii::DescriptorSetLayout& layout() const { return setLayout; }

        // 콘텐츠 루트 기준 PNG. 실패도 기억해 한 번만 로그. 큐 대기함
        std::optional<std::uint32_t> load(std::string_view path);

        // 0은 흰 1x1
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

        vk::raii::Sampler sampler = nullptr;
        vk::raii::DescriptorSetLayout setLayout = nullptr;
        vk::raii::DescriptorPool pool = nullptr;
        // pool보다 먼저 해제
        std::vector<Texture> textures;
        std::unordered_map<std::string, std::optional<std::uint32_t>> byPath;

        std::uint32_t upload(
            std::span<const std::uint8_t> rgba,
            std::uint32_t width,
            std::uint32_t height
        );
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
    const vk::raii::Queue& queue_
)
    : physicalDevice(physicalDevice_),
      device(device_),
      commandPool(commandPool_),
      queue(queue_) {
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

    const std::array<std::uint8_t, 4> white{255, 255, 255, 255};
    upload(white, 1, 1);
}

std::optional<std::uint32_t> graphic::image::Cache::load(std::string_view path) {
    std::string key(path);
    if (auto it = byPath.find(key); it != byPath.end())
        return it->second;

    std::optional<std::uint32_t> result;
    try {
        if (textures.size() > MAX_IMAGES)
            throw std::runtime_error(
                std::format("at most {} images can be loaded", MAX_IMAGES)
            );
        std::optional<std::string> bytes = VFS(content::root()).readFile(path);
        if (!bytes)
            throw std::runtime_error("file not found in content");
        png::Image img = png::decode(*bytes, MAX_SIDE);
        result = upload(
            img.rgba,
            static_cast<std::uint32_t>(img.width),
            static_cast<std::uint32_t>(img.height)
        );
    } catch (const std::exception& e) {
        Logger::Log(std::format("cannot load image \"{}\": {}", key, e.what()), "Error");
    }
    byPath.emplace(std::move(key), result);
    return result;
}

vk::DescriptorSet graphic::image::Cache::set(std::uint32_t index) const {
    if (index >= textures.size())
        index = 0;
    return *textures[index].set;
}

std::uint32_t graphic::image::Cache::upload(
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
    queue.submit(
        vk::SubmitInfo{.commandBufferCount = 1, .pCommandBuffers = &*cmd},
        nullptr
    );
    queue.waitIdle();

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

    textures.push_back(std::move(tex));
    return static_cast<std::uint32_t>(textures.size() - 1);
}
