#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import profiler;
import profilerView;

using namespace std::chrono_literals;

namespace {
    struct Fixture {
        luau::State main{luau::SecurityType::eDefault};
        std::optional<luau::Environment> env;

        Fixture() {
            luau::global::registerDefaultFunctions(*main);
            luau::library::registerDefaultLibraries(*main);
            luau::sandbox(main);
            env.emplace(main);
            luau::sandbox(*env);
        }

        void run(const std::string& src, const std::string& chunk) {
            luau::run::runLuau(**env, src, chunk);
        }

        void pump() {
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + 10s;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
        }
    };

    std::vector<profiler::Span> scriptSpans() {
        profiler::Recorder& r = profiler::recorder();
        r.endFrame();
        std::optional<profiler::Frame> frame = r.selectedFrame();
        r.setEnabled(false);
        std::vector<profiler::Span> out;
        if (frame)
            for (const profiler::Span& s : frame->spans)
                if (s.script)
                    out.push_back(s);
        return out;
    }

    std::vector<profiler::Span> named(
        const std::vector<profiler::Span>& spans,
        std::string_view name
    ) {
        std::vector<profiler::Span> out;
        for (const profiler::Span& s : spans)
            if (s.name == name)
                out.push_back(s);
        return out;
    }

    constexpr const char* kAlpha =
        "local function ticker()\n"
        "    task.wait()\n"
        "    task.wait()\n"
        "end\n"
        "local function boom() error('boom') end\n"
        "task.spawn(ticker)\n"
        "task.delay(0, boom)\n";

    constexpr const char* kBeta =
        "local function other() end\n"
        "task.spawn(other)\n";
}

TEST(ScriptProfile, OneSpanPerResumeSliceWithNesting) {
    Fixture f;
    profiler::recorder().setEnabled(true);
    f.run(kAlpha, "@scripts/alpha.luau");
    f.pump();
    std::vector<profiler::Span> spans = scriptSpans();

    auto top = named(spans, "scripts/alpha.luau:1");
    auto ticker = named(spans, "scripts/alpha.luau:1 ticker");
    auto boom = named(spans, "scripts/alpha.luau:5 boom");
    ASSERT_EQ(top.size(), 1u);
    ASSERT_EQ(ticker.size(), 3u);
    ASSERT_EQ(boom.size(), 1u);

    auto first = std::ranges::min_element(
        ticker, {}, &profiler::Span::startNs
    );
    EXPECT_EQ(first->depth, top[0].depth + 1);
    EXPECT_GE(first->startNs, top[0].startNs);
    EXPECT_LE(first->endNs, top[0].endNs);
    for (const profiler::Span& s : ticker)
        if (&s != &*first) {
            EXPECT_EQ(s.depth, top[0].depth);
            EXPECT_GE(s.startNs, top[0].endNs);
        }
    for (const profiler::Span& s : spans)
        EXPECT_LE(s.startNs, s.endNs);
}

TEST(ScriptProfile, ErroringTaskStillClosesItsSpan) {
    Fixture f;
    profiler::recorder().setEnabled(true);
    testing::internal::CaptureStderr();
    testing::internal::CaptureStdout();
    f.run("local function boom() error('boom') end\ntask.delay(0, boom)",
          "@scripts/err.luau");
    f.pump();
    testing::internal::GetCapturedStdout();
    testing::internal::GetCapturedStderr();
    std::vector<profiler::Span> spans = scriptSpans();

    auto boom = named(spans, "scripts/err.luau:1 boom");
    ASSERT_EQ(boom.size(), 1u);
    EXPECT_GT(boom[0].endNs, 0);
    EXPECT_GE(boom[0].endNs, boom[0].startNs);

    // 이후 구간이 깊이 누수 없이 0에서 시작
    profiler::recorder().setEnabled(true);
    f.run("local function later() end\ntask.spawn(later)", "@scripts/err.luau");
    spans = scriptSpans();
    auto later = named(spans, "scripts/err.luau:1 later");
    auto top = named(spans, "scripts/err.luau:1");
    ASSERT_EQ(later.size(), 1u);
    ASSERT_EQ(top.size(), 1u);
    EXPECT_EQ(top[0].depth, 0);
}

TEST(ScriptProfile, DistinctScriptsGetDistinctNames) {
    Fixture f;
    profiler::recorder().setEnabled(true);
    f.run(kAlpha, "@scripts/alpha.luau");
    f.run(kBeta, "@other/beta.luau");
    f.pump();
    std::vector<profiler::Span> spans = scriptSpans();

    EXPECT_EQ(named(spans, "other/beta.luau:1").size(), 1u);
    EXPECT_EQ(named(spans, "other/beta.luau:1 other").size(), 1u);
    EXPECT_EQ(named(spans, "scripts/alpha.luau:1 ticker").size(), 3u);
}

TEST(ScriptProfile, LongPathKeepsLastTwoComponents) {
    Fixture f;
    profiler::recorder().setEnabled(true);
    f.run("local function go() end\ntask.spawn(go)", "@a/b/c/deep.luau");
    std::vector<profiler::Span> spans = scriptSpans();
    EXPECT_EQ(named(spans, "c/deep.luau:1 go").size(), 1u);
}

TEST(ScriptProfile, NothingRecordedWhileDisabled) {
    Fixture f;
    profiler::recorder().setEnabled(false);
    EXPECT_FALSE(profiler::recording());
    f.run(kAlpha, "@scripts/off.luau");
    f.pump();

    profiler::recorder().setEnabled(true);
    std::vector<profiler::Span> spans = scriptSpans();
    EXPECT_TRUE(spans.empty());
}

TEST(ScriptProfile, ScriptHueIsStablePerChunk) {
    EXPECT_EQ(
        profiler::view::scriptHue("a/b.luau:3 x"),
        profiler::view::scriptHue("a/b.luau:9 y")
    );
    EXPECT_NE(
        profiler::view::scriptHue("a/b.luau"),
        profiler::view::scriptHue("a/c.luau")
    );
}
