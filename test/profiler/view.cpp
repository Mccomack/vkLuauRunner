#include <gtest/gtest.h>
import std;
import profiler;
import profilerView;

using namespace profiler;
using namespace profiler::view;

namespace {
    Summary summary(std::uint64_t n, double cpuMs,
                    std::optional<double> gpuMs = std::nullopt) {
        return {.number = n, .wallMs = 16, .cpuMs = cpuMs, .gpuMs = gpuMs};
    }
}

TEST(ProfilerView, LayoutStacksSectionsInsidePadding) {
    Metrics m = metrics(1);
    Layout l = layout(800, 600, m);
    EXPECT_EQ(l.status, (Rect{8, 8, 784, 44}));
    EXPECT_FLOAT_EQ(l.graph.y, l.status.bottom() + m.padding);
    EXPECT_FLOAT_EQ(l.graph.h, m.graphHeight);
    EXPECT_FLOAT_EQ(l.timeline.y, l.graph.bottom() + m.padding);
    EXPECT_FLOAT_EQ(l.timeline.bottom(), 600 - m.padding);
}

TEST(ProfilerView, LayoutNeverGoesNegativeInTinyWindow) {
    Layout l = layout(4, 10, metrics(2));
    EXPECT_GE(l.status.w, 0);
    EXPECT_GE(l.graph.h, 0);
    EXPECT_GE(l.timeline.h, 0);
}

TEST(ProfilerView, GraphRightAlignsNewestAndMarksSelection) {
    std::vector<Summary> frames;
    for (std::uint64_t i = 1; i <= 50; i++)
        frames.push_back(summary(i, 5, 2.0));

    Graph g = graph({0, 0, 100, 100}, frames, 49, 10);
    ASSERT_EQ(g.bars.size(), 10u);
    EXPECT_EQ(g.bars.front().frame, 41u);
    EXPECT_EQ(g.bars.back().frame, 50u);
    EXPECT_FLOAT_EQ(g.bars.back().slot.right(), 100);
    EXPECT_TRUE(g.bars[8].selected);
    EXPECT_FALSE(g.bars[9].selected);
}

TEST(ProfilerView, GraphScalesBarsAndBudgetLine) {
    std::vector<Summary> frames{summary(1, kBudgetMs), summary(2, 0)};
    Graph g = graph({0, 0, 100, 100}, frames, std::nullopt, 10);

    EXPECT_DOUBLE_EQ(g.msPerRowHeight, 2 * kBudgetMs);
    EXPECT_NEAR(g.bars[0].cpu.h, g.cpuRow.h / 2, 1e-3);
    EXPECT_NEAR(g.cpuBudgetY, g.cpuRow.bottom() - g.cpuRow.h / 2, 1e-3);
    EXPECT_FALSE(g.bars[0].gpu);
    EXPECT_GE(g.gpuRow.y, g.cpuRow.bottom());
}

TEST(ProfilerView, GraphClampsSpikes) {
    std::vector<Summary> frames{summary(1, 1000)};
    Graph g = graph({0, 0, 100, 100}, frames, std::nullopt, 10);
    EXPECT_DOUBLE_EQ(g.msPerRowHeight, 100.0);
    EXPECT_FLOAT_EQ(g.bars[0].cpu.h, g.cpuRow.h);
}

TEST(ProfilerView, FrameAtHitsSlotIncludingEmptySpaceAbove) {
    std::vector<Summary> frames{summary(7, 1), summary(8, 1)};
    Graph g = graph({0, 0, 100, 100}, frames, std::nullopt, 10);

    EXPECT_EQ(frameAt(g, 95, 1), 8u);
    EXPECT_EQ(frameAt(g, 85, 99), 7u);
    EXPECT_FALSE(frameAt(g, 10, 50));
    EXPECT_FALSE(frameAt(g, 95, 150));
}

namespace {
    constexpr Rect kArea{0, 0, 200, 400};

    Frame frameAt0(std::uint64_t n, std::int64_t start, std::int64_t end,
                   std::vector<Span> spans = {}) {
        return {.number = n, .startNs = start, .endNs = end, .spans = std::move(spans)};
    }

    Summary summaryOf(const Frame& f) {
        return {.number = f.number, .startNs = f.startNs, .endNs = f.endNs};
    }

