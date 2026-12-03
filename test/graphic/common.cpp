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

TEST(GraphicCommon, UniformBufferObjectIsStd140Aligned) {
    EXPECT_EQ(alignof(graphic::UniformBufferObject), 16u);
    EXPECT_EQ(offsetof(graphic::UniformBufferObject, view) % 16, 0u);
    EXPECT_EQ(offsetof(graphic::UniformBufferObject, proj) % 16, 0u);
}
