module;
#include <glm/glm.hpp>

#include <cstdint>
#include <cstring>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

export module graphic:text;
import :common;
import :buffer;
import :pipeline;
import :drawBatch;
import :image;
import content;
import utf8;

import std;

import vulkan;

export namespace graphic::text {
    struct TextVertex {
        glm::vec2 pos;
        glm::vec2 uv;
        glm::vec4 color;
        // 사각형 중심 기준(px)
        glm::vec2 local{0.0f};
        glm::vec2 halfSize{0.0f};
        // 음수면 SDF 없이 아틀라스 샘플(글자)
        float radius = GLYPH_RADIUS;
        // 사각형 바깥쪽 테두리(px)
        float strokeWidth = 0.0f;
        glm::vec4 strokeColor{0.0f};
        // 이미지가 아니면 흰 텍스처라 무관
        glm::vec2 imageUV{0.0f};

        static constexpr float GLYPH_RADIUS = -1.0f;

        static vk::VertexInputBindingDescription getBindingDescription();
        static std::array<vk::VertexInputAttributeDescription, 9>
        getAttributeDescriptions();
    };

    // 음수, NaN은 0. 짧은 변의 절반을 넘지 않음
    float clampCornerRadius(glm::vec2 size, float radius);

    struct PushConstants {
        glm::vec2 screenSize;
    };

    constexpr uint32_t MAX_QUADS = 8192;

    class GlyphAtlas {
       public:
        // 아틀라스 글리프 크기(px), 그릴 때 스케일
        static constexpr float BAKE_PIXEL_SIZE = 48.0f;
        static constexpr uint32_t ATLAS_SIZE = 1024;
        // 오른쪽 아래 구석에 구운 단색 블록 한 변(px). 사각형 그리기에 씀
        static constexpr uint32_t SOLID_SIZE = 4;

       private:
        struct Range {
            char32_t first;
            int count;
            std::vector<stbtt_packedchar> chars;
        };

        std::vector<Range> ranges = {
            {U' ', 95, {}},      // Basic Latin
            {U' ', 96, {}}  // Latin-1 Supplement
        };

        float ascent = 0.0f;
        float lineHeight = 0.0f;

        std::vector<unsigned char> pixels;

        std::vector<unsigned char> bakeAtlas(
            const std::vector<unsigned char>& fontData
        );
        const stbtt_packedchar* findGlyph(char32_t codepoint) const;

       public:
        explicit GlyphAtlas(const std::vector<unsigned char>& fontData);

        const std::vector<unsigned char>& getPixels() const { return pixels; }

        // pos: 좌상단 원점(px), pixelSize: 글자 높이(px)
        void layout(
            std::vector<TextVertex>& vertices,
            std::string_view utf8,
            glm::vec2 pos,
            float pixelSize,
            glm::vec4 color
        ) const;

        glm::vec2 measure(std::string_view utf8, float pixelSize) const;

        // pos: 좌상단 원점(px). 단색 블록을 늘려서 그림
        static void layoutRect(
            std::vector<TextVertex>& vertices,
            glm::vec2 pos,
            glm::vec2 size,
            glm::vec4 color
        );

        // 반지름이나 테두리가 있으면 쿼드를 테두리 + 1px 넓힘
        static void layoutRoundedRect(
            std::vector<TextVertex>& vertices,
            glm::vec2 pos,
            glm::vec2 size,
            glm::vec4 color,
            float radius,
            float strokeWidth = 0.0f,
            glm::vec4 strokeColor = glm::vec4(0.0f)
        );

        // imageUV는 pos에서 (0, 0), pos + size에서 (1, 1)
        static void layoutImage(
            std::vector<TextVertex>& vertices,
            glm::vec2 pos,
            glm::vec2 size,
            glm::vec4 color,
            float radius
        );
    };

    class Renderer {
        static constexpr uint32_t ATLAS_SIZE = GlyphAtlas::ATLAS_SIZE;

        const vk::raii::Device& device;

        GlyphAtlas atlas;

        vk::raii::Image atlasImage = nullptr;
        vk::raii::DeviceMemory atlasMemory = nullptr;
        vk::raii::ImageView atlasView = nullptr;
        vk::raii::Sampler atlasSampler = nullptr;

