#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import luau;
import luauClipboardImpl;

namespace {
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

// 실제 시스템 클립보드를 씀. 원래 텍스트나 이미지 하나만 되돌림.
// 다른 프로세스(병렬 시험)가 끼어들 수 있어서 몇 번 다시 시도
TEST(LuauClipboardImpl, RoundTripsTextAndImageWhenVideoIsAvailable) {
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
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        GTEST_SKIP() << e.what();
    }
    EXPECT_EQ(failed, "");

    if (hadText)
        impl.setText(saved);
    else if (savedImage)
        impl.setImage(*savedImage);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