    std::vector<Summary> summariesOf(std::span<const Frame> frames) {
        std::vector<Summary> out;
        for (const Frame& f : frames)
            out.push_back(summaryOf(f));
        return out;
    }

    // n개의 이어진 프레임. 번호는 1부터
    std::vector<Summary> contiguous(std::size_t n, std::int64_t length) {
        std::vector<Summary> out;
        for (std::size_t i = 0; i < n; i++)
            out.push_back({
                .number = i + 1,
                .startNs = static_cast<std::int64_t>(i) * length,
                .endNs = static_cast<std::int64_t>(i + 1) * length,
            });
        return out;
    }
}

TEST(ProfilerView, TimelineMapsTimeAndDepthToRows) {
    std::vector<Frame> f{frameAt0(1, 0, 1000, {
        {"a", 0, 500, 0, Track::Cpu},
        {"b", 250, 500, 1, Track::Cpu},
        {"g", 500, 1000, 0, Track::Gpu},
    })};
    Timeline t = timeline(kArea, f, {0, 1000}, 20);

    ASSERT_EQ(t.blocks.size(), 3u);
    EXPECT_FLOAT_EQ(t.mainCpuHeader.y, 20);
    EXPECT_EQ(t.blocks[0].rect, (Rect{0, 40, 100, 19}));
    EXPECT_EQ(t.blocks[1].rect, (Rect{50, 60, 50, 19}));
    EXPECT_FLOAT_EQ(t.gpuHeader.y, 40 + 2 * 20 + 10);
    EXPECT_EQ(t.blocks[2].rect, (Rect{100, t.gpuHeader.bottom(), 100, 19}));
}

TEST(ProfilerView, TimelineKeepsTinySpansVisibleAndMergesCrowdedOnes) {
    std::vector<Frame> f{frameAt0(1, 0, 1'000'000, {
        {"tiny", 10, 11, 0, Track::Cpu},
        {"next", 20, 21, 0, Track::Cpu},
        {"far", 500'000, 500'001, 0, Track::Cpu},
    })};
    Timeline t = timeline({0, 0, 100, 400}, f, {0, 1'000'000}, 20);
    ASSERT_EQ(t.blocks.size(), 2u);
    EXPECT_GE(t.blocks[0].rect.w, 1);
    EXPECT_EQ(t.blocks[1].span, 2u);
}

TEST(ProfilerView, CpuAndGpuShareTheAbsoluteAxisAcrossFrames) {
    std::vector<Frame> f{
        frameAt0(1, 0, 1000, {
            {"c1", 100, 300, 0, Track::Cpu},
            {"g1", 100, 400, 0, Track::Gpu},
        }),
        frameAt0(2, 1000, 2000, {
            {"c2", 1100, 1300, 2, Track::Cpu},
            {"g2", 1100, 1400, 1, Track::Gpu},
        }),
    };
    Timeline t = timeline(kArea, f, {0, 2000}, 20);

    ASSERT_EQ(t.blocks.size(), 4u);
    EXPECT_FLOAT_EQ(t.blocks[0].rect.x, t.blocks[1].rect.x);
    EXPECT_FLOAT_EQ(t.blocks[2].rect.x, t.blocks[3].rect.x);
    EXPECT_FLOAT_EQ(t.blocks[2].rect.x, 110);
    // 각 프레임이 자기 깊이를 유지
    EXPECT_FLOAT_EQ(t.blocks[2].rect.y, t.mainCpuHeader.bottom() + 2 * 20);
    EXPECT_FLOAT_EQ(t.blocks[3].rect.y, t.gpuHeader.bottom() + 20);
    EXPECT_EQ(t.blocks[2].frame, 1u);
    EXPECT_EQ(t.blocks[2].span, 0u);
}

TEST(ProfilerView, TimelineSkipsSpansOutsideView) {
    std::vector<Frame> f{
        frameAt0(1, 0, 1000, {{"a", 0, 400, 0, Track::Cpu}}),
        frameAt0(2, 1000, 2000, {{"b", 1000, 1500, 0, Track::Cpu}}),
    };
    Timeline t = timeline(kArea, f, {900, 1100}, 20);
    ASSERT_EQ(t.blocks.size(), 1u);
    EXPECT_EQ(t.blocks[0].frame, 1u);
    EXPECT_FLOAT_EQ(t.blocks[0].rect.x, 100);
    EXPECT_FLOAT_EQ(t.blocks[0].rect.right(), 200);
}

