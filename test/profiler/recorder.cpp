#include <gtest/gtest.h>
import std;
import profiler;

using profiler::Frame;
using profiler::Recorder;
using profiler::Span;
using profiler::Track;

namespace {
    Span cpu(std::string_view name, std::int64_t start, std::int64_t end,
             std::uint16_t depth = 0) {
        return {name, start, end, depth, Track::Cpu};
    }

    Span gpu(std::string_view name, std::int64_t start, std::int64_t end,
             std::uint16_t depth = 0) {
        return {name, start, end, depth, Track::Gpu};
    }

    std::vector<std::uint64_t> numbers(const Recorder& r) {
        std::vector<std::uint64_t> out;
        for (const auto& s : r.summaries())
            out.push_back(s.number);
        return out;
    }
}

TEST(ProfilerRecorder, DisabledRecordsNothing) {
    Recorder r(4);
    r.record(cpu("a", 0, 10));
    r.endFrame(10);
    EXPECT_TRUE(r.summaries().empty());
    EXPECT_FALSE(r.selectedFrame());
}

TEST(ProfilerRecorder, FramesGetConsecutiveNumbersAndSpans) {
    Recorder r(4);
    r.setEnabled(true, 0);
    std::uint64_t first = r.currentFrame();
    r.record(cpu("a", 0, 2'000'000));
    r.record(cpu("b", 1'000'000, 1'500'000, 1));
    r.endFrame(4'000'000);
    r.endFrame(5'000'000);

    auto s = r.summaries();
    ASSERT_EQ(s.size(), 2u);
    EXPECT_EQ(s[0].number, first);
    EXPECT_EQ(s[1].number, first + 1);
    EXPECT_DOUBLE_EQ(s[0].wallMs, 4.0);
    EXPECT_DOUBLE_EQ(s[0].cpuMs, 2.0);
    EXPECT_FALSE(s[0].gpuMs);
    EXPECT_EQ(r.currentStartNs(), 5'000'000);
}

TEST(ProfilerRecorder, RingKeepsNewestFrames) {
    Recorder r(3);
    r.setEnabled(true, 0);
    std::uint64_t first = r.currentFrame();
    for (int i = 1; i <= 5; i++)
        r.endFrame(i);
    EXPECT_EQ(
        numbers(r),
        (std::vector<std::uint64_t>{first + 2, first + 3, first + 4})
    );
}

TEST(ProfilerRecorder, ReenableClearsHistory) {
    Recorder r(4);
    r.setEnabled(true, 0);
    r.endFrame(1);
    r.setEnabled(false);
    r.setEnabled(true, 2);
    EXPECT_TRUE(r.summaries().empty());
}

TEST(ProfilerRecorder, LateGpuSpansFillCommittedFrame) {
    Recorder r(4);
    r.setEnabled(true, 0);
    std::uint64_t frame = r.currentFrame();
    r.endFrame(10);
    r.endFrame(20);

    Span spans[] = {gpu("GPU", 0, 3'000'000), gpu("UI", 0, 1'000'000, 1)};
    r.addGpu(frame, spans);

    auto s = r.summaries();
    ASSERT_TRUE(s[0].gpuMs);
    EXPECT_DOUBLE_EQ(*s[0].gpuMs, 3.0);
    EXPECT_FALSE(s[1].gpuMs);
}

TEST(ProfilerRecorder, GpuForCurrentAndEvictedFrames) {
    Recorder r(1);
    r.setEnabled(true, 0);
    std::uint64_t old = r.currentFrame();
    r.endFrame(1);
    r.endFrame(2);

    Span one[] = {gpu("GPU", 0, 1'000'000)};
    r.addGpu(old, one);
    r.addGpu(r.currentFrame(), one);
    r.endFrame(3);

    auto s = r.summaries();
    ASSERT_EQ(s.size(), 1u);
    ASSERT_TRUE(s[0].gpuMs);
    EXPECT_DOUBLE_EQ(*s[0].gpuMs, 1.0);
}

TEST(ProfilerRecorder, PauseFreezesViewWhileRecordingContinues) {
    Recorder r(8);
    r.setEnabled(true, 0);
    r.endFrame(1);
    r.endFrame(2);
    r.setPaused(true);
    auto frozen = numbers(r);

    r.endFrame(3);
    r.endFrame(4);
    EXPECT_EQ(numbers(r), frozen);

    r.setPaused(false);
    EXPECT_EQ(numbers(r).size(), frozen.size() + 2);
}

TEST(ProfilerRecorder, PausedSnapshotReceivesLateGpu) {
    Recorder r(8);
    r.setEnabled(true, 0);
    std::uint64_t frame = r.currentFrame();
    r.endFrame(1);
    r.setPaused(true);

    Span one[] = {gpu("GPU", 0, 2'000'000)};
    r.addGpu(frame, one);
    ASSERT_TRUE(r.summaries()[0].gpuMs);
    EXPECT_DOUBLE_EQ(*r.summaries()[0].gpuMs, 2.0);
}

