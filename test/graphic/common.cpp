#include <gtest/gtest.h>
import std;
import vulkan;
import graphic;

TEST(GraphicCommon, QueueFamilyIncompleteWhenEmpty) {
    graphic::QueueFamilyIndices indices;
    EXPECT_FALSE(indices.isComplete());
}

TEST(GraphicCommon, QueueFamilyIncompleteWithOnlyOneFamily) {
    graphic::QueueFamilyIndices indices;
    indices.graphicsFamily = 0;
    EXPECT_FALSE(indices.isComplete());

    indices.graphicsFamily.reset();
    indices.presentFamily = 1;
    EXPECT_FALSE(indices.isComplete());
}

TEST(GraphicCommon, QueueFamilyCompleteWithBoth) {
    graphic::QueueFamilyIndices indices;
    indices.graphicsFamily = 0;
    indices.presentFamily = 0;
    EXPECT_TRUE(indices.isComplete());
}

TEST(GraphicCommon, ViewportMatchesExtent) {
    vk::Viewport vp = graphic::newViewport(vk::Extent2D{800, 600});

    EXPECT_FLOAT_EQ(vp.x, 0.0f);
    EXPECT_FLOAT_EQ(vp.y, 0.0f);
    EXPECT_FLOAT_EQ(vp.width, 800.0f);
    EXPECT_FLOAT_EQ(vp.height, 600.0f);
    EXPECT_FLOAT_EQ(vp.minDepth, 0.0f);
    EXPECT_FLOAT_EQ(vp.maxDepth, 1.0f);
}

TEST(GraphicCommon, ScissorMatchesExtent) {
    vk::Rect2D sc = graphic::newScissor(vk::Extent2D{800, 600});

    EXPECT_EQ(sc.offset.x, 0);
    EXPECT_EQ(sc.offset.y, 0);
    EXPECT_EQ(sc.extent.width, 800u);
    EXPECT_EQ(sc.extent.height, 600u);
}

TEST(GraphicCommon, VertexBindingDescription) {
    vk::VertexInputBindingDescription b =
        graphic::Vertex::getBindingDescription();

    EXPECT_EQ(b.binding, 0u);
    EXPECT_EQ(b.stride, sizeof(graphic::Vertex));
    EXPECT_EQ(b.inputRate, vk::VertexInputRate::eVertex);
}

TEST(GraphicCommon, VertexAttributeDescriptions) {
    auto attrs = graphic::Vertex::getAttributeDescriptions();

    EXPECT_EQ(attrs[0].location, 0u);
    EXPECT_EQ(attrs[0].format, vk::Format::eR32G32Sfloat);
    EXPECT_EQ(attrs[0].offset, offsetof(graphic::Vertex, pos));

    EXPECT_EQ(attrs[1].location, 1u);
    EXPECT_EQ(attrs[1].format, vk::Format::eR32G32B32Sfloat);
    EXPECT_EQ(attrs[1].offset, offsetof(graphic::Vertex, color));
}

TEST(GraphicCommon, UniformBufferObjectIsStd140Aligned) {
    EXPECT_EQ(alignof(graphic::UniformBufferObject), 16u);
    EXPECT_EQ(offsetof(graphic::UniformBufferObject, view) % 16, 0u);
    EXPECT_EQ(offsetof(graphic::UniformBufferObject, proj) % 16, 0u);
}