TEST(ProfilerView, DividersListOnlyVisibleBoundaries) {
    std::vector<Frame> f;
    for (std::uint64_t i = 0; i < 10; i++)
        f.push_back(frameAt0(i + 1, static_cast<std::int64_t>(i) * 100,
                             static_cast<std::int64_t>(i + 1) * 100));
    // 보이는 구간 [250, 650): 경계 300, 400, 500, 600
    Timeline t = timeline(kArea, f, {250, 650}, 20);
    ASSERT_EQ(t.dividers.size(), 4u);
    EXPECT_EQ(t.dividers[0].frame, 4u);
    EXPECT_FLOAT_EQ(t.dividers[0].x, 25);
    EXPECT_EQ(t.dividers[3].frame, 7u);
    // 가장자리에 걸친 프레임도 번호표 구간은 있음
    ASSERT_EQ(t.segments.size(), 5u);
    EXPECT_EQ(t.segments.front().frame, 3u);
    EXPECT_FLOAT_EQ(t.segments.front().rect.x, 0);
    EXPECT_FLOAT_EQ(t.segments.back().rect.right(), 200);
}

TEST(ProfilerView, DividersCloserThanTwoPixelsAreSkipped) {
    std::vector<Frame> f;
    for (std::uint64_t i = 0; i < 100; i++)
        f.push_back(frameAt0(i + 1, static_cast<std::int64_t>(i) * 10,
                             static_cast<std::int64_t>(i + 1) * 10));
    // 200px에 100프레임: 프레임당 2px
    Timeline wide = timeline(kArea, f, {0, 1000}, 20);
    EXPECT_EQ(wide.dividers.size(), 100u);
    // 100px로 줄이면 프레임당 1px
    Timeline narrow = timeline({0, 0, 100, 400}, f, {0, 1000}, 20);
    EXPECT_EQ(narrow.dividers.size(), 50u);
    for (std::size_t i = 1; i < narrow.dividers.size(); i++)
        EXPECT_GE(
            narrow.dividers[i].x - narrow.dividers[i - 1].x,
            kMinDividerGap - 1e-3f
        );
}

TEST(ProfilerView, SelectedBandCoversOnlyTheVisiblePartOfThatFrame) {
    std::vector<Frame> f{frameAt0(1, 0, 100), frameAt0(2, 100, 200)};
    Timeline t = timeline(kArea, f, {50, 150}, 20, 2);
    ASSERT_TRUE(t.selectedBand);
    EXPECT_FLOAT_EQ(t.selectedBand->x, 100);
    EXPECT_FLOAT_EQ(t.selectedBand->right(), 200);
    EXPECT_FALSE(timeline(kArea, f, {50, 90}, 20, 2).selectedBand);
    EXPECT_FALSE(timeline(kArea, f, {50, 150}, 20).selectedBand);
}

TEST(ProfilerView, BlockAtFindsSpanOfTheRightFrame) {
    std::vector<Frame> f{
        frameAt0(1, 0, 1000, {{"a", 0, 500, 0, Track::Cpu}}),
        frameAt0(2, 1000, 2000, {
            {"b", 1000, 1500, 0, Track::Cpu},
            {"c", 1250, 1500, 1, Track::Cpu},
        }),
    };
    Timeline t = timeline(kArea, f, {0, 2000}, 20);
    // 프레임 1: x 0..25, 프레임 2: x 100..150
    auto a = blockAt(t, 10, 45);
    ASSERT_TRUE(a);
    EXPECT_EQ(a->frame, 0u);
    auto c = blockAt(t, 140, 65);
    ASSERT_TRUE(c);
    EXPECT_EQ(c->frame, 1u);
    EXPECT_EQ(c->span, 1u);
    EXPECT_FALSE(blockAt(t, 60, 45));
}