        vk::raii::DescriptorSetLayout descriptorSetLayout = nullptr;
        vk::raii::DescriptorPool descriptorPool = nullptr;
        vk::raii::DescriptorSet descriptorSet = nullptr;

        vk::raii::PipelineLayout pipelineLayout = nullptr;
        vk::raii::Pipeline pipeline = nullptr;

        graphic::Buffer indexBuffer;
        std::vector<graphic::Buffer> vertexBuffers;
        std::vector<TextVertex*> vertexMapped;

        std::vector<TextVertex> vertices;
        BatchList batches;

        std::uint32_t quadCount() const {
            return static_cast<std::uint32_t>(vertices.size() / 4);
        }

        void createAtlasImage(
            const vk::raii::PhysicalDevice& physicalDevice,
            const vk::raii::CommandPool& commandPool,
            const vk::raii::Queue& queue,
            const std::vector<unsigned char>& pixels
        );
        void createDescriptors();
        void createPipeline(
            vk::Format colorFormat,
            const vk::raii::DescriptorSetLayout& imageLayout
        );
        void createBuffers(
            const vk::raii::PhysicalDevice& physicalDevice,
            const vk::raii::CommandPool& commandPool,
            const vk::raii::Queue& queue
        );

       public:
        Renderer(
            const vk::raii::PhysicalDevice& physicalDevice,
            const vk::raii::Device& device,
            const vk::raii::CommandPool& commandPool,
            const vk::raii::Queue& queue,
            vk::Format colorFormat,
            const std::filesystem::path& fontPath,
            const vk::raii::DescriptorSetLayout& imageLayout
        );

        // pos: 좌상단 원점(px), pixelSize: 글자 높이(px)
        void draw(
            std::string_view utf8,
            glm::vec2 pos,
            float pixelSize,
            glm::vec4 color = glm::vec4(1.0f)
        );

        glm::vec2 measure(std::string_view utf8, float pixelSize) const;

        // 글자와 같은 목록에 쌓여서 그린 순서대로 겹침
        void drawRect(glm::vec2 pos, glm::vec2 size, glm::vec4 color);
        void drawRoundedRect(
            glm::vec2 pos,
            glm::vec2 size,
            glm::vec4 color,
            float radius,
            float strokeWidth = 0.0f,
            glm::vec4 strokeColor = glm::vec4(0.0f)
        );
        // image: image::Cache 번호
        void drawImage(
            std::uint32_t image,
            glm::vec2 pos,
            glm::vec2 size,
            glm::vec4 color,
            float radius
        );
        // 이후 그리기에 적용. x, y, 폭, 높이(px)
        void setClip(std::optional<glm::vec4> clip) {
            batches.setClip(quadCount(), clip);
        }

        void clear() {
            vertices.clear();
            batches.clear();
        }

        void record(
            const vk::raii::CommandBuffer& commandBuffer,
            uint32_t frameIndex,
            vk::Extent2D extent,
            const image::Cache& images
        );
    };
}

namespace {
    std::vector<unsigned char> readBinaryFile(
        const std::filesystem::path& path
    ) {
        std::ifstream file(path, std::ios::ate | std::ios::binary);

        if (!file.is_open())
            throw std::runtime_error(
                std::format("cannot open file \"{}\"", path.generic_string())
            );

        std::size_t size = file.tellg();
        std::vector<unsigned char> data(size);

        file.seekg(0);
        file.read(reinterpret_cast<char*>(data.data()), size);

        return data;
    }

    std::vector<char> readShaderFile(const std::filesystem::path& path) {
        auto data = readBinaryFile(path);

        return std::vector<char>(data.begin(), data.end());
    }

