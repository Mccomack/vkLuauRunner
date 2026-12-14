module;
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {
    // stb의 zlib 해제 버퍼가 상한 없이 두 배씩 커지는 것 방지
    thread_local std::size_t gReallocCap = 0;

    void* cappedRealloc(void* p, std::size_t size) {
        if (gReallocCap != 0 && size > gReallocCap)
            return nullptr;
        return std::realloc(p, size);
    }
}

#define STBI_MALLOC(size) std::malloc(size)
#define STBI_FREE(p) std::free(p)
#define STBI_REALLOC_SIZED(p, oldSize, newSize) cappedRealloc(p, newSize)
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include <stb_image.h>

export module pngImage;

import std;

export namespace png {
    struct Image {
        int width = 0;
        int height = 0;
        // 행 우선, 픽셀당 RGBA 4바이트
        std::vector<std::uint8_t> rgba;
    };

    // PNG가 아니거나 깨졌거나 한 변이 maxSide를 넘으면 std::invalid_argument
    Image decode(std::string_view bytes, int maxSide = 1024);
}

png::Image png::decode(std::string_view bytes, int maxSide) {
    if (bytes.empty() ||
        bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::invalid_argument("not a PNG image");

    const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const int len = static_cast<int>(bytes.size());

    // 압축 해제 전에 크기 확인: 작은 파일이 거대한 이미지로 풀리는 것 방지
    int w = 0;
    int h = 0;
    int channels = 0;
    if (!stbi_info_from_memory(data, len, &w, &h, &channels))
        throw std::invalid_argument("not a PNG image");
    if (w <= 0 || h <= 0 || w > maxSide || h > maxSide)
        throw std::invalid_argument(std::format(
            "PNG image is {}x{}; at most {}x{} is allowed", w, h, maxSide, maxSide
        ));

    // 16비트 RGBA, 줄마다 필터 바이트, 두 배 확장 여유
    const std::size_t rows = static_cast<std::size_t>(h);
    const std::size_t raw = static_cast<std::size_t>(w) * rows * 8 + rows * 8;
    gReallocCap = raw * 4 + bytes.size() * 2 + 65536;
    stbi_uc* pixels = stbi_load_from_memory(data, len, &w, &h, &channels, 4);
    gReallocCap = 0;
    if (!pixels)
        throw std::invalid_argument(
            std::format("cannot decode PNG image: {}", stbi_failure_reason())
        );

    Image out;
    out.width = w;
    out.height = h;
    out.rgba.assign(pixels, pixels + static_cast<std::size_t>(w) * h * 4);
    stbi_image_free(pixels);
    return out;
}
