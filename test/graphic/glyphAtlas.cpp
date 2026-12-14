#include <gtest/gtest.h>
#include <glm/glm.hpp>
import std;
import vulkan;
import graphic;

using graphic::text::GlyphAtlas;
using graphic::text::GlyphBitmap;
using graphic::text::GlyphRasterizer;
using graphic::text::TextVertex;

namespace {
    class FakeRasterizer : public GlyphRasterizer {
       public:
        std::vector<char32_t> rasterized;
        std::vector<int> sizes;
        std::set<char32_t> absent;
        int bigSize = 10;

        static float advanceFor(char32_t cp) {
            return cp < 0x100 ? 20.0f : 44.0f;
        }

        float ascent() const override { return 40.0f; }
        float lineHeight() const override { return 50.0f; }

        std::optional<float> advance(char32_t cp) override {
            if (absent.contains(cp))
                return std::nullopt;
            return advanceFor(cp);
        }

        std::optional<GlyphBitmap> rasterize(char32_t cp, int size) override {
            rasterized.push_back(cp);
            sizes.push_back(size);
            if (absent.contains(cp))
                return std::nullopt;

            GlyphBitmap b;
            if (cp == U' ')
                return b;

            int s = cp < 0x100 ? 8 : bigSize;
            b.width = s;
            b.height = s;
            b.offset0 = {0.0f, -static_cast<float>(s)};
            b.offset1 = {static_cast<float>(s), 0.0f};
            b.pixels.assign(static_cast<std::size_t>(s) * s, 255);
            return b;
        }

        std::size_t count(char32_t cp) const {
            return std::ranges::count(rasterized, cp);
        }
    };

    struct Fixture {
        FakeRasterizer* fake;
        GlyphAtlas atlas;

        static std::unique_ptr<GlyphRasterizer> adopt(
            FakeRasterizer* fake,
            int bigSize
        ) {
            fake->bigSize = bigSize;
            return std::unique_ptr<GlyphRasterizer>(fake);
        }

        explicit Fixture(int bigSize = 10)
            : fake(new FakeRasterizer()), atlas(adopt(fake, bigSize)) {}

        std::vector<TextVertex> layout(std::string_view s, float size = 48) {
            std::vector<TextVertex> v;
            atlas.layout(v, s, {0.0f, 0.0f}, size, glm::vec4(1.0f));
            return v;
        }
    };
}

TEST(GlyphAtlas, BakesNothingUntilDrawn) {
    Fixture f;

    EXPECT_TRUE(f.fake->rasterized.empty());
    EXPECT_EQ(f.atlas.glyphCount(), 0u);
}

TEST(GlyphAtlas, BakesAtRoundedDrawSize) {
    Fixture f;

    f.layout("a", 15.6f);
    ASSERT_FALSE(f.fake->sizes.empty());
    for (int size : f.fake->sizes)
        EXPECT_EQ(size, 16);

    f.fake->sizes.clear();
    f.layout("a", 16.4f);
    EXPECT_TRUE(f.fake->sizes.empty());

    f.layout("a", 20.0f);
    ASSERT_FALSE(f.fake->sizes.empty());
    for (int size : f.fake->sizes)
        EXPECT_EQ(size, 20);
}

TEST(GlyphAtlas, BakeSizeIsClampedToBakePixelSize) {
    Fixture f;

    auto big = f.layout("a", 96.0f);
    ASSERT_FALSE(f.fake->sizes.empty());
    for (int size : f.fake->sizes)
        EXPECT_EQ(size, static_cast<int>(GlyphAtlas::BAKE_PIXEL_SIZE));

    ASSERT_EQ(big.size(), 4u);
    EXPECT_FLOAT_EQ(big[1].pos.x - big[0].pos.x, 16.0f);

    f.fake->sizes.clear();
    f.layout("a", 0.2f);
    ASSERT_FALSE(f.fake->sizes.empty());
    for (int size : f.fake->sizes)
        EXPECT_EQ(size, 1);

    f.fake->sizes.clear();
    f.layout("b", std::numeric_limits<float>::quiet_NaN());
    ASSERT_FALSE(f.fake->sizes.empty());
    for (int size : f.fake->sizes)
        EXPECT_EQ(size, 1);
}

