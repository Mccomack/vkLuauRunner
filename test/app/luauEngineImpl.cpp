#include <SDL3/SDL.h>
#include <gtest/gtest.h>
import std;
import luauEngineImpl;
import luau;
import osinfo;

TEST(LuauEngineImpl, QuitInvokesCallback) {
    int quits = 0;
    LuauEngineImpl impl({}, [&] { quits++; });
    impl.quit();
    impl.quit();
    EXPECT_EQ(quits, 2);
}

TEST(LuauEngineImpl, StatsAreWhatTheLoopStored) {
    LuauEngineImpl impl({}, [] {});
    EXPECT_EQ(impl.deltaTime(), 0.0);

    impl.lastDelta = 0.017;
    EXPECT_DOUBLE_EQ(impl.deltaTime(), 0.017);
}

TEST(LuauEngineImpl, ArgsAreTheInjectedOnes) {
    LuauEngineImpl impl({"--flag", "x y"}, [] {});
    EXPECT_EQ(impl.args(), (std::vector<std::string>{"--flag", "x y"}));
}

TEST(LuauEngineImpl, DataPathIsAppPath) {
    LuauEngineImpl impl({}, [] {});
    EXPECT_EQ(impl.dataPath(), os::appPath.generic_string());
}

TEST(LuauEngineImpl, ThemeIsOneOfTheKnownValues) {
    using luau::object::Theme;
    LuauEngineImpl impl({}, [] {});
    Theme t = impl.theme();
    EXPECT_TRUE(t == Theme::Light || t == Theme::Dark || t == Theme::Unknown)
        << static_cast<int>(t);
}

TEST(LuauEngineImpl, ClipboardGoesThroughTheInjectedAccessors) {
    std::string stored;
    LuauEngineImpl impl({}, [] {});
    impl.readClipboard = [&] { return stored; };
    impl.writeClipboard = [&](const std::string& t) { stored = t; };

    impl.setClipboard("한글 clipboard 1");
    EXPECT_EQ(stored, "한글 clipboard 1");
    EXPECT_EQ(impl.clipboard(), "한글 clipboard 1");
}

TEST(LuauEngineImpl, ClipboardWriteFailureReachesTheCaller) {
    LuauEngineImpl impl({}, [] {});
    impl.writeClipboard = [](const std::string&) {
        throw std::runtime_error("denied");
    };
    EXPECT_THROW(impl.setClipboard("x"), std::runtime_error);
}

TEST(LuauEngineImpl, DisplaysReportPositiveSizesWhenVideoIsAvailable) {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        GTEST_SKIP() << "비디오를 쓸 수 없음";

    LuauEngineImpl impl({}, [] {});
    for (const auto& d : impl.displays()) {
        EXPECT_GT(d.width, 0);
        EXPECT_GT(d.height, 0);
        EXPECT_GT(d.scale, 0.0f);
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

TEST(LuauEngineImpl, BreakpointIsNoOpUntilTheGateInstallsAHook) {
    LuauEngineImpl impl({}, [] {});
    impl.breakpoint();

    int hits = 0;
    impl.onBreakpoint = [&] { hits++; };
    impl.breakpoint();
    EXPECT_EQ(hits, 1);
}