    void transitionImage(
        const vk::raii::CommandBuffer& commandBuffer,
        const vk::Image image,
        vk::ImageLayout oldLayout,
        vk::ImageLayout newLayout,
        vk::AccessFlags srcAccess,
        vk::AccessFlags dstAccess,
        vk::PipelineStageFlags srcStage,
        vk::PipelineStageFlags dstStage
    ) {
        vk::ImageMemoryBarrier barrier{
            .srcAccessMask = srcAccess,
            .dstAccessMask = dstAccess,
            .oldLayout = oldLayout,
            .newLayout = newLayout,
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

        commandBuffer.pipelineBarrier(srcStage, dstStage, {}, {}, {}, barrier);
    }
}

vk::VertexInputBindingDescription
graphic::text::TextVertex::getBindingDescription() {
    return vk::VertexInputBindingDescription{
        .binding = 0,
        .stride = sizeof(TextVertex),
        .inputRate = vk::VertexInputRate::eVertex
    };
}

std::array<vk::VertexInputAttributeDescription, 9>
graphic::text::TextVertex::getAttributeDescriptions() {
    return {
        vk::VertexInputAttributeDescription{
            .location = 0,
            .binding = 0,
            .format = vk::Format::eR32G32Sfloat,
            .offset = offsetof(TextVertex, pos)
        },
        vk::VertexInputAttributeDescription{
            .location = 1,
            .binding = 0,
            .format = vk::Format::eR32G32Sfloat,
            .offset = offsetof(TextVertex, uv)
        },
        vk::VertexInputAttributeDescription{
            .location = 2,
            .binding = 0,
            .format = vk::Format::eR32G32B32A32Sfloat,
            .offset = offsetof(TextVertex, color)
        },
        vk::VertexInputAttributeDescription{
            .location = 3,
            .binding = 0,
            .format = vk::Format::eR32G32Sfloat,
            .offset = offsetof(TextVertex, local)
        },
        vk::VertexInputAttributeDescription{
            .location = 4,
            .binding = 0,
            .format = vk::Format::eR32G32Sfloat,
            .offset = offsetof(TextVertex, halfSize)
        },
        vk::VertexInputAttributeDescription{
            .location = 5,
            .binding = 0,
            .format = vk::Format::eR32Sfloat,
            .offset = offsetof(TextVertex, radius)
        },
        vk::VertexInputAttributeDescription{
            .location = 6,
            .binding = 0,
            .format = vk::Format::eR32Sfloat,
            .offset = offsetof(TextVertex, strokeWidth)
        },
        vk::VertexInputAttributeDescription{
            .location = 7,
            .binding = 0,
            .format = vk::Format::eR32G32B32A32Sfloat,
            .offset = offsetof(TextVertex, strokeColor)
        },
        vk::VertexInputAttributeDescription{
            .location = 8,
            .binding = 0,
            .format = vk::Format::eR32G32Sfloat,
            .offset = offsetof(TextVertex, imageUV)
        },
    };
}

const stbtt_packedchar* graphic::text::GlyphAtlas::findGlyph(char32_t codepoint
) const {
    for (const Range& range : ranges) {
        if (codepoint >= range.first &&
            codepoint < range.first + static_cast<char32_t>(range.count))
            return &range.chars[codepoint - range.first];
    }

    return nullptr;
}

graphic::text::GlyphAtlas::GlyphAtlas(
    const std::vector<unsigned char>& fontData
)
    : pixels(bakeAtlas(fontData)) {}

std::vector<unsigned char> graphic::text::GlyphAtlas::bakeAtlas(
    const std::vector<unsigned char>& fontData
) {
    stbtt_fontinfo info;
    int fontOffset = stbtt_GetFontOffsetForIndex(fontData.data(), 0);

    if (fontOffset < 0 || !stbtt_InitFont(&info, fontData.data(), fontOffset))
        throw std::runtime_error("cannot parse font file");

    int ascentRaw, descentRaw, lineGapRaw;
    stbtt_GetFontVMetrics(&info, &ascentRaw, &descentRaw, &lineGapRaw);

    float scale = stbtt_ScaleForPixelHeight(&info, BAKE_PIXEL_SIZE);
    ascent = ascentRaw * scale;
    lineHeight = (ascentRaw - descentRaw + lineGapRaw) * scale;

    std::vector<unsigned char> pixels(ATLAS_SIZE * ATLAS_SIZE, 0);

    stbtt_pack_context packContext;
    if (!stbtt_PackBegin(
            &packContext, pixels.data(), ATLAS_SIZE, ATLAS_SIZE, 0, 2, nullptr
        ))
        throw std::runtime_error("cannot begin font packing");

    stbtt_PackSetOversampling(&packContext, 2, 2);

    for (Range& range : ranges) {
        range.chars.resize(range.count);

        if (!stbtt_PackFontRange(
                &packContext,
                fontData.data(),
                0,
                BAKE_PIXEL_SIZE,
                static_cast<int>(range.first),
                range.count,
                range.chars.data()
            )) {
            stbtt_PackEnd(&packContext);
            throw std::runtime_error("font atlas is too small for glyphs");
        }
    }

    stbtt_PackEnd(&packContext);

    for (uint32_t y = ATLAS_SIZE - SOLID_SIZE; y < ATLAS_SIZE; y++)
        for (uint32_t x = ATLAS_SIZE - SOLID_SIZE; x < ATLAS_SIZE; x++)
            pixels[y * ATLAS_SIZE + x] = 255;

    return pixels;
}

float graphic::text::clampCornerRadius(glm::vec2 size, float radius) {
    const float limit =
        std::max(0.0f, std::min(std::abs(size.x), std::abs(size.y)) * 0.5f);

    if (!(radius > 0.0f))
        return 0.0f;

    return std::min(radius, limit);
}

void graphic::text::GlyphAtlas::layoutRect(
    std::vector<TextVertex>& vertices,
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color
) {
    layoutRoundedRect(vertices, pos, size, color, 0.0f);
}

namespace {
    void layoutBox(
        std::vector<graphic::text::TextVertex>& vertices,
        glm::vec2 pos,
        glm::vec2 size,
        glm::vec4 color,
        float radius,
        float strokeWidth,
        glm::vec4 strokeColor,
        bool image
    ) {
        using graphic::text::GlyphAtlas;
        if (vertices.size() / 4 >= graphic::text::MAX_QUADS)
            return;

        // 블록 한가운데: 선형 보간이 가장자리 밖을 읽지 않음
        const float c =
            (GlyphAtlas::ATLAS_SIZE - GlyphAtlas::SOLID_SIZE * 0.5f) /
            GlyphAtlas::ATLAS_SIZE;
        const glm::vec2 uv(c, c);

        const float r = graphic::text::clampCornerRadius(size, radius);
        const float stroke = strokeWidth > 0.0f ? strokeWidth : 0.0f;
        const float pad = r > 0.0f || stroke > 0.0f ? stroke + 1.0f : 0.0f;

        const glm::vec2 half = glm::abs(size) * 0.5f;
        const glm::vec2 boxLo = glm::min(pos, pos + size);
        const glm::vec2 lo = boxLo - pad;
        const glm::vec2 hi = glm::max(pos, pos + size) + pad;
        const glm::vec2 center = (lo + hi) * 0.5f;
        const glm::vec2 extent = glm::max(glm::abs(size), glm::vec2(1e-6f));

        auto push = [&](glm::vec2 p) {
            glm::vec2 imageUV = image ? (p - boxLo) / extent : glm::vec2(0.0f);
            vertices.push_back(
                {p, uv, color, p - center, half, r, stroke, strokeColor, imageUV}
            );
        };

        push(lo);
        push({hi.x, lo.y});
        push(hi);
        push({lo.x, hi.y});
    }
}

void graphic::text::GlyphAtlas::layoutRoundedRect(
    std::vector<TextVertex>& vertices,
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color,
    float radius,
    float strokeWidth,
    glm::vec4 strokeColor
) {
    layoutBox(
        vertices, pos, size, color, radius, strokeWidth, strokeColor, false
    );
}

void graphic::text::GlyphAtlas::layoutImage(
    std::vector<TextVertex>& vertices,
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color,
    float radius
) {
    layoutBox(vertices, pos, size, color, radius, 0.0f, glm::vec4(0.0f), true);
}

void graphic::text::Renderer::createAtlasImage(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::CommandPool& commandPool,
    const vk::raii::Queue& queue,
    const std::vector<unsigned char>& pixels
) {
    vk::DeviceSize size = pixels.size();

    graphic::Buffer staging = graphic::buffer::createBuffer(
        physicalDevice,
        device,
        size,
        vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible |
            vk::MemoryPropertyFlagBits::eHostCoherent
    );

    void* data = staging.bufferMemory.mapMemory(0, size);
    std::memcpy(data, pixels.data(), pixels.size());
    staging.bufferMemory.unmapMemory();

    vk::ImageCreateInfo imageInfo{
        .imageType = vk::ImageType::e2D,
        .format = vk::Format::eR8Unorm,
        .extent = {ATLAS_SIZE, ATLAS_SIZE, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = vk::SampleCountFlagBits::e1,
        .tiling = vk::ImageTiling::eOptimal,
        .usage = vk::ImageUsageFlagBits::eTransferDst |
                 vk::ImageUsageFlagBits::eSampled,
        .sharingMode = vk::SharingMode::eExclusive,
        .initialLayout = vk::ImageLayout::eUndefined
    };
    atlasImage = vk::raii::Image(device, imageInfo);

    vk::MemoryRequirements memRequirements = atlasImage.getMemoryRequirements();
    vk::MemoryAllocateInfo allocInfo{
        .allocationSize = memRequirements.size,
        .memoryTypeIndex = graphic::findMemoryType(
            physicalDevice,
            memRequirements.memoryTypeBits,
            vk::MemoryPropertyFlagBits::eDeviceLocal
        )
    };
    atlasMemory = vk::raii::DeviceMemory(device, allocInfo);
    atlasImage.bindMemory(*atlasMemory, 0);

    vk::CommandBufferAllocateInfo cmdAllocInfo{
        .commandPool = *commandPool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1
    };
    vk::raii::CommandBuffer commandBuffer =
        std::move(device.allocateCommandBuffers(cmdAllocInfo).front());

    commandBuffer.begin(
        vk::CommandBufferBeginInfo{
            .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit
        }
    );

    transitionImage(
        commandBuffer,
        *atlasImage,
        vk::ImageLayout::eUndefined,
        vk::ImageLayout::eTransferDstOptimal,
        {},
        vk::AccessFlagBits::eTransferWrite,
        vk::PipelineStageFlagBits::eTopOfPipe,
        vk::PipelineStageFlagBits::eTransfer
    );

    vk::BufferImageCopy region{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {
            .aspectMask = vk::ImageAspectFlagBits::eColor,
            .mipLevel = 0,
            .baseArrayLayer = 0,
            .layerCount = 1
        },
        .imageOffset = {0, 0, 0},
        .imageExtent = {ATLAS_SIZE, ATLAS_SIZE, 1}
    };
    commandBuffer.copyBufferToImage(
        *staging.buffer,
        *atlasImage,
        vk::ImageLayout::eTransferDstOptimal,
        region
    );

    transitionImage(
        commandBuffer,
        *atlasImage,
        vk::ImageLayout::eTransferDstOptimal,
        vk::ImageLayout::eShaderReadOnlyOptimal,
        vk::AccessFlagBits::eTransferWrite,
        vk::AccessFlagBits::eShaderRead,
        vk::PipelineStageFlagBits::eTransfer,
        vk::PipelineStageFlagBits::eFragmentShader
    );

    commandBuffer.end();

    vk::SubmitInfo submitInfo{
        .commandBufferCount = 1, .pCommandBuffers = &*commandBuffer
    };
    queue.submit(submitInfo, nullptr);
    queue.waitIdle();

    vk::ImageViewCreateInfo viewInfo{
        .image = *atlasImage,
        .viewType = vk::ImageViewType::e2D,
        .format = vk::Format::eR8Unorm,
        .subresourceRange = {
            .aspectMask = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1
        }
    };
    atlasView = vk::raii::ImageView(device, viewInfo);

    vk::SamplerCreateInfo samplerInfo{
        .magFilter = vk::Filter::eLinear,
        .minFilter = vk::Filter::eLinear,
        .mipmapMode = vk::SamplerMipmapMode::eLinear,
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
        .anisotropyEnable = vk::False,
        .compareEnable = vk::False,
        .minLod = 0.0f,
        .maxLod = 0.0f,
        .borderColor = vk::BorderColor::eFloatTransparentBlack,
        .unnormalizedCoordinates = vk::False
    };
    atlasSampler = vk::raii::Sampler(device, samplerInfo);
}

void graphic::text::Renderer::createDescriptors() {
    vk::DescriptorSetLayoutBinding samplerBinding{
        .binding = 0,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
        .pImmutableSamplers = nullptr
    };

    vk::DescriptorSetLayoutCreateInfo layoutInfo{
        .bindingCount = 1, .pBindings = &samplerBinding
    };
    descriptorSetLayout = vk::raii::DescriptorSetLayout(device, layoutInfo);

    vk::DescriptorPoolSize poolSize{
        .type = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1
    };
    vk::DescriptorPoolCreateInfo poolInfo{
        .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
        .maxSets = 1,
        .poolSizeCount = 1,
        .pPoolSizes = &poolSize
    };
    descriptorPool = vk::raii::DescriptorPool(device, poolInfo);

    vk::DescriptorSetAllocateInfo allocInfo{
        .descriptorPool = *descriptorPool,
        .descriptorSetCount = 1,
        .pSetLayouts = &*descriptorSetLayout
    };
    descriptorSet = std::move(device.allocateDescriptorSets(allocInfo).front());

    vk::DescriptorImageInfo imageInfo{
        .sampler = *atlasSampler,
        .imageView = *atlasView,
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal
    };
    vk::WriteDescriptorSet write{
        .dstSet = *descriptorSet,
        .dstBinding = 0,
        .dstArrayElement = 0,
        .descriptorCount = 1,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .pImageInfo = &imageInfo
    };
    device.updateDescriptorSets(write, {});
}

void graphic::text::Renderer::createPipeline(
    vk::Format colorFormat,
    const vk::raii::DescriptorSetLayout& imageLayout
) {
    vk::PushConstantRange pushRange{
        .stageFlags = vk::ShaderStageFlagBits::eVertex,
        .offset = 0,
        .size = sizeof(PushConstants)
    };

    std::array<vk::DescriptorSetLayout, 2> setLayouts{
        *descriptorSetLayout, *imageLayout
    };
    vk::PipelineLayoutCreateInfo layoutInfo{
        .setLayoutCount = static_cast<uint32_t>(setLayouts.size()),
        .pSetLayouts = setLayouts.data(),
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &pushRange
    };
    pipelineLayout = vk::raii::PipelineLayout(device, layoutInfo);

    std::vector<char> shaderCode = readShaderFile(
        content::root() / "shaders" / "text.slang.spv"
    );
    vk::raii::ShaderModule shaderModule =
        graphic::pipeline::createShaderModule(device, shaderCode);

    std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages = {
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex,
            .module = *shaderModule,
            .pName = "vertMain",
        },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment,
            .module = *shaderModule,
            .pName = "fragMain",
        },
    };

