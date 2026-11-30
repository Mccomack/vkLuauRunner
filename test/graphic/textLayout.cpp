#include <gtest/gtest.h>
#include <glm/glm.hpp>
import std;
import graphic;

using graphic::text::GlyphAtlas;
using graphic::text::TextVertex;

namespace {
    const GlyphAtlas& atlas() {
        static const GlyphAtlas instance = [] {
            std::ifstream file(TEST_FONT_PATH, std::ios::binary);
            std::vector<unsigned char> data(
                (std::istreambuf_iterator<char>(file)),
                std::istreambuf_iterator<char>()
            );
            return GlyphAtlas(data);
        }();

        return instance;
    }

    glm::vec2 measure(std::string_view s, float size = 16.0f) {
        return atlas().measure(s, size);
    }

    std::vector<TextVertex> layout(
        std::string_view s,
        glm::vec2 pos = {0.0f, 0.0f},
        float size = 16.0f
    ) {
        std::vector<TextVertex> v;
        atlas().layout(v, s, pos, size, glm::vec4(1.0f));
        return v;
    }

    float lineHeight() {
        return measure("a").y;
    }
}

TEST(TextLayout, EmptyStringIsOneEmptyLine) {
    glm::vec2 size = measure("");

    EXPECT_EQ(size.x, 0.0f);
    EXPECT_GT(lineHeight(), 0.0f);
    EXPECT_FLOAT_EQ(size.y, lineHeight());
    EXPECT_TRUE(layout("").empty());
}

TEST(TextLayout, SingleLineWidthIsSumOfAdvances) {
    glm::vec2 size = measure("ab");

    EXPECT_GT(measure("a").x, 0.0f);
    EXPECT_FLOAT_EQ(size.x, measure("a").x + measure("b").x);
    EXPECT_FLOAT_EQ(size.y, lineHeight());
}

TEST(TextLayout, MultiLineUsesWidestLine) {
    glm::vec2 size = measure("a\nbb");

    EXPECT_FLOAT_EQ(size.x, measure("bb").x);
    EXPECT_FLOAT_EQ(size.y, 2 * lineHeight());
}

TEST(TextLayout, TrailingNewlineCountsAsLine) {
    glm::vec2 size = measure("a\n");

    EXPECT_FLOAT_EQ(size.x, measure("a").x);
    EXPECT_FLOAT_EQ(size.y, 2 * lineHeight());
}

TEST(TextLayout, MissingGlyphFallsBackToQuestionMark) {
    EXPECT_NE(measure("a").x, measure("?").x);
    EXPECT_FLOAT_EQ(measure("\xED\x95\x9C").x, measure("?").x);

    auto missing = layout("\xED\x95\x9C");
    auto question = layout("?");

    ASSERT_EQ(missing.size(), 4u);
    for (std::size_t k = 0; k < 4; k++) {
        EXPECT_EQ(missing[k].pos, question[k].pos);
        EXPECT_EQ(missing[k].uv, question[k].uv);
    }
}

TEST(TextLayout, DoublePixelSizeDoublesResult) {
    glm::vec2 small = measure("Hello\nWorld", 16.0f);
    glm::vec2 big = measure("Hello\nWorld", 32.0f);

    EXPECT_NEAR(big.x, 2 * small.x, 1e-3f);
    EXPECT_NEAR(big.y, 2 * small.y, 1e-3f);

    auto a = layout("Hi", {0.0f, 0.0f}, 16.0f);
    auto b = layout("Hi", {0.0f, 0.0f}, 32.0f);

    ASSERT_EQ(a.size(), b.size());
    for (std::size_t k = 0; k < a.size(); k++) {
        EXPECT_NEAR(b[k].pos.x, 2 * a[k].pos.x, 1e-3f);
        EXPECT_NEAR(b[k].pos.y, 2 * a[k].pos.y, 1e-3f);
    }
}

TEST(TextLayout, SpaceAdvancesWithoutQuad) {
    EXPECT_EQ(layout(" ").size(), 0u);
    EXPECT_GT(measure(" ").x, 0.0f);

    auto spaced = layout("a b");
    auto packed = layout("ab");

    ASSERT_EQ(spaced.size(), 8u);
    EXPECT_NEAR(spaced[4].pos.x - packed[4].pos.x, measure(" ").x, 1e-3f);
}

TEST(TextLayout, QuadIsFourVertices) {
    auto v = layout("a");

    ASSERT_EQ(v.size(), 4u);
    EXPECT_EQ(v[0].pos.y, v[1].pos.y);
    EXPECT_EQ(v[1].pos.x, v[2].pos.x);
    EXPECT_EQ(v[2].pos.y, v[3].pos.y);
    EXPECT_EQ(v[3].pos.x, v[0].pos.x);
    EXPECT_LT(v[0].pos.x, v[1].pos.x);
    EXPECT_LT(v[0].pos.y, v[2].pos.y);
}