TEST(ProfilerView, FrameLabelAtFindsFrameUnderRuler) {
    std::vector<Frame> f{frameAt0(1, 0, 1000), frameAt0(2, 1000, 2000)};
    Timeline t = timeline(kArea, f, {0, 2000}, 20);
    auto first = frameLabelAt(t, 10, kArea.y + 5);
    ASSERT_TRUE(first);
    EXPECT_EQ(*first, 1u);
    auto second = frameLabelAt(t, 150, kArea.y + 5);
    ASSERT_TRUE(second);
    EXPECT_EQ(*second, 2u);
    EXPECT_FALSE(frameLabelAt(t, 10, kArea.y + 100));
}

TEST(ProfilerView, ToEndKeepsLengthAndFollow) {
    std::vector<Summary> frames;
    for (std::uint64_t i = 0; i < 10; i++)
        frames.push_back({.number = i + 1,
                          .startNs = static_cast<std::int64_t>(i * 1000),
                          .endNs = static_cast<std::int64_t>((i + 1) * 1000)});
    View v = toEnd({1000, 3000, false}, frames);
    EXPECT_DOUBLE_EQ(v.endNs, 10000);
    EXPECT_DOUBLE_EQ(v.length(), 2000);
    EXPECT_FALSE(v.follow);
}

TEST(ProfilerView, LabelAndFps) {
    EXPECT_EQ(label({"Draw", 0, 1'500'000}), "Draw 1.50 ms");

    std::vector<Summary> frames(10, Summary{.wallMs = 20});
    frames.push_back({.wallMs = 10});
    EXPECT_DOUBLE_EQ(fps(frames, 1), 100.0);
    EXPECT_DOUBLE_EQ(fps(std::span(frames).first(10)), 50.0);
    EXPECT_DOUBLE_EQ(fps({}), 0.0);
}

TEST(ProfilerView, TinyNonZeroBarsStayVisible) {
    std::vector<Summary> frames{summary(1, 0.001, 0.001), summary(2, 0)};
    Graph g = graph({0, 0, 100, 100}, frames, std::nullopt, 10);
    EXPECT_FLOAT_EQ(g.bars[0].cpu.h, 1);
    EXPECT_FLOAT_EQ(g.bars[0].gpu->h, 1);
    EXPECT_FLOAT_EQ(g.bars[1].cpu.h, 0);
}

TEST(ProfilerView, TimelineGivesOtherThreadsTheirOwnLanes) {
    std::vector<Frame> f{frameAt0(1, 0, 1000, {
        {"main", 0, 500, 0, Track::Cpu},
        {"timer", 0, 500, 0, Track::Cpu, 2},
        {"timer inner", 0, 250, 1, Track::Cpu, 2},
        {"g", 500, 1000, 0, Track::Gpu},
    })};
    Timeline t = timeline(kArea, f, {0, 1000}, 20);

    ASSERT_EQ(t.threads.size(), 1u);
    EXPECT_EQ(t.threads[0].thread, 2);
    EXPECT_FLOAT_EQ(t.threads[0].header.y, 40 + 20 + 10);
    float timerRow = t.threads[0].header.bottom();
    EXPECT_FLOAT_EQ(t.blocks[0].rect.y, 40);
    EXPECT_FLOAT_EQ(t.blocks[1].rect.y, timerRow);
    EXPECT_FLOAT_EQ(t.blocks[2].rect.y, timerRow + 20);
    EXPECT_FLOAT_EQ(t.gpuHeader.y, timerRow + 2 * 20 + 10);
    EXPECT_FLOAT_EQ(t.blocks[3].rect.y, t.gpuHeader.bottom());
}

namespace {
    Summary withLanes(Frame f) {
        Summary s = summaryOf(f);
        for (const Span& span : f.spans) {
            if (span.track == Track::Gpu) {
                s.gpuDepth = span.depth;
                continue;
            }
            auto it = std::ranges::find(
                s.cpuLanes, span.thread, &LaneDepth::thread
            );
            if (it == s.cpuLanes.end())
                s.cpuLanes.push_back({span.thread, span.depth});
            else
                it->depth = std::max(it->depth, span.depth);
        }
        return s;
    }

    // 프레임 1은 깊이 2와 워커 줄, 프레임 3은 얕음
    std::vector<Frame> laneFrames() {
        return {
            frameAt0(1, 0, 1000, {
                {"main", 0, 500, 0, Track::Cpu},
                {"deep", 0, 250, 2, Track::Cpu},
                {"worker", 0, 500, 0, Track::Cpu, 2},
            }),
            frameAt0(2, 1000, 2000, {{"main", 1000, 1500, 0, Track::Cpu}}),
            frameAt0(3, 2000, 3000, {{"main", 2000, 2500, 0, Track::Cpu}}),
        };
    }
}