    std::array<vk::DynamicState, 2> dynamicStates = {
        vk::DynamicState::eViewport,
        vk::DynamicState::eScissor,
    };
    vk::PipelineDynamicStateCreateInfo dynamicStateInfo{
        .dynamicStateCount = static_cast<uint32_t>(dynamicStates.size()),
        .pDynamicStates = dynamicStates.data(),
    };

    auto bindingDescription = TextVertex::getBindingDescription();
    auto attributeDescriptions = TextVertex::getAttributeDescriptions();
    vk::PipelineVertexInputStateCreateInfo vertexInputInfo{
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &bindingDescription,
        .vertexAttributeDescriptionCount =
            static_cast<uint32_t>(attributeDescriptions.size()),
        .pVertexAttributeDescriptions = attributeDescriptions.data(),
    };

    vk::PipelineInputAssemblyStateCreateInfo inputAssemblyInfo{
        .topology = vk::PrimitiveTopology::eTriangleList,
        .primitiveRestartEnable = vk::False,
    };

    // viewport, scissor: dynamic state라 개수만
    vk::PipelineViewportStateCreateInfo viewportStateInfo{
        .viewportCount = 1,
        .scissorCount = 1,
    };

    vk::PipelineRasterizationStateCreateInfo rasterizationStateInfo{
        .depthClampEnable = vk::False,
        .rasterizerDiscardEnable = vk::False,
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eNone,
        .frontFace = vk::FrontFace::eCounterClockwise,
        .depthBiasEnable = vk::False,
        .lineWidth = 1.0f,
    };