TEST(GlyphAtlas, GlyphQuadsAreSnappedToWholePixels) {
    Fixture f;

    auto v = f.layout("ab", 16.0f);
    ASSERT_EQ(v.size(), 8u);

    for (const auto& vertex : v) {
        EXPECT_FLOAT_EQ(vertex.pos.x, std::round(vertex.pos.x));
        EXPECT_FLOAT_EQ(vertex.pos.y, std::round(vertex.pos.y));
    }

    std::vector<TextVertex> shifted;
    f.atlas.layout(shifted, "ab", {0.3f, 0.4f}, 16.0f, glm::vec4(1.0f));
    for (const auto& vertex : shifted)
        EXPECT_FLOAT_EQ(vertex.pos.x, std::round(vertex.pos.x));
}

TEST(GlyphAtlas, RasterizesOnFirstUseOnly) {
    Fixture f;
    f.atlas.takeDirtyRows();

    auto first = f.layout("\xED\x95\x9C\xEA\xB8\x80");
    EXPECT_EQ(first.size(), 8u);
    EXPECT_EQ(f.fake->count(U'한'), 1u);
    EXPECT_EQ(f.fake->count(U'글'), 1u);
    EXPECT_TRUE(f.atlas.takeDirtyRows().has_value());

    auto second = f.layout("\xED\x95\x9C\xEA\xB8\x80");
    EXPECT_EQ(f.fake->count(U'한'), 1u);
    EXPECT_FALSE(f.atlas.takeDirtyRows().has_value());

    ASSERT_EQ(second.size(), first.size());
    for (std::size_t k = 0; k < first.size(); k++)
        EXPECT_EQ(second[k].uv, first[k].uv);
}

TEST(GlyphAtlas, DecodesHangulAndOtherPlanes) {
    Fixture f;
    f.fake->rasterized.clear();

    // 가 ㄱ(U+1100) ㄱ(U+3131) ㆎ(U+318E) 힣 U+1F600
    f.layout(
        "\xEA\xB0\x80\xE1\x84\x80\xE3\x84\xB1\xE3\x86\x8E\xED\x9E\xA3"
        "\xF0\x9F\x98\x80"
    );

    EXPECT_EQ(
        f.fake->rasterized,
        (std::vector<char32_t>{
            U'?', 0xAC00, 0x1100, 0x3131, 0x318E, 0xD7A3, 0x1F600
        })
    );
}

TEST(GlyphAtlas, InvalidUtf8AsksForReplacementChar) {
    Fixture f;
    f.fake->rasterized.clear();

    f.layout("\xED\x95");

    EXPECT_EQ(f.fake->rasterized, (std::vector<char32_t>{U'?', 0xFFFD}));
}

TEST(GlyphAtlas, NewGlyphsDoNotOverlapEachOther) {
    Fixture f;

    auto v = f.layout("\xEA\xB0\x80\xEA\xB0\x81");
    ASSERT_EQ(v.size(), 8u);

    EXPECT_LE(v[1].uv.x, v[4].uv.x);
    EXPECT_GT(v[2].uv.x - v[0].uv.x, 0.0f);
    EXPECT_GT(v[2].uv.y - v[0].uv.y, 0.0f);

    const auto& px = f.atlas.getPixels();
    constexpr auto N = GlyphAtlas::ATLAS_SIZE;
    auto x = static_cast<uint32_t>(v[0].uv.x * N);
    auto y = static_cast<uint32_t>(v[0].uv.y * N);
    EXPECT_EQ(px[y * N + x], 255);
}