TEST(ProfilerView, LaneLayoutIsIdenticalForDifferentVisibleRanges) {
    std::vector<Frame> all = laneFrames();
    std::vector<Summary> sums;
    for (const Frame& f : all)
        sums.push_back(withLanes(f));
    LaneDepths lanes = laneDepths(sums);

    std::span<const Frame> first(all.data(), 1);
    std::span<const Frame> last(all.data() + 2, 1);
    Timeline a = timeline(kArea, first, {0, 1000}, 20, std::nullopt, &lanes);
    Timeline b = timeline(kArea, last, {2000, 3000}, 20, std::nullopt, &lanes);

    EXPECT_EQ(a.mainCpuHeader, b.mainCpuHeader);
    ASSERT_EQ(a.threads.size(), 1u);
    ASSERT_EQ(b.threads.size(), 1u);
    EXPECT_EQ(a.threads[0].header, b.threads[0].header);
    EXPECT_EQ(a.gpuHeader, b.gpuHeader);
    EXPECT_FLOAT_EQ(a.threads[0].header.y, 20 + 20 * 3 + 10 + 20);
}

TEST(ProfilerView, WorkerLaneOutsideTheViewIsStillReserved) {
    std::vector<Frame> all = laneFrames();
    std::vector<Summary> sums;
    for (const Frame& f : all)
        sums.push_back(withLanes(f));
    LaneDepths lanes = laneDepths(sums);
    std::span<const Frame> last(all.data() + 2, 1);

    Timeline reserved = timeline(kArea, last, {2000, 3000}, 20, std::nullopt, &lanes);
    Timeline local = timeline(kArea, last, {2000, 3000}, 20);

    ASSERT_EQ(reserved.threads.size(), 1u);
    EXPECT_TRUE(local.threads.empty());
    EXPECT_GT(reserved.gpuHeader.y, local.gpuHeader.y);
    EXPECT_TRUE(reserved.blocks.size() == 1u);
}

TEST(ProfilerView, LanesWithoutSpansInTheBufferTakeNoSpace) {
    std::vector<Summary> sums{
        withLanes(frameAt0(1, 0, 1000, {{"main", 0, 500, 0, Track::Cpu}})),
        withLanes(frameAt0(2, 1000, 2000)),
    };
    LaneDepths lanes = laneDepths(sums);

    EXPECT_EQ(lanes.cpu.size(), 1u);
    EXPECT_EQ(lanes.cpu.begin()->first, 0);
    std::vector<Frame> f{frameAt0(1, 0, 1000, {{"main", 0, 500, 0, Track::Cpu}})};
    Timeline t = timeline(kArea, f, {0, 1000}, 20, std::nullopt, &lanes);
    EXPECT_TRUE(t.threads.empty());
    EXPECT_FLOAT_EQ(t.gpuHeader.y, 20 + 20 + 20 + 10);
}

TEST(ProfilerView, ExtentSpansFirstStartToLastEnd) {
    auto frames = contiguous(5, 100);
    Extent e = extentOf(frames);
    EXPECT_DOUBLE_EQ(e.startNs, 0);
    EXPECT_DOUBLE_EQ(e.endNs, 500);
    EXPECT_DOUBLE_EQ(extentOf({}).length(), 0);
}

TEST(ProfilerView, ZoomAboutKeepsAnchorTimeFixed) {
    Extent e{1e9, 1e9 + 600e6};
    View v{1e9 + 100e6, 1e9 + 300e6};
    for (double anchor : {0.0, 0.3, 0.5, 1.0}) {
        auto timeAt = [&](const View& w) {
            return w.startNs + anchor * w.length();
        };
        View a = zoomAbout(v, anchor, 4, e);
        EXPECT_DOUBLE_EQ(a.length(), 50e6);
        EXPECT_NEAR(timeAt(a), timeAt(v), 1e-3);
        EXPECT_FALSE(a.follow);
        View b = zoomAbout(a, anchor, 0.5, e);
        EXPECT_NEAR(timeAt(b), timeAt(a), 1e-3);
    }
}

