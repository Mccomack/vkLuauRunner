#include <gtest/gtest.h>
#include <glm/glm.hpp>
import std;
import vulkan;
import graphic;

using graphic::text::Batch;
using graphic::text::BatchList;
using graphic::text::GlyphAtlas;
using graphic::text::TextVertex;
using graphic::text::toScissor;

TEST(DrawBatch, NoStateChangesIsOneFullBatch) {
    BatchList list;
    EXPECT_EQ(list.finish(5), (std::vector<Batch>{{0, 5, std::nullopt, 0}}));
    EXPECT_TRUE(list.finish(0).empty());
}

TEST(DrawBatch, ClipSplitsBatches) {
    BatchList list;
    glm::vec4 clip(1, 2, 3, 4);
    list.setClip(2, clip);
    list.setClip(5, std::nullopt);
    EXPECT_EQ(
        list.finish(7),
        (std::vector<Batch>{
            {0, 2, std::nullopt, 0}, {2, 3, clip, 0}, {5, 2, std::nullopt, 0}
        })
    );
}

TEST(DrawBatch, SameStateDoesNotSplit) {
    BatchList list;
    glm::vec4 clip(1, 2, 3, 4);
    list.setClip(1, clip);
    list.setClip(3, clip);
    list.setImage(4, 0);
    EXPECT_EQ(
        list.finish(6),
        (std::vector<Batch>{{0, 1, std::nullopt, 0}, {1, 5, clip, 0}})
    );
}

TEST(DrawBatch, ChangeAtSameQuadReplacesPrevious) {
    BatchList list;
    list.setImage(0, 3);
    list.setImage(0, 0);
    list.setClip(0, glm::vec4(0, 0, 1, 1));
    list.setClip(0, std::nullopt);
    EXPECT_EQ(list.finish(4), (std::vector<Batch>{{0, 4, std::nullopt, 0}}));
}

TEST(DrawBatch, ImageKeepsClipAndEmptyBatchesAreDropped) {
    BatchList list;
    glm::vec4 clip(0, 0, 10, 10);
    list.setClip(0, clip);
    list.setImage(1, 2);
    list.setImage(2, 0);
    list.setImage(2, 5);
    list.setImage(3, 0);
    EXPECT_EQ(
        list.finish(3),
        (std::vector<Batch>{{0, 1, clip, 0}, {1, 1, clip, 2}, {2, 1, clip, 5}})
    );
}

TEST(DrawBatch, MarksPastQuadLimitAreClamped) {
    BatchList list;
    list.setImage(10, 1);
    EXPECT_EQ(list.finish(4), (std::vector<Batch>{{0, 4, std::nullopt, 0}}));
}

TEST(DrawBatch, ClearForgetsState) {
    BatchList list;
    list.setImage(0, 1);
    list.clear();
    EXPECT_EQ(list.finish(2), (std::vector<Batch>{{0, 2, std::nullopt, 0}}));
}

TEST(DrawScissor, NoClipIsWholeExtent) {
    vk::Rect2D r = toScissor(std::nullopt, {800, 600});
    EXPECT_EQ(r.offset.x, 0);
    EXPECT_EQ(r.offset.y, 0);
    EXPECT_EQ(r.extent.width, 800u);
    EXPECT_EQ(r.extent.height, 600u);
}

TEST(DrawScissor, RoundsAndClampsToExtent) {
    vk::Rect2D r = toScissor(glm::vec4(10.4f, -5, 900, 20.6f), {800, 600});
    EXPECT_EQ(r.offset.x, 10);
    EXPECT_EQ(r.offset.y, 0);
    EXPECT_EQ(r.extent.width, 790u);
    EXPECT_EQ(r.extent.height, 16u);
}

TEST(DrawScissor, OutsideOrNanIsEmpty) {
    vk::Rect2D r = toScissor(glm::vec4(900, 10, 50, 50), {800, 600});
    EXPECT_EQ(r.offset.x, 800);
    EXPECT_EQ(r.extent.width, 0u);
    float nan = std::numeric_limits<float>::quiet_NaN();
    r = toScissor(glm::vec4(nan, nan, nan, nan), {800, 600});
    EXPECT_EQ(r.offset.x, 0);
    EXPECT_EQ(r.extent.width, 0u);
    EXPECT_EQ(r.extent.height, 0u);
}

