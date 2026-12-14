module;
#include <cstdint>

export module graphic:command;
import :common;

import std;

import vulkan;

export namespace graphic::command {
    vk::raii::CommandPool createCommandPool(
        const vk::raii::PhysicalDevice& physicalDevice,
        const vk::raii::Device& device,
        const vk::raii::SurfaceKHR& surface
    );
    std::vector<vk::raii::CommandBuffer> createCommandBuffer(
        const vk::raii::Device& device,
        const vk::raii::CommandPool& commandPool
    );

    // 시작, 장면 뒤, overlay 뒤, 끝
    constexpr uint32_t kTimestampCount = 4;

    // timestamps가 있으면 리셋 후 kTimestampCount개를 씀
    void recordCommandBuffer(
        const vk::raii::CommandBuffer& commandBuffer,
        const graphic::RenderStateView& renderState,
        const graphic::FrameTargetView& frameTarget,
        const std::function<void(const vk::raii::CommandBuffer&)>& overlay = {},
        vk::QueryPool timestamps = nullptr
    );
}

vk::raii::CommandPool graphic::command::createCommandPool(
    const vk::raii::PhysicalDevice& physicalDevice,
    const vk::raii::Device& device,
    const vk::raii::SurfaceKHR& surface
) {
    graphic::QueueFamilyIndices queueFamilyIndices =
        graphic::findQueueFamilies(physicalDevice, surface);

    vk::CommandPoolCreateInfo commandPoolInfo{
        .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
        .queueFamilyIndex = queueFamilyIndices.graphicsFamily.value()
    };

    vk::raii::CommandPool commandPool(device, commandPoolInfo);

    return commandPool;
}

std::vector<vk::raii::CommandBuffer> graphic::command::createCommandBuffer(
    const vk::raii::Device& device,
    const vk::raii::CommandPool& commandPool
) {
    vk::CommandBufferAllocateInfo allocInfo{
        .commandPool = *commandPool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount =
            static_cast<uint32_t>(graphic::MAX_FRAMES_IN_FLIGHT)
    };

    return vk::raii::CommandBuffers(device, allocInfo);
}

void graphic::command::recordCommandBuffer(
    const vk::raii::CommandBuffer& commandBuffer,
    const graphic::RenderStateView& renderState,
    const graphic::FrameTargetView& frameTarget,
    const std::function<void(const vk::raii::CommandBuffer&)>& overlay,
    vk::QueryPool timestamps
) {
    commandBuffer.begin(vk::CommandBufferBeginInfo{});

    auto stamp = [&](vk::PipelineStageFlagBits stage, uint32_t query) {
        if (timestamps)
            commandBuffer.writeTimestamp(stage, timestamps, query);
    };
    // 리셋은 렌더링 밖이어야 함
    if (timestamps)
        commandBuffer.resetQueryPool(timestamps, 0, kTimestampCount);
    stamp(vk::PipelineStageFlagBits::eTopOfPipe, 0);

    vk::ClearValue clearColor{vk::ClearColorValue{0.0f, 0.0f, 0.0f, 1.0f}};

    vk::ImageSubresourceRange colorRange{
        vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1
    };

    vk::ImageMemoryBarrier toAttachment{
        .srcAccessMask = vk::AccessFlagBits::eNone,
        .dstAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
        .oldLayout = vk::ImageLayout::eUndefined,
        .newLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = frameTarget.image,
        .subresourceRange = colorRange
    };
    commandBuffer.pipelineBarrier(
        vk::PipelineStageFlagBits::eColorAttachmentOutput,
        vk::PipelineStageFlagBits::eColorAttachmentOutput,
        {},
        {},
        {},
        toAttachment
    );

    vk::RenderingAttachmentInfo colorAttachment{
        .imageView = *frameTarget.imageView,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = clearColor
    };

    vk::RenderingInfo renderingInfo{
        .renderArea =
            vk::Rect2D{.offset = {0, 0}, .extent = frameTarget.extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorAttachment
    };

    commandBuffer.beginRendering(renderingInfo);

    commandBuffer.bindPipeline(
        vk::PipelineBindPoint::eGraphics, *renderState.graphicsPipeline
    );

    vk::DeviceSize offsets[] = {0};
    commandBuffer.bindVertexBuffers(0, {*renderState.vertexBuffer}, offsets);

    commandBuffer.bindIndexBuffer(
        {*renderState.indexBuffer},
        0,
        vk::IndexTypeValue<decltype(renderState.indices)::value_type>::value
    );

    vk::Viewport viewport = graphic::newViewport(frameTarget.extent);
    commandBuffer.setViewport(0, viewport);

    vk::Rect2D scissor = graphic::newScissor(frameTarget.extent);
    commandBuffer.setScissor(0, scissor);

    commandBuffer.bindDescriptorSets(
        vk::PipelineBindPoint::eGraphics,
        *renderState.pipelineLayout,
        0,
        {*renderState.descriptorSet},
        {}
    );

    commandBuffer.drawIndexed(
        static_cast<uint32_t>(renderState.indices.size()), 1, 0, 0, 0
    );

    stamp(vk::PipelineStageFlagBits::eBottomOfPipe, 1);
    if (overlay)
        overlay(commandBuffer);
    stamp(vk::PipelineStageFlagBits::eBottomOfPipe, 2);

    commandBuffer.endRendering();

    vk::ImageMemoryBarrier toPresent{
        .srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
        .dstAccessMask = vk::AccessFlagBits::eNone,
        .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .newLayout = vk::ImageLayout::ePresentSrcKHR,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = frameTarget.image,
        .subresourceRange = colorRange
    };
    commandBuffer.pipelineBarrier(
        vk::PipelineStageFlagBits::eColorAttachmentOutput,
        vk::PipelineStageFlagBits::eBottomOfPipe,
        {},
        {},
        {},
        toPresent
    );
    stamp(vk::PipelineStageFlagBits::eBottomOfPipe, 3);

    commandBuffer.end();
}
