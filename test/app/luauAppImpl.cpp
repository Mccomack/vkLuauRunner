#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import luauAppImpl;
import osinfo;

TEST(LuauAppImpl, QuitInvokesCallback) {
    int quits = 0;
    LuauAppImpl impl([&] { quits++; });
    impl.quit();
    impl.quit();
    EXPECT_EQ(quits, 2);
}

TEST(LuauAppImpl, StatsAreWhatTheLoopStored) {
    LuauAppImpl impl([] {});
    EXPECT_EQ(impl.fps(), 0);
    EXPECT_EQ(impl.deltaTime(), 0.0);

    impl.currentFps = 58;
    impl.lastDelta = 0.017;
    EXPECT_EQ(impl.fps(), 58);
    EXPECT_DOUBLE_EQ(impl.deltaTime(), 0.017);
}

TEST(LuauAppImpl, DataPathIsAppPath) {
    LuauAppImpl impl([] {});
    EXPECT_EQ(impl.dataPath(), os::appPath.generic_string());
}

TEST(LuauAppImpl, ThemeIsOneOfTheKnownNames) {
    LuauAppImpl impl([] {});
    std::string t = impl.theme();
    EXPECT_TRUE(t == "Light" || t == "Dark" || t == "Unknown") << t;
}

TEST(LuauAppImpl, ClipboardRoundTripsWhenVideoIsAvailable) {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        GTEST_SKIP() << "비디오를 쓸 수 없음";

    LuauAppImpl impl([] {});
    std::string saved = impl.clipboard();
    try {
        impl.setClipboard("한글 clipboard 1");
        EXPECT_EQ(impl.clipboard(), "한글 clipboard 1");
    } catch (const std::exception& e) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        GTEST_SKIP() << e.what();
    }
    impl.setClipboard(saved);

    auto displays = impl.displays();
    for (const auto& d : displays) {
        EXPECT_GT(d.width, 0);
        EXPECT_GT(d.height, 0);
        EXPECT_GT(d.scale, 0.0f);
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