    vk::PipelineMultisampleStateCreateInfo multisampleStateInfo{
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
        .sampleShadingEnable = vk::False,
    };

    vk::PipelineColorBlendAttachmentState colorBlendAttachment{
        .blendEnable = vk::True,
        .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
        .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .colorBlendOp = vk::BlendOp::eAdd,
        .srcAlphaBlendFactor = vk::BlendFactor::eOne,
        .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .alphaBlendOp = vk::BlendOp::eAdd,
        .colorWriteMask = vk::ColorComponentFlagBits::eR |
                          vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB |
                          vk::ColorComponentFlagBits::eA,
    };

    vk::PipelineColorBlendStateCreateInfo colorBlendStateInfo{
        .logicOpEnable = vk::False,
        .attachmentCount = 1,
        .pAttachments = &colorBlendAttachment,
    };

    vk::PipelineRenderingCreateInfo renderingInfo{
        .colorAttachmentCount = 1, .pColorAttachmentFormats = &colorFormat
    };

    vk::GraphicsPipelineCreateInfo pipelineInfo{
        .pNext = &renderingInfo,
        .stageCount = static_cast<uint32_t>(shaderStages.size()),
        .pStages = shaderStages.data(),
        .pVertexInputState = &vertexInputInfo,
        .pInputAssemblyState = &inputAssemblyInfo,
        .pViewportState = &viewportStateInfo,
        .pRasterizationState = &rasterizationStateInfo,
        .pMultisampleState = &multisampleStateInfo,
        .pDepthStencilState = nullptr,
        .pColorBlendState = &colorBlendStateInfo,
        .pDynamicState = &dynamicStateInfo,
        .layout = *pipelineLayout,
        .renderPass = nullptr,
        .subpass = 0,
    };