TEST(ProfilerView, ZoomClampsToRecordedRangeAndMinimumLength) {
    Extent e{1000, 1000 + 16e6};
    View out = zoomAbout({2000, 4000}, 0.5, 1e-6, e);
    EXPECT_DOUBLE_EQ(out.startNs, e.startNs);
    EXPECT_DOUBLE_EQ(out.endNs, e.endNs);

    View in = zoomAbout({2000, 4e6}, 0.5, 1e9, e);
    EXPECT_DOUBLE_EQ(in.length(), kMinVisibleNs);
    EXPECT_GE(in.startNs, e.startNs);
    EXPECT_LE(in.endNs, e.endNs);

    View shortRange = zoomAbout({0, 5000}, 0.5, 1e9, {0, 5000});
    EXPECT_DOUBLE_EQ(shortRange.length(), 5000);

    View edge = zoomAbout({e.endNs - 4e6, e.endNs}, 1.0, 0.5, e);
    EXPECT_DOUBLE_EQ(edge.endNs, e.endNs);
}

TEST(ProfilerView, PanClampsInsideRecordedRange) {
    Extent e{0, 1000};
    View v{400, 600};
    EXPECT_NEAR(pan(v, 0.5, e).startNs, 500, 1e-9);
    EXPECT_FALSE(pan(v, 0.5, e).follow);
    EXPECT_NEAR(pan(v, 100, e).endNs, 1000, 1e-9);
    EXPECT_NEAR(pan(v, 100, e).length(), 200, 1e-9);
    EXPECT_DOUBLE_EQ(pan(v, -100, e).startNs, 0);
}

TEST(ProfilerView, AnchorAtClampsToArea) {
    Rect area{10, 0, 100, 50};
    EXPECT_DOUBLE_EQ(anchorAt(area, 60), 0.5);
    EXPECT_DOUBLE_EQ(anchorAt(area, 0), 0);
    EXPECT_DOUBLE_EQ(anchorAt(area, 500), 1);
}

TEST(ProfilerView, FitCoversSelectedFrameAndUpToEightBefore) {
    auto frames = contiguous(30, 1'000'000);
    View v = fit(frames, 20);
    EXPECT_DOUBLE_EQ(v.endNs, 20e6);
    EXPECT_DOUBLE_EQ(v.startNs, 12e6);
    EXPECT_TRUE(v.follow);

    View early = fit(frames, 3);
    EXPECT_DOUBLE_EQ(early.startNs, 0);
    EXPECT_DOUBLE_EQ(early.endNs, 3e6);

    EXPECT_DOUBLE_EQ(fit(frames, std::nullopt).endNs, 30e6);
    EXPECT_TRUE(fit({}, 1).empty());
}

TEST(ProfilerView, FitLimitsTheSpanForLongFrames) {
    auto frames = contiguous(30, 50'000'000);
    View v = fit(frames, 20);
    EXPECT_DOUBLE_EQ(v.endNs, 20 * 50e6);
    EXPECT_DOUBLE_EQ(v.length(), 200e6);
}

TEST(ProfilerView, LiveFollowSlidesToNewestUntilUserPansAway) {
    auto frames = contiguous(20, 1'000'000);
    View v = followFrames({}, frames, 18, true);
    EXPECT_DOUBLE_EQ(v.endNs, 20e6);
    EXPECT_TRUE(v.follow);

    auto more = contiguous(25, 1'000'000);
    v = followFrames(v, more, 23, true);
    EXPECT_DOUBLE_EQ(v.endNs, 25e6);
    EXPECT_DOUBLE_EQ(v.length(), 8e6);

    View away = pan(v, -1, extentOf(more));
    View kept = followFrames(away, contiguous(40, 1'000'000), 38, true);
    EXPECT_DOUBLE_EQ(kept.startNs, away.startNs);
    EXPECT_DOUBLE_EQ(kept.endNs, away.endNs);
    EXPECT_FALSE(kept.follow);

    View back = followFrames(fit(more, 25), more, 25, true);
    EXPECT_DOUBLE_EQ(back.endNs, 25e6);
}