TEST(ProfilerRecorder, LiveSelectionFollowsLatest) {
    Recorder r(8);
    r.setEnabled(true, 0);
    r.endFrame(1);
    std::uint64_t second = r.currentFrame();
    r.endFrame(2);
    ASSERT_TRUE(r.selectedFrame());
    EXPECT_EQ(r.selectedFrame()->number, second);

    r.step(-1);
    EXPECT_EQ(r.selectedFrame()->number, second);
}

TEST(ProfilerRecorder, SelectPausesAndStepsWithinSnapshot) {
    Recorder r(8);
    r.setEnabled(true, 0);
    std::uint64_t first = r.currentFrame();
    for (int i = 1; i <= 4; i++)
        r.endFrame(i);

    r.select(first + 1);
    EXPECT_TRUE(r.paused());
    EXPECT_EQ(r.selectedFrame()->number, first + 1);

    r.step(-5);
    EXPECT_EQ(r.selectedFrame()->number, first);
    r.step(2);
    EXPECT_EQ(r.selectedFrame()->number, first + 2);
    r.step(100);
    EXPECT_EQ(r.selectedFrame()->number, first + 3);

    r.select(first);
    r.endFrame(10);
    r.selectLatest();
    EXPECT_EQ(r.selectedFrame()->number, first + 3);
}

TEST(ProfilerRecorder, SelectUnknownFrameKeepsSelection) {
    Recorder r(8);
    r.setEnabled(true, 0);
    std::uint64_t first = r.currentFrame();
    r.endFrame(1);
    r.endFrame(2);

    r.select(first);
    r.select(first + 100);
    EXPECT_EQ(r.selectedFrame()->number, first);
}

TEST(ProfilerRecorder, SummaryKeepsDeepestDepthPerLane) {
    Recorder r(8);
    r.setEnabled(true, 0);
    r.record({"a", 0, 10, 0, Track::Cpu});
    r.record({"b", 0, 10, 2, Track::Cpu});
    r.record({"w", 0, 10, 1, Track::Cpu, 3});
    r.endFrame(20);
    r.record({"idle", 20, 30, 0, Track::Cpu});
    r.endFrame(40);
    Span g[] = {{"g", 0, 10, 4, Track::Gpu}};
    r.addGpu(1, g);

    auto s = r.summaries();
    ASSERT_EQ(s.size(), 2u);
    ASSERT_EQ(s[0].cpuLanes.size(), 2u);
    for (const profiler::LaneDepth& lane : s[0].cpuLanes)
        EXPECT_EQ(lane.depth, lane.thread == 0 ? 2 : 1);
    EXPECT_EQ(s[0].gpuDepth, 4);
    ASSERT_EQ(s[1].cpuLanes.size(), 1u);
    EXPECT_FALSE(s[1].gpuDepth);
}

TEST(ProfilerRecorder, PauseResumeTogglesAndClearsSelection) {
    Recorder r(8);
    r.setEnabled(true, 0);
    r.endFrame(1);
    r.togglePaused();
    EXPECT_TRUE(r.paused());
    r.togglePaused();
    EXPECT_FALSE(r.paused());
}

TEST(ProfilerScope, NestedScopesRecordDepth) {
    Recorder& r = profiler::recorder();
    r.setEnabled(true);
    {
        profiler::Scope outer("outer");
        {
            profiler::Scope inner("inner");
        }
    }
    r.endFrame();
    std::optional<Frame> f = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(f);
    ASSERT_EQ(f->spans.size(), 2u);
    EXPECT_EQ(f->spans[0].name, "inner");
    EXPECT_EQ(f->spans[0].depth, 1);
    EXPECT_EQ(f->spans[1].name, "outer");
    EXPECT_EQ(f->spans[1].depth, 0);
    EXPECT_LE(f->spans[1].startNs, f->spans[0].startNs);
    EXPECT_GE(f->spans[1].endNs, f->spans[0].endNs);
}

TEST(ProfilerScope, IgnoreAndDisabledSkipRecording) {
    Recorder& r = profiler::recorder();
    {
        profiler::Scope off("off");
    }
    r.setEnabled(true);
    {
        profiler::Ignore ignore;
        EXPECT_FALSE(profiler::recording());
        profiler::Scope hidden("hidden");
    }
    EXPECT_TRUE(profiler::recording());
    {
        profiler::Scope shown("shown");
    }
    r.endFrame();
    std::optional<Frame> f = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(f);
    ASSERT_EQ(f->spans.size(), 1u);
    EXPECT_EQ(f->spans[0].name, "shown");
    EXPECT_EQ(f->spans[0].depth, 0);
}