    pipeline = device.createGraphicsPipeline(nullptr, pipelineInfo);
}

void graphic::text::Renderer::createBuffers(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::CommandPool& commandPool,
    const vk::raii::Queue& queue
) {
    std::vector<uint32_t> indices;
    indices.reserve(static_cast<std::size_t>(MAX_QUADS) * 6);

    for (uint32_t q = 0; q < MAX_QUADS; q++) {
        uint32_t base = q * 4;
        indices.insert(
            indices.end(),
            {base, base + 1, base + 2, base + 2, base + 3, base}
        );
    }

    indexBuffer = graphic::buffer::createIndexBffer(
        physicalDevice,
        device,
        commandPool,
        queue,
        indices.data(),
        indices.size() * sizeof(uint32_t)
    );

    vk::DeviceSize vertexBufferSize =
        static_cast<vk::DeviceSize>(MAX_QUADS) * 4 * sizeof(TextVertex);

    for (int i = 0; i < graphic::MAX_FRAMES_IN_FLIGHT; i++) {
        graphic::Buffer buf = graphic::buffer::createBuffer(
            physicalDevice,
            device,
            vertexBufferSize,
            vk::BufferUsageFlagBits::eVertexBuffer,
            vk::MemoryPropertyFlagBits::eHostVisible |
                vk::MemoryPropertyFlagBits::eHostCoherent
        );

        vertexMapped.push_back(
            static_cast<TextVertex*>(
                buf.bufferMemory.mapMemory(0, vertexBufferSize)
            )
        );
        vertexBuffers.push_back(std::move(buf));
    }
}

