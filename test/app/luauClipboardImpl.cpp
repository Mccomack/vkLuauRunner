#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import luau;
import luauClipboardImpl;
import pngFixture;

namespace {
    void appendBigEndian(std::string& out, std::uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8)
            out.push_back(static_cast<char>((v >> shift) & 0xFF));
    }

    // 헤더만 있는 RGBA PNG. 크기 확인은 픽셀 데이터 전에 끝남
    std::string pngHeader(std::uint32_t width, std::uint32_t height) {
        std::string out("\x89PNG\r\n\x1a\n", 8);
        appendBigEndian(out, 13);
        out += "IHDR";
        appendBigEndian(out, width);
        appendBigEndian(out, height);
        out += std::string("\x08\x06\x00\x00\x00", 5);
        appendBigEndian(out, 0);
        appendBigEndian(out, 0);
        out += "IDAT";
        return out;
    }

    // 실패한 단계 이름. 성공하면 빈 문자열
    std::string roundTrip(LuauClipboardImpl& impl) {
        impl.setText("한글 clipboard 2");
        if (!impl.hasText() || impl.text() != "한글 clipboard 2")
            return "text";
        if (impl.formats().empty())
            return "text formats";

        std::string pixels;
        for (int i = 0; i < 3 * 2; i++) {
            pixels.push_back(static_cast<char>(i * 40));
            pixels.push_back(static_cast<char>(255 - i * 40));
            pixels.push_back(static_cast<char>(i));
            pixels.push_back(static_cast<char>(i % 2 ? 255 : 128));
        }
        impl.setImage(luau::object::ClipboardImage{3, 2, pixels});

        auto formats = impl.formats();
        if (std::ranges::find(formats, "image/png") == formats.end())
            return "image formats";

        auto img = impl.image();
        if (!img || img->width != 3 || img->height != 2 || img->pixels != pixels)
            return "image";

        impl.clear();
        if (impl.image() || impl.hasText())
            return "clear";
        return "";
    }
}

TEST(LuauClipboardImpl, DecodesAnImage) {
    auto img = decodeClipboardImage(pngFixture::kTwoPixels);
    ASSERT_TRUE(img);
    EXPECT_EQ(img->width, 2);
    EXPECT_EQ(img->height, 1);
    ASSERT_EQ(img->pixels.size(), 8u);
    EXPECT_EQ(img->pixels.substr(0, 4), std::string("\xff\x00\x00\xff", 4));
}

TEST(LuauClipboardImpl, RejectsImagesOverTheSetImageLimits) {
    EXPECT_FALSE(decodeClipboardImage(pngHeader(16385, 1)));
    EXPECT_FALSE(decodeClipboardImage(pngHeader(1, 16385)));
    EXPECT_FALSE(decodeClipboardImage(pngHeader(10000, 10000)));
    EXPECT_FALSE(decodeClipboardImage("not an image"));
    EXPECT_FALSE(decodeClipboardImage(""));
}

// 실제 클립보드를 덮어써서 VKLR_TEST_CLIPBOARD=1일 때만. 끼어들기 대비 재시도
TEST(LuauClipboardImpl, RoundTripsTextAndImageWhenVideoIsAvailable) {
    const char* optIn = std::getenv("VKLR_TEST_CLIPBOARD");
    if (!optIn || std::string_view(optIn) != "1")
        GTEST_SKIP() << "VKLR_TEST_CLIPBOARD=1이면 실제 클립보드로 시험";
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        GTEST_SKIP() << "비디오를 쓸 수 없음";

    LuauClipboardImpl impl;
    bool hadText = impl.hasText();
    std::string saved = impl.text();
    auto savedImage = impl.image();

    std::string failed;
    try {
        for (int attempt = 0; attempt < 5; attempt++) {
            failed = roundTrip(impl);
            if (failed.empty())
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    } catch (const std::exception& e) {
        failed = e.what();
    }
    EXPECT_EQ(failed, "");

    if (hadText)
        impl.setText(saved);
    else if (savedImage)
        impl.setImage(*savedImage);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
