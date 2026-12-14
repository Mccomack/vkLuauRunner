#include <gtest/gtest.h>
import std;
import profilerPause;

using namespace std::chrono_literals;
using profiler::Pause;
using profiler::PauseReason;
using profiler::WindowFrame;

namespace {
    const Pause::Clock::time_point t0{};
}

TEST(ProfilerPause, RunsUntilPausedAndReportsPausedTimeOnResume) {
    Pause p;
    EXPECT_TRUE(p.running());
    EXPECT_EQ(p.resume(t0), Pause::Clock::duration::zero());

    p.pause(PauseReason::User, t0 + 1s);
    EXPECT_TRUE(p.paused());
    EXPECT_FALSE(p.running());
    EXPECT_EQ(p.reason(), PauseReason::User);

    p.pause(PauseReason::User, t0 + 2s);
    EXPECT_EQ(p.resume(t0 + 4s), 3s);
    EXPECT_TRUE(p.running());
    EXPECT_EQ(p.reason(), PauseReason::None);
}

TEST(ProfilerPause, StepRunsOneTickAndShiftsOnlyThePausedGap) {
    Pause p;
    p.requestStep();
    EXPECT_FALSE(p.beginTick(t0));

    p.pause(PauseReason::User, t0);
    EXPECT_FALSE(p.beginTick(t0 + 1s));

    p.requestStep();
    EXPECT_TRUE(p.stepPending());
    auto shift = p.beginTick(t0 + 2s);
    ASSERT_TRUE(shift);
    EXPECT_EQ(*shift, 2s);
    EXPECT_TRUE(p.running());
    EXPECT_TRUE(p.stepping());
    EXPECT_TRUE(p.paused());

    EXPECT_FALSE(p.endTick(t0 + 2s + 10ms));
    EXPECT_FALSE(p.running());
    EXPECT_FALSE(p.beginTick(t0 + 3s));

    p.requestStep();
    EXPECT_EQ(p.beginTick(t0 + 5s), 3s - 10ms);
    p.endTick(t0 + 5s);
    EXPECT_EQ(p.resume(t0 + 6s), 1s);
}

TEST(ProfilerPause, ResumeCancelsPendingAndRunningStep) {
    Pause p;
    p.pause(PauseReason::User, t0);
    p.requestStep();
    p.resume(t0 + 1s);
    EXPECT_FALSE(p.stepPending());
    EXPECT_FALSE(p.beginTick(t0 + 2s));

    p.pause(PauseReason::User, t0 + 3s);
    p.requestStep();
    ASSERT_TRUE(p.beginTick(t0 + 4s));
    p.resume(t0 + 5s);
    EXPECT_FALSE(p.stepping());
    p.endTick(t0 + 6s);
    EXPECT_FALSE(p.paused());
}

TEST(ProfilerPause, BreakpointAppliesOnlyAtFrameBoundary) {
    Pause p;
    p.requestBreak();
    EXPECT_FALSE(p.paused());
    EXPECT_TRUE(p.running());

    EXPECT_TRUE(p.endTick(t0 + 1s));
    EXPECT_EQ(p.reason(), PauseReason::Breakpoint);
    EXPECT_FALSE(p.endTick(t0 + 2s));
    EXPECT_EQ(p.resume(t0 + 3s), 2s);
}

TEST(ProfilerPause, BreakpointIgnoredWhilePausedButHitDuringStep) {
    Pause p;
    p.pause(PauseReason::User, t0);
    p.requestBreak();
    EXPECT_FALSE(p.endTick(t0 + 1s));
    EXPECT_EQ(p.reason(), PauseReason::User);

    p.requestStep();
    p.beginTick(t0 + 2s);
    p.requestBreak();
    EXPECT_TRUE(p.endTick(t0 + 3s));
    EXPECT_EQ(p.reason(), PauseReason::Breakpoint);
    EXPECT_FALSE(p.running());
}

TEST(ProfilerPause, ResumeDropsQueuedBreakpoint) {
    Pause p;
    p.requestBreak();
    p.pause(PauseReason::User, t0);
    p.resume(t0 + 1s);
    EXPECT_FALSE(p.endTick(t0 + 2s));
    EXPECT_FALSE(p.paused());
}

TEST(ProfilerPause, ContinuousInputIsCappedOnlyWhilePaused) {
    Pause p;
    for (std::size_t i = 0; i < Pause::kContinuousInputLimit * 2; i++)
        ASSERT_TRUE(p.admitContinuousInput());

    p.pause(PauseReason::User, t0);
    std::size_t admitted = 0;
    for (std::size_t i = 0; i < Pause::kContinuousInputLimit * 2; i++)
        admitted += p.admitContinuousInput();
    EXPECT_EQ(admitted, Pause::kContinuousInputLimit);

    p.requestStep();
    p.beginTick(t0 + 1s);
    EXPECT_TRUE(p.admitContinuousInput());
    p.endTick(t0 + 1s);
    EXPECT_TRUE(p.admitContinuousInput());

    p.resume(t0 + 2s);
    p.pause(PauseReason::User, t0 + 3s);
    EXPECT_TRUE(p.admitContinuousInput());
}

TEST(ProfilerPause, PausedWindowsDrawOnScheduleWithoutLua) {
    Pause p;
    EXPECT_EQ(p.windowFrame(true), WindowFrame::DrawWithLua);
    EXPECT_EQ(p.windowFrame(false), WindowFrame::Skip);

    p.pause(PauseReason::User, t0);
    EXPECT_EQ(p.windowFrame(true), WindowFrame::Draw);
    EXPECT_EQ(p.windowFrame(false), WindowFrame::Skip);

    p.requestStep();
    EXPECT_EQ(p.windowFrame(true), WindowFrame::Draw);
    p.beginTick(t0 + 1s);
    EXPECT_EQ(p.windowFrame(false), WindowFrame::DrawWithLua);
    EXPECT_EQ(p.windowFrame(true), WindowFrame::DrawWithLua);
    p.endTick(t0 + 1s);
    EXPECT_EQ(p.windowFrame(true), WindowFrame::Draw);
    EXPECT_EQ(p.windowFrame(false), WindowFrame::Skip);

    p.resume(t0 + 2s);
    EXPECT_EQ(p.windowFrame(true), WindowFrame::DrawWithLua);
}

TEST(ProfilerPause, BreakpointStopsLuaButKeepsDrawing) {
    Pause p;
    p.requestBreak();
    p.endTick(t0);
    EXPECT_FALSE(p.running());
    EXPECT_EQ(p.windowFrame(true), WindowFrame::Draw);
}