TEST(ProfilerView, LiveViewClampsWhenOldFramesAreEvicted) {
    auto frames = contiguous(20, 1'000'000);
    View away = pan(fit(frames, 20), -1, extentOf(frames));
    std::vector<Summary> trimmed(frames.begin() + 10, frames.end());
    View v = followFrames(away, trimmed, 20, true);
    EXPECT_DOUBLE_EQ(v.startNs, 10e6);
    EXPECT_DOUBLE_EQ(v.length(), away.length());
}

TEST(ProfilerView, PausedViewStaysPutUntilSelectionLeavesRange) {
    auto frames = contiguous(30, 1'000'000);
    View v = fit(frames, 20);
    View same = followFrames(v, frames, 15, false);
    EXPECT_DOUBLE_EQ(same.startNs, v.startNs);
    EXPECT_DOUBLE_EQ(same.endNs, v.endNs);

    View before = followFrames(v, frames, 5, false, true);
    EXPECT_DOUBLE_EQ(before.startNs, 4e6);
    EXPECT_DOUBLE_EQ(before.length(), v.length());

    View after = followFrames(v, frames, 28, false, true);
    EXPECT_DOUBLE_EQ(after.endNs, 28e6);
    EXPECT_DOUBLE_EQ(after.length(), v.length());

    // 끝 프레임이 부분만 걸쳐도 이동 없음
    View edge = followFrames({10.5e6, 18.5e6, false}, frames, 19, false);
    EXPECT_DOUBLE_EQ(edge.startNs, 10.5e6);
}

TEST(ProfilerView, PanBeyondSelectionIsNotPulledBack) {
    auto frames = contiguous(40, 1'000'000);
    Extent e = extentOf(frames);
    View v = followFrames({}, frames, 10, false, true);
    EXPECT_GE(v.endNs, 10e6);
    v = pan(v, 3, e);
    View panned = v;
    for (int i = 0; i < 100; i++)
        v = followFrames(v, frames, 10, false, false);
    EXPECT_DOUBLE_EQ(v.startNs, panned.startNs);
    EXPECT_GT(v.startNs, 11e6);

    View earlier = pan(v, -1.5, e);
    for (int i = 0; i < 100; i++)
        earlier = followFrames(earlier, frames, 30, false, false);
    EXPECT_LT(earlier.endNs, 30e6);
}

TEST(ProfilerView, NewSelectionScrollsIntoViewOnce) {
    auto frames = contiguous(40, 1'000'000);
    Extent e = extentOf(frames);
    View v = fit(frames, 10);
    v = followFrames(v, frames, 35, false, true);
    EXPECT_DOUBLE_EQ(v.endNs, 35e6);
    View panned = pan(v, -2, e);
    View after = followFrames(panned, frames, 35, false, false);
    EXPECT_DOUBLE_EQ(after.startNs, panned.startNs);
}

TEST(ProfilerView, LiveFollowStaysOffAfterUserPan) {
    auto frames = contiguous(30, 1'000'000);
    View v = followFrames({}, frames, 30, true);
    EXPECT_TRUE(v.follow);
    v = pan(v, 2, extentOf(frames));
    EXPECT_FALSE(v.follow);
    auto more = contiguous(60, 1'000'000);
    View kept = v;
    for (int i = 0; i < 10; i++)
        kept = followFrames(kept, more, 60, true, true);
    EXPECT_DOUBLE_EQ(kept.startNs, v.startNs);
    EXPECT_FALSE(kept.follow);
}

TEST(ProfilerView, WheelPanSignPositiveMeansLaterTime) {
    Extent e{0, 1000};
    View v{400, 500, false};
    EXPECT_GT(panTicks(v, wheelPanTicks(1, 0, false), e).startNs, v.startNs);
    EXPECT_LT(panTicks(v, wheelPanTicks(-1, 0, false), e).startNs, v.startNs);
    EXPECT_LT(panTicks(v, wheelPanTicks(0, 1, true), e).startNs, v.startNs);
    EXPECT_GT(panTicks(v, wheelPanTicks(0, -1, true), e).startNs, v.startNs);
    EXPECT_EQ(wheelPanTicks(0, 1, false), 0);
}

