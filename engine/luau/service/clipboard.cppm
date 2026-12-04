export module luau:service.clipboard;
import signal_safe;

import std;

export namespace luau::object {
    struct ClipboardImage {
        int width = 0;
        int height = 0;
        // RGBA8, 위 줄부터
        std::string pixels;
    };

    constexpr int kMaxClipboardImageSide = 16384;
    constexpr std::size_t kMaxClipboardImageBytes = 256u * 1024 * 1024;

    // 규칙에 어긋나면 std::invalid_argument
    void validateClipboardImage(double width, double height, std::size_t bytes);

    class ClipboardBackend {
       public:
        virtual ~ClipboardBackend() = default;

        virtual bool hasText() const = 0;
        virtual std::string text() const = 0;
        virtual void setText(const std::string& text) = 0;
        virtual void clear() = 0;

        // 읽을 수 있는 이미지가 없으면 nullopt
        virtual std::optional<ClipboardImage> image() const = 0;
        // 크기는 validateClipboardImage를 통과한 값
        virtual void setImage(ClipboardImage image) = 0;

        // MIME 형식 이름
        virtual std::vector<std::string> formats() const = 0;
    };

    class Clipboard {
       protected:
        ClipboardBackend& clipboard;

       public:
        SafeSignal<> changed;

        explicit Clipboard(ClipboardBackend& backend)
            : clipboard(backend) {}

        Clipboard(const Clipboard&) = delete;
        Clipboard& operator=(const Clipboard&) = delete;

        // 규칙에 어긋나면 std::invalid_argument
        void setImage(double width, double height, std::string_view pixels);

        void notifyChanged() { changed.fire(); }
    };
}

void luau::object::validateClipboardImage(
    double width,
    double height,
    std::size_t bytes
) {
    auto side = [](double v, const char* name) {
        if (v != std::trunc(v) || v < 1 || v > kMaxClipboardImageSide)
            throw std::invalid_argument(
                std::format(
                    "{} must be an integer between 1 and {}",
                    name,
                    kMaxClipboardImageSide
                )
            );
    };
    side(width, "width");
    side(height, "height");

    auto expected =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    if (expected > kMaxClipboardImageBytes)
        throw std::invalid_argument(
            std::format(
                "image is larger than {} bytes", kMaxClipboardImageBytes
            )
        );
    if (bytes != expected)
        throw std::invalid_argument(
            std::format(
                "pixels must be width * height * 4 = {} bytes, got {}",
                expected,
                bytes
            )
        );
}

void luau::object::Clipboard::setImage(
    double width,
    double height,
    std::string_view pixels
) {
    // 큰 버퍼를 복사하기 전에 검증
    validateClipboardImage(width, height, pixels.size());

    clipboard.setImage(
        ClipboardImage{
            static_cast<int>(width),
            static_cast<int>(height),
            std::string(pixels),
        }
    );
}
