#include <gtest/gtest.h>
import std;
import vulkan;
import graphic;

TEST(GraphicCommon, QueueFamilyCompleteOnlyWithBoth) {
    graphic::QueueFamilyIndices indices;
    EXPECT_FALSE(indices.isComplete());

    indices.graphicsFamily = 0;
    EXPECT_FALSE(indices.isComplete());

    indices.graphicsFamily.reset();
    indices.presentFamily = 1;
    EXPECT_FALSE(indices.isComplete());

    indices.graphicsFamily = 0;
    EXPECT_TRUE(indices.isComplete());
}