TEST(TextLayout, NewlineReturnsToPosX) {
    glm::vec2 pos(10.0f, 20.0f);
    auto v = layout("ab\na", pos);

    ASSERT_EQ(v.size(), 12u);
    EXPECT_FLOAT_EQ(v[8].pos.x, v[0].pos.x);
    EXPECT_NEAR(v[8].pos.y - v[0].pos.y, lineHeight(), 1e-3f);

    auto origin = layout("a");
    EXPECT_FLOAT_EQ(v[0].pos.x - origin[0].pos.x, pos.x);
    EXPECT_FLOAT_EQ(v[0].pos.y - origin[0].pos.y, pos.y);
}

TEST(TextLayout, StopsAtMaxQuads) {
    std::string many(graphic::text::MAX_QUADS + 10, 'a');
    std::vector<TextVertex> v;

    atlas().layout(v, many, {0.0f, 0.0f}, 16.0f, glm::vec4(1.0f));
    EXPECT_EQ(v.size(), graphic::text::MAX_QUADS * 4u);

    atlas().layout(v, "a", {0.0f, 0.0f}, 16.0f, glm::vec4(1.0f));
    EXPECT_EQ(v.size(), graphic::text::MAX_QUADS * 4u);
}

TEST(TextLayout, LayoutAdvanceMatchesMeasureWidth) {
    auto marker = layout("x");
    auto after = layout("Hello, World!x");

    float advance = after[after.size() - 4].pos.x - marker[0].pos.x;
    EXPECT_NEAR(advance, measure("Hello, World!").x, 1e-3f);
}

TEST(TextLayout, InvalidUtf8IsSafe) {
    EXPECT_FLOAT_EQ(measure("\xFF").x, measure("?").x);
    EXPECT_FLOAT_EQ(measure("\xE4\xB8").x, measure("?").x);
    EXPECT_EQ(layout("\xE4\xB8\x41").size(), 8u);
    EXPECT_EQ(layout("\xF0\x9F\x98").size(), 4u);
}

TEST(TextRect, AtlasHasSolidBlockInCorner) {
    constexpr auto N = GlyphAtlas::ATLAS_SIZE;
    constexpr auto S = GlyphAtlas::SOLID_SIZE;
    const auto& px = atlas().getPixels();

    for (uint32_t y = N - S; y < N; y++)
        for (uint32_t x = N - S; x < N; x++)
            EXPECT_EQ(px[y * N + x], 255) << x << "," << y;
}

TEST(TextRect, SolidBlockDoesNotOverlapBakedGlyphs) {
    constexpr auto N = GlyphAtlas::ATLAS_SIZE;
    constexpr auto S = GlyphAtlas::SOLID_SIZE;
    const auto& px = atlas().getPixels();

    // 블록 바로 위와 왼쪽 가장자리는 글리프가 없는 빈 영역이어야 함
    for (uint32_t i = 0; i < S; i++) {
        EXPECT_EQ(px[(N - S - 1) * N + (N - S + i)], 0);
        EXPECT_EQ(px[(N - S + i) * N + (N - S - 1)], 0);
    }
}

TEST(TextRect, LayoutRectMakesOneQuadWithSolidUv) {
    std::vector<TextVertex> v;
    GlyphAtlas::layoutRect(v, {10, 20}, {30, 40}, {1, 0, 0, 1});

    ASSERT_EQ(v.size(), 4u);
    EXPECT_EQ(v[0].pos, glm::vec2(10, 20));
    EXPECT_EQ(v[1].pos, glm::vec2(40, 20));
    EXPECT_EQ(v[2].pos, glm::vec2(40, 60));
    EXPECT_EQ(v[3].pos, glm::vec2(10, 60));

    constexpr float lo =
        (GlyphAtlas::ATLAS_SIZE - GlyphAtlas::SOLID_SIZE) /
        static_cast<float>(GlyphAtlas::ATLAS_SIZE);
    for (const TextVertex& vertex : v) {
        EXPECT_EQ(vertex.uv, v[0].uv);
        EXPECT_GT(vertex.uv.x, lo);
        EXPECT_LT(vertex.uv.x, 1.0f);
        EXPECT_EQ(vertex.color, glm::vec4(1, 0, 0, 1));
    }
}

TEST(TextRect, RectsAndTextShareOneOrderedList) {
    std::vector<TextVertex> v;
    GlyphAtlas::layoutRect(v, {0, 0}, {10, 10}, {0, 0, 0, 1});
    atlas().layout(v, "A", {0, 0}, 16.0f, {1, 1, 1, 1});
    GlyphAtlas::layoutRect(v, {0, 0}, {5, 5}, {0, 1, 0, 1});

    ASSERT_EQ(v.size(), 12u);
    EXPECT_EQ(v[0].color, glm::vec4(0, 0, 0, 1));
    EXPECT_EQ(v[4].color, glm::vec4(1, 1, 1, 1));
    EXPECT_EQ(v[8].color, glm::vec4(0, 1, 0, 1));
}

TEST(TextRect, RectsStopAtQuadLimit) {
    std::vector<TextVertex> v;
    for (uint32_t i = 0; i < graphic::text::MAX_QUADS + 10; i++)
        GlyphAtlas::layoutRect(v, {0, 0}, {1, 1}, {1, 1, 1, 1});
    EXPECT_EQ(v.size(), graphic::text::MAX_QUADS * 4u);
}