graphic::text::Renderer::Renderer(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::Device& device_,
    const vk::raii::CommandPool& commandPool,
    const vk::raii::Queue& queue,
    vk::Format colorFormat,
    const std::filesystem::path& fontPath,
    const vk::raii::DescriptorSetLayout& imageLayout
)
    : device(device_), atlas(readBinaryFile(fontPath)) {
    createAtlasImage(physicalDevice, commandPool, queue, atlas.getPixels());
    createDescriptors();
    createPipeline(colorFormat, imageLayout);
    createBuffers(physicalDevice, commandPool, queue);
}

void graphic::text::GlyphAtlas::layout(
    std::vector<TextVertex>& vertices,
    std::string_view utf8,
    glm::vec2 pos,
    float pixelSize,
    glm::vec4 color
) const {
    const float scale = pixelSize / BAKE_PIXEL_SIZE;

    const stbtt_packedchar* fallback = findGlyph(U'?');

    float cursorX = 0.0f;
    float cursorY = ascent;

    for (char32_t cp : utf8::decode(utf8)) {
        if (cp == U'\n') {
            cursorX = 0.0f;
            cursorY += lineHeight;
            continue;
        }

        const stbtt_packedchar* glyph = findGlyph(cp);
        if (!glyph)
            glyph = fallback;
        if (!glyph)
            continue;

        if (vertices.size() / 4 >= MAX_QUADS)
            return;

        stbtt_aligned_quad quad;
        float x = cursorX;
        float y = cursorY;
        stbtt_GetPackedQuad(
            glyph,
            ATLAS_SIZE,
            ATLAS_SIZE,
            // 상대 인덱스: 포인터 직접 전달이라 0
            0,
            &x,
            &y,
            &quad,
            0
        );

        cursorX = x;

        if (cp == U' ')  // 패딩 구운 공백은 빈 사각형 아님
            continue;

        if (quad.x1 <= quad.x0 || quad.y1 <= quad.y0)
            continue;

        auto toScreen = [&](float px, float py) {
            return pos + glm::vec2(px, py) * scale;
        };

        vertices.push_back({toScreen(quad.x0, quad.y0), {quad.s0, quad.t0}, color});
        vertices.push_back({toScreen(quad.x1, quad.y0), {quad.s1, quad.t0}, color});
        vertices.push_back({toScreen(quad.x1, quad.y1), {quad.s1, quad.t1}, color});
        vertices.push_back({toScreen(quad.x0, quad.y1), {quad.s0, quad.t1}, color});
    }
}

