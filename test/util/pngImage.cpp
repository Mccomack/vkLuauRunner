#include <gtest/gtest.h>
import std;
import pngImage;
import pngFixture;

TEST(PngImage, DecodesToRgba) {
    png::Image img = png::decode(pngFixture::kTwoPixels);

    EXPECT_EQ(img.width, 2);
    EXPECT_EQ(img.height, 1);
    EXPECT_EQ(
        img.rgba,
        (std::vector<std::uint8_t>{255, 0, 0, 255, 0, 255, 0, 128})
    );
}

TEST(PngImage, RejectsNonPng) {
    EXPECT_THROW(png::decode(""), std::invalid_argument);
    EXPECT_THROW(png::decode("GIF89a not a png"), std::invalid_argument);
}

TEST(PngImage, RejectsTruncatedData) {
    std::string cut = pngFixture::kTwoPixels.substr(0, 40);
    EXPECT_THROW(png::decode(cut), std::invalid_argument);
}

TEST(PngImage, RejectsImagesLargerThanTheLimit) {
    EXPECT_THROW(png::decode(pngFixture::kTwoPixels, 1), std::invalid_argument);
    EXPECT_NO_THROW(png::decode(pngFixture::kTwoPixels, 2));
}