TEST(GlyphAtlas, MeasureUsesAdvanceWithoutRasterizing) {
    Fixture f;
    f.fake->rasterized.clear();

    glm::vec2 size = f.atlas.measure("a\xED\x95\x9C", 48.0f);

    EXPECT_TRUE(f.fake->rasterized.empty());
    EXPECT_FLOAT_EQ(size.x, 20.0f + 44.0f);
    EXPECT_FLOAT_EQ(size.y, 50.0f);
    EXPECT_FLOAT_EQ(
        f.atlas.measure("\xED\x95\x9C\n\xED\x95\x9C", 24.0f).y, 50.0f
    );
}

TEST(GlyphAtlas, ControlCharsAreNotLookedUpOrDrawn) {
    Fixture f;

    auto v = f.layout("\r\x01\x7F");

    EXPECT_TRUE(v.empty());
    EXPECT_EQ(f.fake->count(U'\r'), 0u);
    EXPECT_EQ(f.fake->count(0x01), 0u);
    EXPECT_EQ(f.fake->count(0x7F), 0u);
    EXPECT_FLOAT_EQ(f.atlas.measure("a\r\x01", 48.0f).x, 20.0f);
}

TEST(GlyphAtlas, TabAdvancesFourSpaces) {
    Fixture f;

    auto v = f.layout("\ta");

    EXPECT_EQ(f.fake->count(U'\t'), 0u);
    EXPECT_FLOAT_EQ(f.atlas.measure("\t", 48.0f).x, 80.0f);
    ASSERT_EQ(v.size(), 4u);
    EXPECT_FLOAT_EQ(v[0].pos.x, 80.0f);
}

TEST(GlyphAtlas, MissingGlyphUsesQuestionMarkAndIsAskedOnce) {
    Fixture f;
    f.fake->absent.insert(0xAC00);

    auto missing = f.layout("\xEA\xB0\x80");
    auto question = f.layout("?");
    f.layout("\xEA\xB0\x80");

    EXPECT_EQ(f.fake->count(0xAC00), 1u);
    ASSERT_EQ(missing.size(), 4u);
    for (std::size_t k = 0; k < 4; k++)
        EXPECT_EQ(missing[k].uv, question[k].uv);
    EXPECT_FLOAT_EQ(
        f.atlas.measure("\xEA\xB0\x80", 48.0f).x,
        f.atlas.measure("?", 48.0f).x
    );
}

TEST(GlyphAtlas, FullAtlasDrawsQuestionMarkKeepsAdvanceAndEvicts) {
    // 600px 글리프는 한 줄에 3개, 세 줄까지 들어감
    Fixture f(600);
    const std::size_t prebaked = f.atlas.glyphCount();

    std::string text;
    for (char32_t cp = 0xAC00; cp < 0xAC00 + 10; cp++) {
        text += static_cast<char>(0xE0 | (cp >> 12));
        text += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (cp & 0x3F));
    }

    auto v = f.layout(text);
    ASSERT_TRUE(f.atlas.isFull());
    ASSERT_EQ(v.size(), 40u);

    auto question = f.layout("?");
    for (std::size_t k = 0; k < 4; k++)
        EXPECT_EQ(v[36 + k].uv, question[k].uv);

    EXPECT_NEAR(v[36].pos.x - v[32].pos.x, 44.0f, 1e-3f);

    auto marker = f.layout("x");
    auto withMarker = f.layout(text + "x");
    EXPECT_FLOAT_EQ(
        withMarker.back().pos.x - marker.back().pos.x,
        f.atlas.measure(text, 48.0f).x
    );

    EXPECT_TRUE(f.atlas.evictIfFull());
    EXPECT_FALSE(f.atlas.isFull());
    EXPECT_EQ(f.atlas.glyphCount(), prebaked);
    EXPECT_EQ(
        f.atlas.takeDirtyRows(), std::make_pair(0u, GlyphAtlas::ATLAS_SIZE)
    );
    EXPECT_FALSE(f.atlas.evictIfFull());

    f.fake->rasterized.clear();
    f.layout("\xEA\xB0\x80");
    EXPECT_EQ(f.fake->count(0xAC00), 1u);
}

