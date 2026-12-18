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

    struct GlyphBitmap {
        int width = 0;
        int height = 0;
        // 펜 위치 기준(px, 아래로 +y). 요청한 굽기 크기의 px
        glm::vec2 offset0{0.0f};
        glm::vec2 offset1{0.0f};
        std::vector<unsigned char> pixels;
    };

    // ascent, lineHeight, advance는 GlyphAtlas::BAKE_PIXEL_SIZE 기준 px
    class GlyphRasterizer {
       public:
        virtual ~GlyphRasterizer() = default;

        virtual float ascent() const = 0;
        virtual float lineHeight() const = 0;
        // 어느 폰트에도 없으면 nullopt
        virtual std::optional<float> advance(char32_t codepoint) = 0;
        // 글리프 크기는 pixelSize(px). 1 이상
        virtual std::optional<GlyphBitmap> rasterize(
            char32_t codepoint,
            int pixelSize
        ) = 0;
    };

    // bundledDir의 폰트 다음에 OS별 시스템 폰트. 없는 파일도 포함
    std::vector<std::filesystem::path> fallbackFontPaths(
        const std::filesystem::path& bundledDir
    );

    class GlyphAtlas {
       public:
        // 글리프를 구울 수 있는 최대 크기(px). 더 크면 늘려서 그림
        static constexpr float BAKE_PIXEL_SIZE = 48.0f;
        static constexpr uint32_t ATLAS_SIZE = 2048;
        // 오른쪽 아래 구석에 구운 단색 블록 한 변(px). 사각형 그리기에 씀
        static constexpr uint32_t SOLID_SIZE = 4;
        static constexpr uint32_t PADDING = 2;

       private:
        struct Glyph {
            glm::vec2 uv0{0.0f};
            glm::vec2 uv1{0.0f};
            glm::vec2 offset0{0.0f};
            glm::vec2 offset1{0.0f};
            bool visible = false;
        };

        static std::uint64_t keyOf(char32_t codepoint, int bakeSize) {
            return static_cast<std::uint64_t>(bakeSize) << 32 | codepoint;
        }

        // 구울 정수 크기. 그릴 크기를 반올림하고 BAKE_PIXEL_SIZE로 제한
        static int bakeSizeFor(float pixelSize);

        // measure가 const라도 대체 폰트를 늦게 읽도록 포인터로 둠
        std::unique_ptr<GlyphRasterizer> rasterizer;

        std::unordered_map<std::uint64_t, Glyph> glyphs;
        std::unordered_set<char32_t> missing;
        mutable std::unordered_map<char32_t, float> advances;

        float ascent = 0.0f;
        float lineHeight = 0.0f;

        std::vector<unsigned char> pixels;

        uint32_t shelfX = 0;
        uint32_t shelfY = 0;
        uint32_t shelfHeight = 0;
        bool full = false;

        uint32_t dirtyBegin = 0;
        uint32_t dirtyEnd = 0;

        void reset();
        std::optional<Glyph> pack(const GlyphBitmap& bitmap);
        const Glyph* find(char32_t codepoint, int bakeSize);
        float advanceOf(char32_t codepoint) const;

       public:
        explicit GlyphAtlas(
            std::vector<unsigned char> fontData,
            std::vector<std::filesystem::path> fallbackFonts = {}
        );
        explicit GlyphAtlas(std::unique_ptr<GlyphRasterizer> rasterizer);

        const std::vector<unsigned char>& getPixels() const { return pixels; }

        std::size_t glyphCount() const { return glyphs.size(); }
        bool isFull() const { return full; }

        // 그리던 정점의 UV가 무효가 되므로 프레임 경계에서만
        bool evictIfFull();

        // 바뀐 행 [first, last). 꺼내면 비움
        std::optional<std::pair<uint32_t, uint32_t>> takeDirtyRows();

        // pos: 좌상단 원점(px), pixelSize: 글자 높이(px)
        void layout(
            std::vector<TextVertex>& vertices,
            std::string_view utf8,
            glm::vec2 pos,
            float pixelSize,
            glm::vec4 color
        );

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

        void createAtlasImage(const vk::raii::PhysicalDevice& physicalDevice);
        void uploadAtlasRows(
            const vk::raii::PhysicalDevice& physicalDevice,
            const vk::raii::CommandPool& commandPool,
            const vk::raii::Queue& queue,
            uint32_t first,
            uint32_t last,
            vk::ImageLayout oldLayout
        );
        void createDescriptors();
        void createPipeline(
            vk::Format colorFormat,
            const std::filesystem::path& shaderPath,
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
            const std::filesystem::path& shaderPath,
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

        void clear();

        // 기록 전에 호출. 새로 구운 글리프를 이미지에 올림
        void flushAtlas(
            const vk::raii::PhysicalDevice& physicalDevice,
            const vk::raii::CommandPool& commandPool,
            const vk::raii::Queue& queue
        );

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

namespace {
    constexpr float TAB_SPACES = 4.0f;

    // 폰트에서 찾지 않음: 없으면 대체 폰트를 전부 읽고 '?'로 그려짐
    bool isControl(char32_t cp) {
        return cp < 0x20 || (cp >= 0x7F && cp < 0xA0);
    }

    using FontBytes = std::shared_ptr<const std::vector<unsigned char>>;

    // 창마다 렌더러가 있어 수십 MB 시스템 폰트를 한 벌만 둠
    FontBytes loadSharedFont(const std::filesystem::path& path) {
        static std::mutex mutex;
        static std::map<
            std::filesystem::path,
            std::weak_ptr<const std::vector<unsigned char>>>
            cache;

        std::scoped_lock lock(mutex);

        if (FontBytes hit = cache[path].lock())
            return hit;

        auto data = std::make_shared<const std::vector<unsigned char>>(
            readBinaryFile(path)
        );
        cache[path] = data;

        return data;
    }

    class FontRasterizer final : public graphic::text::GlyphRasterizer {
        struct Face {
            FontBytes data;
            stbtt_fontinfo info{};
        };

        std::vector<Face> faces;
        std::vector<std::filesystem::path> pending;

        // 글자 높이 1px당 em 크기. 대체 폰트도 em을 맞춤
        float emPerPixel = 0.0f;
        float ascentPx = 0.0f;
        float lineHeightPx = 0.0f;

        static std::optional<Face> open(FontBytes data) {
            Face face{.data = std::move(data)};
            const unsigned char* bytes = face.data->data();

            if (face.data->size() < 12)
                return std::nullopt;

            int offset = stbtt_GetFontOffsetForIndex(bytes, 0);
            if (offset < 0 || !stbtt_InitFont(&face.info, bytes, offset))
                return std::nullopt;

            return face;
        }

        bool loadNextFallback() {
            while (!pending.empty()) {
                std::filesystem::path path = std::move(pending.front());
                pending.erase(pending.begin());

                std::optional<Face> face;
                try {
                    face = open(loadSharedFont(path));
                } catch (const std::exception&) {
                    continue;
                }

                if (!face)
                    continue;

                faces.push_back(std::move(*face));

                return true;
            }

            return false;
        }

        float scaleOf(const Face& face, float pixelSize) const {
            return stbtt_ScaleForMappingEmToPixels(
                &face.info, emPerPixel * pixelSize
            );
        }

        // 반환 포인터는 다음 find 전까지만 유효
        const Face* find(char32_t codepoint, int& glyph) {
            for (std::size_t i = 0; i < faces.size() || loadNextFallback();
                 i++) {
                glyph = stbtt_FindGlyphIndex(
                    &faces[i].info, static_cast<int>(codepoint)
                );
                if (glyph != 0)
                    return &faces[i];
            }

            return nullptr;
        }

       public:
        FontRasterizer(
            std::vector<unsigned char> primary,
            float pixelHeight,
            std::vector<std::filesystem::path> fallbacks
        )
            : pending(std::move(fallbacks)) {
            std::optional<Face> face = open(
                std::make_shared<const std::vector<unsigned char>>(
                    std::move(primary)
                )
            );
            if (!face)
                throw std::runtime_error("cannot parse font file");

            const float scale =
                stbtt_ScaleForPixelHeight(&face->info, pixelHeight);
            emPerPixel = scale /
                         stbtt_ScaleForMappingEmToPixels(&face->info, 1.0f) /
                         pixelHeight;

            int ascentRaw, descentRaw, lineGapRaw;
            stbtt_GetFontVMetrics(
                &face->info, &ascentRaw, &descentRaw, &lineGapRaw
            );
            ascentPx = ascentRaw * scale;
            lineHeightPx = (ascentRaw - descentRaw + lineGapRaw) * scale;

            faces.push_back(std::move(*face));
        }

        float ascent() const override { return ascentPx; }
        float lineHeight() const override { return lineHeightPx; }

        std::optional<float> advance(char32_t codepoint) override {
            int glyph = 0;
            const Face* face = find(codepoint, glyph);
            if (!face)
                return std::nullopt;

            int advanceRaw, bearing;
            stbtt_GetGlyphHMetrics(&face->info, glyph, &advanceRaw, &bearing);

            return advanceRaw *
                   scaleOf(*face, graphic::text::GlyphAtlas::BAKE_PIXEL_SIZE);
        }

        std::optional<graphic::text::GlyphBitmap> rasterize(
            char32_t codepoint,
            int pixelSize
        ) override {
            int glyph = 0;
            const Face* face = find(codepoint, glyph);
            if (!face)
                return std::nullopt;

            const float scale = scaleOf(*face, static_cast<float>(pixelSize));

            graphic::text::GlyphBitmap bitmap;

            int x0, y0, x1, y1;
            stbtt_GetGlyphBitmapBox(
                &face->info, glyph, scale, scale, &x0, &y0, &x1, &y1
            );
            if (x1 <= x0 || y1 <= y0)
                return bitmap;

            bitmap.width = x1 - x0;
            bitmap.height = y1 - y0;
            bitmap.pixels.assign(
                static_cast<std::size_t>(bitmap.width) * bitmap.height, 0
            );

            stbtt_MakeGlyphBitmap(
                &face->info,
                bitmap.pixels.data(),
                bitmap.width,
                bitmap.height,
                bitmap.width,
                scale,
                scale,
                glyph
            );

            bitmap.offset0 = {static_cast<float>(x0), static_cast<float>(y0)};
            bitmap.offset1 = {static_cast<float>(x1), static_cast<float>(y1)};

            return bitmap;
        }
    };
}

std::vector<std::filesystem::path> graphic::text::fallbackFontPaths(
    const std::filesystem::path& bundledDir
) {
    std::vector<std::filesystem::path> paths;

    try {
        for (const auto& entry :
             std::filesystem::directory_iterator(bundledDir)) {
            std::string ext = entry.path().extension().string();
            std::ranges::transform(ext, ext.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (ext == ".ttf" || ext == ".otf" || ext == ".ttc")
                paths.push_back(entry.path());
        }
    } catch (const std::filesystem::filesystem_error&) {
    }

    std::ranges::sort(paths);

#if defined(__APPLE__)
    paths.emplace_back("/System/Library/Fonts/AppleSDGothicNeo.ttc");
    paths.emplace_back("/System/Library/Fonts/Supplemental/Arial Unicode.ttf");
#elif defined(_WIN32)
    const char* windir = std::getenv("WINDIR");
    std::filesystem::path fonts =
        std::filesystem::path(windir ? windir : "C:\\Windows") / "Fonts";
    paths.push_back(fonts / "malgun.ttf");
    paths.push_back(fonts / "seguisym.ttf");
#else
    for (const char* path : {
             "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
             "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
             "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
             "/usr/share/fonts/truetype/nanum/NanumGothic.ttf",
             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
         })
        paths.emplace_back(path);
#endif

    return paths;
}

graphic::text::GlyphAtlas::GlyphAtlas(
    std::vector<unsigned char> fontData,
    std::vector<std::filesystem::path> fallbackFonts
)
    : GlyphAtlas(
          std::make_unique<FontRasterizer>(
              std::move(fontData), BAKE_PIXEL_SIZE, std::move(fallbackFonts)
          )
      ) {}

graphic::text::GlyphAtlas::GlyphAtlas(
    std::unique_ptr<GlyphRasterizer> rasterizer_
)
    : rasterizer(std::move(rasterizer_)),
      ascent(rasterizer->ascent()),
      lineHeight(rasterizer->lineHeight()),
      pixels(static_cast<std::size_t>(ATLAS_SIZE) * ATLAS_SIZE, 0) {
    reset();
}

void graphic::text::GlyphAtlas::reset() {
    glyphs.clear();
    missing.clear();
    advances.clear();
    std::ranges::fill(pixels, 0);

    shelfX = 0;
    shelfY = 0;
    shelfHeight = 0;
    full = false;

    for (uint32_t y = ATLAS_SIZE - SOLID_SIZE; y < ATLAS_SIZE; y++)
        for (uint32_t x = ATLAS_SIZE - SOLID_SIZE; x < ATLAS_SIZE; x++)
            pixels[y * ATLAS_SIZE + x] = 255;

    dirtyBegin = 0;
    dirtyEnd = ATLAS_SIZE;
}

int graphic::text::GlyphAtlas::bakeSizeFor(float pixelSize) {
    if (!(pixelSize >= 1.0f))
        return 1;

    return static_cast<int>(std::min(std::round(pixelSize), BAKE_PIXEL_SIZE));
}

std::optional<graphic::text::GlyphAtlas::Glyph>
graphic::text::GlyphAtlas::pack(const GlyphBitmap& bitmap) {
    Glyph glyph{.offset0 = bitmap.offset0, .offset1 = bitmap.offset1};

    if (bitmap.width <= 0 || bitmap.height <= 0)
        return glyph;

    const auto w = static_cast<uint32_t>(bitmap.width);
    const auto h = static_cast<uint32_t>(bitmap.height);

    if (bitmap.pixels.size() < static_cast<std::size_t>(w) * h)
        throw std::invalid_argument("glyph bitmap is smaller than its size");

    // 아래쪽 단색 블록 줄은 비워 둠
    constexpr uint32_t limit = ATLAS_SIZE - SOLID_SIZE - PADDING;

    if (shelfX + w > ATLAS_SIZE) {
        shelfY += shelfHeight + PADDING;
        shelfX = 0;
        shelfHeight = 0;
    }

    if (w > ATLAS_SIZE || shelfY + h > limit)
        return std::nullopt;

    for (uint32_t row = 0; row < h; row++)
        std::memcpy(
            &pixels[(shelfY + row) * ATLAS_SIZE + shelfX],
            &bitmap.pixels[static_cast<std::size_t>(row) * w],
            w
        );

    constexpr float inv = 1.0f / ATLAS_SIZE;
    glyph.uv0 = glm::vec2(shelfX, shelfY) * inv;
    glyph.uv1 = glm::vec2(shelfX + w, shelfY + h) * inv;
    glyph.visible = true;

    if (dirtyBegin >= dirtyEnd) {
        dirtyBegin = shelfY;
        dirtyEnd = shelfY + h;
    } else {
        dirtyBegin = std::min(dirtyBegin, shelfY);
        dirtyEnd = std::max(dirtyEnd, shelfY + h);
    }

    shelfX += w + PADDING;
    shelfHeight = std::max(shelfHeight, h);

    return glyph;
}

const graphic::text::GlyphAtlas::Glyph* graphic::text::GlyphAtlas::find(
    char32_t codepoint,
    int bakeSize
) {
    const std::uint64_t key = keyOf(codepoint, bakeSize);

    if (auto it = glyphs.find(key); it != glyphs.end())
        return &it->second;

    if (missing.contains(codepoint))
        return nullptr;

    std::optional<GlyphBitmap> bitmap =
        rasterizer->rasterize(codepoint, bakeSize);
    if (!bitmap) {
        missing.insert(codepoint);
        return nullptr;
    }

    std::optional<Glyph> glyph = pack(*bitmap);
    if (!glyph) {
        full = true;

        // 다음 비우기까지 '?' 모양
        auto fallback = glyphs.find(keyOf(U'?', bakeSize));
        glyph = fallback == glyphs.end() ? Glyph{} : fallback->second;

        // 이 크기의 '?'도 못 구웠으면 다른 크기의 '?'를 늘려 씀
        for (int s = static_cast<int>(BAKE_PIXEL_SIZE);
             !glyph->visible && s >= 1;
             --s) {
            auto other = glyphs.find(keyOf(U'?', s));
            if (other == glyphs.end() || !other->second.visible)
                continue;
            const float k = static_cast<float>(bakeSize) / s;
            glyph = other->second;
            glyph->offset0 *= k;
            glyph->offset1 *= k;
        }
    }

    return &glyphs.emplace(key, *glyph).first->second;
}

float graphic::text::GlyphAtlas::advanceOf(char32_t codepoint) const {
    if (auto it = advances.find(codepoint); it != advances.end())
        return it->second;

    float advance = 0.0f;
    if (codepoint == U'\t')
        advance = advanceOf(U' ') * TAB_SPACES;
    else if (isControl(codepoint))
        advance = 0.0f;
    else if (std::optional<float> own = rasterizer->advance(codepoint))
        advance = *own;
    else if (std::optional<float> question = rasterizer->advance(U'?'))
        advance = *question;

    advances.emplace(codepoint, advance);

    return advance;
}

bool graphic::text::GlyphAtlas::evictIfFull() {
    if (!full)
        return false;

    reset();

    return true;
}

std::optional<std::pair<uint32_t, uint32_t>>
graphic::text::GlyphAtlas::takeDirtyRows() {
    if (dirtyBegin >= dirtyEnd)
        return std::nullopt;

    std::pair<uint32_t, uint32_t> rows{dirtyBegin, dirtyEnd};
    dirtyBegin = 0;
    dirtyEnd = 0;

    return rows;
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
    const vk::raii::PhysicalDevice& physicalDevice
) {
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

void graphic::text::Renderer::uploadAtlasRows(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::CommandPool& commandPool,
    const vk::raii::Queue& queue,
    uint32_t first,
    uint32_t last,
    vk::ImageLayout oldLayout
) {
    const std::vector<unsigned char>& pixels = atlas.getPixels();
    vk::DeviceSize offset = static_cast<vk::DeviceSize>(first) * ATLAS_SIZE;
    vk::DeviceSize size =
        static_cast<vk::DeviceSize>(last - first) * ATLAS_SIZE;

    graphic::Buffer staging = graphic::buffer::createBuffer(
        physicalDevice,
        device,
        size,
        vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible |
            vk::MemoryPropertyFlagBits::eHostCoherent
    );

    void* data = staging.bufferMemory.mapMemory(0, size);
    std::memcpy(data, pixels.data() + offset, size);
    staging.bufferMemory.unmapMemory();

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

    // 같은 큐의 앞선 프레임 샘플링이 끝난 뒤 덮어씀
    const bool sampled = oldLayout == vk::ImageLayout::eShaderReadOnlyOptimal;
    transitionImage(
        commandBuffer,
        *atlasImage,
        oldLayout,
        vk::ImageLayout::eTransferDstOptimal,
        sampled ? vk::AccessFlagBits::eShaderRead : vk::AccessFlags{},
        vk::AccessFlagBits::eTransferWrite,
        sampled ? vk::PipelineStageFlagBits::eFragmentShader
                : vk::PipelineStageFlagBits::eTopOfPipe,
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
        .imageOffset = {0, static_cast<int32_t>(first), 0},
        .imageExtent = {ATLAS_SIZE, last - first, 1}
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

    graphic::submitAndWait(device, queue, commandBuffer);
}

void graphic::text::Renderer::flushAtlas(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::CommandPool& commandPool,
    const vk::raii::Queue& queue
) {
    if (auto rows = atlas.takeDirtyRows())
        uploadAtlasRows(
            physicalDevice,
            commandPool,
            queue,
            rows->first,
            rows->second,
            vk::ImageLayout::eShaderReadOnlyOptimal
        );
}

void graphic::text::Renderer::clear() {
    vertices.clear();
    batches.clear();
    atlas.evictIfFull();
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
    const std::filesystem::path& shaderPath,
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

    std::vector<char> shaderCode = readShaderFile(shaderPath);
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
    const std::filesystem::path& shaderPath,
    const vk::raii::DescriptorSetLayout& imageLayout
)
    : device(device_),
      atlas(
          readBinaryFile(fontPath),
          fallbackFontPaths(fontPath.parent_path() / "fallback")
      ) {
    createAtlasImage(physicalDevice);
    atlas.takeDirtyRows();
    uploadAtlasRows(
        physicalDevice,
        commandPool,
        queue,
        0,
        ATLAS_SIZE,
        vk::ImageLayout::eUndefined
    );
    createDescriptors();
    createPipeline(colorFormat, shaderPath, imageLayout);
    createBuffers(physicalDevice, commandPool, queue);
}

void graphic::text::GlyphAtlas::layout(
    std::vector<TextVertex>& vertices,
    std::string_view utf8,
    glm::vec2 pos,
    float pixelSize,
    glm::vec4 color
) {
    const int bakeSize = bakeSizeFor(pixelSize);
    // 구운 크기와 그릴 크기가 같으면 1
    const float glyphScale = pixelSize / static_cast<float>(bakeSize);
    const float metricScale = pixelSize / BAKE_PIXEL_SIZE;

    const Glyph* fallback = find(U'?', bakeSize);

    float cursorX = 0.0f;
    float cursorY = ascent * metricScale;

    for (char32_t cp : utf8::decode(utf8)) {
        if (cp == U'\n') {
            cursorX = 0.0f;
            cursorY += lineHeight * metricScale;
            continue;
        }

        if (isControl(cp)) {
            cursorX += advanceOf(cp) * metricScale;
            continue;
        }

        const Glyph* glyph = find(cp, bakeSize);
        if (!glyph)
            glyph = fallback;

        const float advance = advanceOf(cp) * metricScale;

        if (!glyph || !glyph->visible) {
            cursorX += advance;
            continue;
        }

        if (vertices.size() / 4 >= MAX_QUADS)
            return;

        // 글리프 왼쪽 위를 정수 픽셀에 맞춰야 텍셀과 화면 픽셀이 1:1
        const glm::vec2 pen(cursorX, cursorY);
        const glm::vec2 p0 =
            glm::round(pos + pen + glyph->offset0 * glyphScale);
        const glm::vec2 p1 =
            p0 + (glyph->offset1 - glyph->offset0) * glyphScale;
        const glm::vec2 t0 = glyph->uv0;
        const glm::vec2 t1 = glyph->uv1;

        cursorX += advance;

        vertices.push_back({p0, t0, color});
        vertices.push_back({{p1.x, p0.y}, {t1.x, t0.y}, color});
        vertices.push_back({p1, t1, color});
        vertices.push_back({{p0.x, p1.y}, {t0.x, t1.y}, color});
    }
}

glm::vec2 graphic::text::GlyphAtlas::measure(
    std::string_view utf8,
    float pixelSize
) const {
    const float scale = pixelSize / BAKE_PIXEL_SIZE;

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

        lineWidth += advanceOf(cp);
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