glm::vec2 graphic::text::GlyphAtlas::measure(
    std::string_view utf8,
    float pixelSize
) const {
    const float scale = pixelSize / BAKE_PIXEL_SIZE;
    const stbtt_packedchar* fallback = findGlyph(U'?');

    float lineWidth = 0.0f;
    float maxWidth = 0.0f;
    int lines = 1;

    for (char32_t cp : utf8::decode(utf8)) {
        if (cp == U'\n') {
            maxWidth = std::max(maxWidth, lineWidth);
            lineWidth = 0.0f;
            lines++;
            continue;
        }

        const stbtt_packedchar* glyph = findGlyph(cp);
        if (!glyph)
            glyph = fallback;
        if (!glyph)
            continue;

        lineWidth += glyph->xadvance;
    }

    maxWidth = std::max(maxWidth, lineWidth);

    return glm::vec2(maxWidth, lineHeight * lines) * scale;
}

void graphic::text::Renderer::draw(
    std::string_view utf8,
    glm::vec2 pos,
    float pixelSize,
    glm::vec4 color
) {
    atlas.layout(vertices, utf8, pos, pixelSize, color);
}

void graphic::text::Renderer::drawRect(
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color
) {
    GlyphAtlas::layoutRect(vertices, pos, size, color);
}

void graphic::text::Renderer::drawRoundedRect(
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color,
    float radius,
    float strokeWidth,
    glm::vec4 strokeColor
) {
    GlyphAtlas::layoutRoundedRect(
        vertices, pos, size, color, radius, strokeWidth, strokeColor
    );
}

void graphic::text::Renderer::drawImage(
    std::uint32_t image,
    glm::vec2 pos,
    glm::vec2 size,
    glm::vec4 color,
    float radius
) {
    batches.setImage(quadCount(), image);
    GlyphAtlas::layoutImage(vertices, pos, size, color, radius);
    batches.setImage(quadCount(), 0);
}

glm::vec2 graphic::text::Renderer::measure(
    std::string_view utf8,
    float pixelSize
) const {
    return atlas.measure(utf8, pixelSize);
}

void graphic::text::Renderer::record(
    const vk::raii::CommandBuffer& commandBuffer,
    uint32_t frameIndex,
    vk::Extent2D extent,
    const image::Cache& images
) {
    if (vertices.empty())
        return;

    std::memcpy(
        vertexMapped[frameIndex],
        vertices.data(),
        vertices.size() * sizeof(TextVertex)
    );

    commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline);

    commandBuffer.setViewport(0, graphic::newViewport(extent));

    PushConstants pc{
        .screenSize = glm::vec2(
            static_cast<float>(extent.width), static_cast<float>(extent.height)
        )
    };
    commandBuffer.pushConstants<PushConstants>(
        *pipelineLayout, vk::ShaderStageFlagBits::eVertex, 0, pc
    );

    commandBuffer.bindDescriptorSets(
        vk::PipelineBindPoint::eGraphics,
        *pipelineLayout,
        0,
        {*descriptorSet},
        {}
    );

    commandBuffer.bindVertexBuffers(
        0, {*vertexBuffers[frameIndex].buffer}, {vk::DeviceSize(0)}
    );
    commandBuffer.bindIndexBuffer(*indexBuffer.buffer, 0, vk::IndexType::eUint32);

    for (const Batch& b : batches.finish(quadCount())) {
        commandBuffer.setScissor(0, toScissor(b.clip, extent));
        commandBuffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            *pipelineLayout,
            1,
            {images.set(b.image)},
            {}
        );
        commandBuffer.drawIndexed(b.quadCount * 6, 1, b.firstQuad * 6, 0, 0);
    }
}