TEST(GlyphAtlas, FullAtlasKeepsSolidBlock) {
    Fixture f(600);
    constexpr auto N = GlyphAtlas::ATLAS_SIZE;
    constexpr auto S = GlyphAtlas::SOLID_SIZE;

    for (char32_t cp = 0xAC00; !f.atlas.isFull(); cp++) {
        std::string s{
            static_cast<char>(0xE0 | (cp >> 12)),
            static_cast<char>(0x80 | ((cp >> 6) & 0x3F)),
            static_cast<char>(0x80 | (cp & 0x3F))
        };
        f.layout(s);
    }

    const auto& px = f.atlas.getPixels();
    for (uint32_t y = N - S; y < N; y++)
        for (uint32_t x = N - S; x < N; x++)
            EXPECT_EQ(px[y * N + x], 255);
    for (uint32_t i = 0; i < S; i++)
        EXPECT_EQ(px[(N - S - 1) * N + (N - S + i)], 0);
}

TEST(GlyphAtlas, FallbackFontPathsListsBundledFontsFirst) {
    auto dir = std::filesystem::temp_directory_path() /
               std::format("glyphAtlasFonts{}", std::rand());
    std::filesystem::create_directories(dir);
    for (const char* name : {"b.TTF", "a.otf", "c.ttc", "note.txt"})
        std::ofstream(dir / name) << "x";

    auto paths = graphic::text::fallbackFontPaths(dir);
    std::filesystem::remove_all(dir);

    ASSERT_GE(paths.size(), 3u);
    EXPECT_EQ(paths[0].filename(), "a.otf");
    EXPECT_EQ(paths[1].filename(), "b.TTF");
    EXPECT_EQ(paths[2].filename(), "c.ttc");
    for (const auto& path : paths)
        EXPECT_NE(path.filename(), "note.txt");

    EXPECT_EQ(
        graphic::text::fallbackFontPaths(dir / "none").size(),
        paths.size() - 3
    );
}

TEST(GlyphAtlas, UnreadableFallbackIsSkipped) {
    std::ifstream file(TEST_FONT_PATH, std::ios::binary);
    std::vector<unsigned char> data(
        (std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()
    );

    GlyphAtlas atlas(data, {"/nonexistent/font.ttf", TEST_FONT_PATH});

    EXPECT_FLOAT_EQ(
        atlas.measure("\xED\x95\x9C", 16.0f).x, atlas.measure("?", 16.0f).x
    );
}

#if defined(__APPLE__)
TEST(GlyphAtlas, HangulComesFromSystemFallbackOnMacOS) {
    std::ifstream file(TEST_FONT_PATH, std::ios::binary);
    std::vector<unsigned char> data(
        (std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()
    );

    GlyphAtlas atlas(data, graphic::text::fallbackFontPaths({}));

    for (const char* s : {"\xED\x95\x9C", "\xE1\x84\x80", "\xE3\x84\xB1"})
        EXPECT_NE(atlas.measure(s, 16.0f).x, atlas.measure("?", 16.0f).x)
            << s;

    std::vector<TextVertex> hangul;
    atlas.layout(hangul, "\xED\x95\x9C", {0, 0}, 16.0f, glm::vec4(1.0f));
    std::vector<TextVertex> latin;
    atlas.layout(latin, "H", {0, 0}, 16.0f, glm::vec4(1.0f));

    ASSERT_EQ(hangul.size(), 4u);
    ASSERT_EQ(latin.size(), 4u);
    float hangulHeight = hangul[2].pos.y - hangul[0].pos.y;
    float latinHeight = latin[2].pos.y - latin[0].pos.y;
    EXPECT_GT(hangulHeight, latinHeight * 0.8f);
    EXPECT_LT(hangulHeight, latinHeight * 1.6f);
    EXPECT_FLOAT_EQ(
        atlas.measure("\xED\x95\x9C", 16.0f).y, atlas.measure("H", 16.0f).y
    );
}
#endif