TEST(ProfilerRecorder, ConcurrentRecordAndRead) {
    Recorder r(16);
    r.setEnabled(true, 0);
    std::atomic<bool> stop{false};
    std::thread writer([&] {
        for (int i = 0; i < 2000; i++) {
            r.record(cpu("w", i, i + 1));
            if (i % 10 == 0)
                r.endFrame(i);
        }
        stop = true;
    });
    while (!stop) {
        auto s = r.summaries();
        EXPECT_LE(s.size(), 16u);
        (void)r.selectedFrame();
    }
    writer.join();
    EXPECT_EQ(r.summaries().size(), 16u);
}

TEST(ProfilerRecorder, LiveSelectionPrefersNewestFrameWithGpu) {
    Recorder r(8);
    r.setEnabled(true, 0);
    std::uint64_t withGpu = r.currentFrame();
    r.endFrame(1);
    r.endFrame(2);
    r.endFrame(3);
    Span one[] = {gpu("GPU", 0, 1'000'000)};
    r.addGpu(withGpu, one);
    EXPECT_EQ(r.selectedFrame()->number, withGpu);

    for (std::size_t i = 0; i < profiler::kGpuLagFrames; i++)
        r.endFrame(4 + static_cast<std::int64_t>(i));
    EXPECT_EQ(r.selectedFrame()->number, r.currentFrame() - 1);
}

TEST(ProfilerScope, OtherThreadsGetTheirOwnLane) {
    Recorder& r = profiler::recorder();
    r.setEnabled(true);
    {
        profiler::Scope main("main");
    }
    std::thread([] { profiler::Scope timer("timer"); }).join();
    r.endFrame();
    std::optional<Frame> f = r.selectedFrame();
    r.setEnabled(false);

    ASSERT_TRUE(f);
    ASSERT_EQ(f->spans.size(), 2u);
    EXPECT_EQ(f->spans[0].thread, 0);
    EXPECT_EQ(f->spans[0].depth, 0);
    EXPECT_NE(f->spans[1].thread, 0);
    EXPECT_EQ(f->spans[1].depth, 0);
}

TEST(ProfilerRecorder, RestartFrameDropsSpansAndMovesStart) {
    Recorder r(8);
    r.restartFrame(5);
    r.setEnabled(true, 0);
    r.record(cpu("paused events", 1, 2));
    r.restartFrame(10);
    EXPECT_EQ(r.currentStartNs(), 10);
    r.record(cpu("step", 11, 12));
    r.endFrame(20);

    std::optional<Frame> f = r.selectedFrame();
    ASSERT_TRUE(f);
    EXPECT_EQ(f->startNs, 10);
    ASSERT_EQ(f->spans.size(), 1u);
    EXPECT_EQ(f->spans[0].name, "step");
}

TEST(ProfilerRecorder, RefreezeAddsSteppedFrameAndSelectsIt) {
    Recorder r(8);
    r.setEnabled(true, 0);
    r.endFrame(1);
    r.endFrame(2);
    r.refreeze();
    EXPECT_FALSE(r.paused());

    r.setPaused(true);
    std::uint64_t stepped = r.currentFrame();
    r.step(-1);
    r.endFrame(3);
    EXPECT_EQ(numbers(r).size(), 2u);

    r.refreeze();
    EXPECT_TRUE(r.paused());
    EXPECT_EQ(numbers(r).size(), 3u);
    EXPECT_EQ(r.selectedFrame()->number, stepped);
    r.step(-1);
    EXPECT_EQ(r.selectedFrame()->number, stepped - 1);
}

TEST(ProfilerGate, DebugBuildAllowsByDefaultReleaseNeedsOptIn) {
    EXPECT_TRUE(profiler::allowed(true, nullptr, false));
    EXPECT_FALSE(profiler::allowed(false, nullptr, false));
    EXPECT_FALSE(profiler::allowed(false, "0", false));
    EXPECT_FALSE(profiler::allowed(false, "", false));
    EXPECT_TRUE(profiler::allowed(false, "1", false));
    EXPECT_TRUE(profiler::allowed(false, nullptr, true));
}

TEST(ProfilerRecorder, FramesReturnsClampedRangeAndSummariesCarryTimes) {
    Recorder r(4);
    r.setEnabled(true, 100);
    for (int i = 1; i <= 6; i++)
        r.endFrame(100 + 10 * i);

    auto s = r.summaries();
    ASSERT_EQ(s.size(), 4u);
    EXPECT_EQ(s[0].startNs, 120);
    EXPECT_EQ(s[0].endNs, 130);

    auto frames = r.frames(1, 5);
    ASSERT_EQ(frames.size(), 3u);
    EXPECT_EQ(frames.front().number, s[0].number);
    EXPECT_EQ(frames.back().number, 5u);
    EXPECT_TRUE(r.frames(5, 4).empty());
    EXPECT_TRUE(r.frames(50, 60).empty());
}

TEST(ProfilerRecorder, RestartFrameClosesGapLeftByPause) {
    Recorder r(8);
    r.setEnabled(true, 0);
    r.record(cpu("a", 10, 20));
    r.endFrame(100);
    r.restartFrame(500);
    auto s = r.summaries();
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].endNs, 500);
    EXPECT_EQ(s[0].startNs, 400);
}