TEST(TextStroke, StrokePadsQuadByWidthPlusOne) {
    std::vector<TextVertex> v;
    glm::vec4 strokeColor(1, 0, 0, 1);
    GlyphAtlas::layoutRoundedRect(v, {10, 20}, {30, 40}, {1, 1, 1, 1}, 0, 3, strokeColor);
    ASSERT_EQ(v.size(), 4u);
    EXPECT_EQ(v[0].pos, glm::vec2(6, 16));
    EXPECT_EQ(v[2].pos, glm::vec2(44, 64));
    EXPECT_EQ(v[0].halfSize, glm::vec2(15, 20));
    EXPECT_EQ(v[0].local, glm::vec2(-19, -24));
    for (const TextVertex& t : v) {
        EXPECT_FLOAT_EQ(t.radius, 0);
        EXPECT_FLOAT_EQ(t.strokeWidth, 3);
        EXPECT_EQ(t.strokeColor, strokeColor);
        EXPECT_EQ(t.imageUV, glm::vec2(0));
    }
}

TEST(TextStroke, StrokeKeepsCornerRadius) {
    std::vector<TextVertex> v;
    GlyphAtlas::layoutRoundedRect(v, {0, 0}, {20, 10}, {1, 1, 1, 1}, 4, 2, {0, 0, 0, 1});
    EXPECT_FLOAT_EQ(v[0].radius, 4);
    EXPECT_EQ(v[0].pos, glm::vec2(-3, -3));
}

TEST(TextStroke, NegativeOrNanStrokeIsNone) {
    for (float w : {-2.0f, std::numeric_limits<float>::quiet_NaN()}) {
        std::vector<TextVertex> v;
        GlyphAtlas::layoutRoundedRect(v, {0, 0}, {20, 10}, {1, 1, 1, 1}, 0, w, {1, 1, 1, 1});
        EXPECT_FLOAT_EQ(v[0].strokeWidth, 0);
        EXPECT_EQ(v[0].pos, glm::vec2(0, 0));
    }
}

TEST(TextImage, ImageUvSpansBoxWithoutPadding) {
    std::vector<TextVertex> v;
    GlyphAtlas::layoutImage(v, {10, 20}, {40, 20}, {1, 1, 1, 0.5f}, 0);
    ASSERT_EQ(v.size(), 4u);
    EXPECT_EQ(v[0].pos, glm::vec2(10, 20));
    EXPECT_EQ(v[0].imageUV, glm::vec2(0, 0));
    EXPECT_EQ(v[1].imageUV, glm::vec2(1, 0));
    EXPECT_EQ(v[2].imageUV, glm::vec2(1, 1));
    EXPECT_EQ(v[3].imageUV, glm::vec2(0, 1));
    EXPECT_FLOAT_EQ(v[0].radius, 0);
    EXPECT_FLOAT_EQ(v[0].color.a, 0.5f);
}

TEST(TextImage, RoundedImageExtendsUvPastEdges) {
    std::vector<TextVertex> v;
    GlyphAtlas::layoutImage(v, {0, 0}, {10, 20}, {1, 1, 1, 1}, 3);
    EXPECT_EQ(v[0].pos, glm::vec2(-1, -1));
    EXPECT_FLOAT_EQ(v[0].imageUV.x, -0.1f);
    EXPECT_FLOAT_EQ(v[0].imageUV.y, -0.05f);
    EXPECT_FLOAT_EQ(v[2].imageUV.x, 1.1f);
    EXPECT_FLOAT_EQ(v[0].radius, 3);
}

TEST(TextImage, ImagesStopAtQuadLimit) {
    std::vector<TextVertex> v;
    for (uint32_t i = 0; i < graphic::text::MAX_QUADS + 3; i++)
        GlyphAtlas::layoutImage(v, {0, 0}, {4, 4}, {1, 1, 1, 1}, 0);
    EXPECT_EQ(v.size(), graphic::text::MAX_QUADS * 4u);
}