TEST(ProfilerView, PinchFactorIsClampedAndSafe) {
    EXPECT_DOUBLE_EQ(pinchZoomFactor(1.02), 1.02);
    EXPECT_DOUBLE_EQ(pinchZoomFactor(10), kMaxPinchFactor);
    EXPECT_DOUBLE_EQ(pinchZoomFactor(0.01), kMinPinchFactor);
    EXPECT_DOUBLE_EQ(pinchZoomFactor(0), 1);
    EXPECT_DOUBLE_EQ(pinchZoomFactor(-1), 1);
    EXPECT_DOUBLE_EQ(pinchZoomFactor(std::nan("")), 1);
}

TEST(ProfilerView, PinchKeepsAnchorTimeFixed) {
    Extent e{0, 1e6};
    View v{200e3, 600e3, false};
    double anchor = 0.25;
    double timeAt = v.startNs + anchor * v.length();
    for (double scale : {1.05, 1.05, 0.9, 1.3}) {
        v = zoomAbout(v, anchor, pinchZoomFactor(scale), e);
        EXPECT_NEAR(v.startNs + anchor * v.length(), timeAt, 1e-3);
    }
    EXPECT_LT(v.length(), 400e3);
}

TEST(ProfilerView, VisibleFramesMatchBruteForceOnRandomInput) {
    std::mt19937_64 rng(12345);
    for (int round = 0; round < 200; round++) {
        std::vector<Summary> frames;
        std::int64_t t = 0;
        std::size_t n = rng() % 60;
        for (std::size_t i = 0; i < n; i++) {
            t += static_cast<std::int64_t>(rng() % 20);
            std::int64_t len = static_cast<std::int64_t>(rng() % 50);
            frames.push_back({.number = i + 1, .startNs = t, .endNs = t + len});
            t += len;
        }
        double a = static_cast<double>(rng() % 1500) - 100;
        double b = a + static_cast<double>(rng() % 400);
        std::vector<std::size_t> expected;
        for (std::size_t i = 0; i < frames.size(); i++)
            if (static_cast<double>(frames[i].endNs) > a &&
                static_cast<double>(frames[i].startNs) < b)
                expected.push_back(i);

        auto [first, last] = visibleFrames(frames, a, b);
        std::vector<std::size_t> got;
        for (std::size_t i = first; i < last; i++)
            got.push_back(i);
        EXPECT_EQ(got, expected) << "round " << round;

        auto [mf, ml] = visibleFrames(frames, a, b, 1);
        EXPECT_EQ(ml, last);
        EXPECT_EQ(mf, first > 0 ? first - 1 : 0);
    }
}

TEST(ProfilerView, RangeLabelShowsZoomOnlyWhenNarrowerThanRecording) {
    Extent e{1000, 1000 + 2'000'000};
    EXPECT_EQ(rangeLabel({e.startNs, e.endNs}, e), "2.00 ms");
    View v = zoomAbout({e.startNs, e.endNs}, 0, 4, e);
    EXPECT_EQ(rangeLabel(v, e), "0.000 to 0.500 ms of 2.00 ms  x4.0");
}

TEST(ProfilerView, PanTicksScalesWithVisibleRangeAndClamps) {
    Extent e{0, 1000};
    View v{400, 600};
    EXPECT_NEAR(panTicks(v, 1, e).startNs, 410, 1e-9);
    EXPECT_NEAR(panTicks(v, -0.5, e).startNs, 395, 1e-9);
    EXPECT_NEAR(panTicks(v, 1000, e).endNs, 1000, 1e-9);
    EXPECT_DOUBLE_EQ(panTicks(v, -1000, e).startNs, 0);
    EXPECT_FALSE(panTicks(v, 1, e).follow);
}

TEST(ProfilerView, RepeatedPinchScalesKeepAnchorFixedAndClamp) {
    Extent e{0, 100e6};
    View v{20e6, 60e6};
    double anchor = 0.25;
    double fixed = v.startNs + anchor * v.length();
    for (int i = 0; i < 5; i++) {
        v = zoomAbout(v, anchor, 1.05, e);
        EXPECT_NEAR(v.startNs + anchor * v.length(), fixed, 1e-3);
    }
    for (int i = 0; i < 400; i++)
        v = zoomAbout(v, anchor, 1.1, e);
    EXPECT_DOUBLE_EQ(v.length(), kMinVisibleNs);
    for (int i = 0; i < 400; i++)
        v = zoomAbout(v, anchor, 0.9, e);
    EXPECT_DOUBLE_EQ(v.length(), e.length());
}
