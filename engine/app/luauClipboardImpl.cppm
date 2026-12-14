module;
#include <SDL3/SDL.h>

// 다른 번역 단위와 심볼이 겹치지 않게 static
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#include <stb_image.h>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

export module luauClipboardImpl;
import luau;

import std;

namespace {
    // 읽을 때 시도하는 순서
    constexpr std::array<const char*, 4> kReadableImages = {
        "image/png", "image/bmp", "image/jpeg", "image/gif"
    };

    void appendBytes(void* context, void* data, int size) {
        auto* out = static_cast<std::string*>(context);
        out->append(static_cast<const char*>(data), static_cast<std::size_t>(size));
    }

    // SDL이 cleanup을 부를 때까지 살아 있음. 인코딩은 요청이 올 때 한 번
    struct ImageOffer {
        luau::object::ClipboardImage image;
        std::string png;
        std::string bmp;

        static const void* provide(void* user, const char* mime, std::size_t* size) {
            auto* self = static_cast<ImageOffer*>(user);
            const luau::object::ClipboardImage& img = self->image;

            std::string* out = nullptr;
            if (mime && std::string_view(mime) == "image/png") {
                if (self->png.empty())
                    stbi_write_png_to_func(
                        appendBytes, &self->png, img.width, img.height, 4,
                        img.pixels.data(), img.width * 4
                    );
                out = &self->png;
            } else if (mime && std::string_view(mime) == "image/bmp") {
                if (self->bmp.empty())
                    stbi_write_bmp_to_func(
                        appendBytes, &self->bmp, img.width, img.height, 4,
                        img.pixels.data()
                    );
                out = &self->bmp;
            }

            if (!out || out->empty()) {
                *size = 0;
                return nullptr;
            }
            *size = out->size();
            return out->data();
        }

        static void cleanup(void* user) { delete static_cast<ImageOffer*>(user); }
    };
}

// SetImage와 같은 크기 제한. 넘거나 읽을 수 없으면 nullopt
export std::optional<luau::object::ClipboardImage> decodeClipboardImage(
    std::string_view bytes
) {
    if (bytes.size() > static_cast<std::size_t>(INT_MAX))
        return std::nullopt;
    const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const int size = static_cast<int>(bytes.size());

    int w = 0;
    int h = 0;
    int channels = 0;
    if (!stbi_info_from_memory(data, size, &w, &h, &channels))
        return std::nullopt;
    if (w < 1 || h < 1 || w > luau::object::kMaxClipboardImageSide ||
        h > luau::object::kMaxClipboardImageSide ||
        static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4 >
            luau::object::kMaxClipboardImageBytes)
        return std::nullopt;

    stbi_uc* pixels = stbi_load_from_memory(data, size, &w, &h, &channels, 4);
    if (!pixels)
        return std::nullopt;

    luau::object::ClipboardImage out;
    out.width = w;
    out.height = h;
    out.pixels.assign(
        reinterpret_cast<const char*>(pixels),
        static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4
    );
    stbi_image_free(pixels);
    return out;
}

export class LuauClipboardImpl : public luau::object::ClipboardBackend {
   public:
    bool hasText() const override { return SDL_HasClipboardText(); }

    std::string text() const override {
        char* text = SDL_GetClipboardText();
        if (!text)
            return {};
        std::string out = text;
        SDL_free(text);
        return out;
    }

    void setText(const std::string& text) override {
        if (!SDL_SetClipboardText(text.c_str()))
            throw std::runtime_error(SDL_GetError());
    }

    void clear() override {
        if (!SDL_ClearClipboardData())
            throw std::runtime_error(SDL_GetError());
    }

    std::optional<luau::object::ClipboardImage> image() const override {
        for (const char* mime : kReadableImages) {
            if (!SDL_HasClipboardData(mime))
                continue;

            std::size_t size = 0;
            void* data = SDL_GetClipboardData(mime, &size);
            if (!data)
                continue;

            auto out = decodeClipboardImage(
                std::string_view(static_cast<const char*>(data), size)
            );
            SDL_free(data);
            if (out)
                return out;
        }
        return std::nullopt;
    }

    void setImage(luau::object::ClipboardImage image) override {
        static const char* kOffered[] = {"image/png", "image/bmp"};

        auto* offer = new ImageOffer{std::move(image), {}, {}};
        // 실패해도 SDL이 cleanup을 불러 offer를 지움
        if (!SDL_SetClipboardData(
                &ImageOffer::provide, &ImageOffer::cleanup, offer, kOffered,
                std::size(kOffered)
            ))
            throw std::runtime_error(SDL_GetError());
    }

    std::vector<std::string> formats() const override {
        std::vector<std::string> out;
        std::size_t count = 0;
        char** types = SDL_GetClipboardMimeTypes(&count);
        if (!types)
            return out;

        for (std::size_t i = 0; i < count; i++)
            if (types[i])
                out.emplace_back(types[i]);
        SDL_free(types);
        return out;
    }
};
