module;

#include <glm/glm.hpp>

export module graphic:pipeline;
import :common;

import std;

import vulkan;

export namespace graphic::pipeline {
    vk::raii::ShaderModule
    createShaderModule(const vk::raii::Device& device, const std::vector<char>& code);
    std::tuple<vk::raii::ShaderModule, vk::raii::ShaderModule> getShaderModule(
        const vk::raii::Device& device,
        const std::filesystem::path& shaderDir
    );

    vk::raii::PipelineLayout createPipelineLayout(
        const vk::raii::Device& device,
        const vk::raii::DescriptorSetLayout& descriptorSetLayout,
        const vk::raii::ShaderModule& vertShaderModule,
        const vk::raii::ShaderModule& fragShaderModule
    );
    vk::raii::Pipeline createGraphicsPipeline(
        const vk::raii::Device& device,
        const vk::raii::PipelineLayout& pipelineLayout,
        vk::Format colorFormat,
        const vk::raii::ShaderModule& vertShaderModule,
        const vk::raii::ShaderModule& fragShaderModule,
        vk::Extent2D extent
    );
}

static std::vector<char> readFile(const std::filesystem::path& filename) {
    std::ifstream file(filename, std::ios::ate | std::ios::binary);

    if (!file.is_open()) {
        throw std::runtime_error(std::format("cannot open file \"{}\"", filename.generic_string()));
    }

    size_t fileSize = file.tellg();
    std::vector<char> buffer(fileSize);

    file.seekg(0);
    file.read(buffer.data(), fileSize);

    file.close();

    return buffer;
}

vk::raii::ShaderModule graphic::pipeline::createShaderModule(
    const vk::raii::Device& device,
    const std::vector<char>& code
) {
    vk::ShaderModuleCreateInfo createInfo{
        .codeSize = code.size(), .pCode = reinterpret_cast<const uint32_t*>(code.data())
    };

    return vk::raii::ShaderModule(device, createInfo);
}

std::tuple<vk::raii::ShaderModule, vk::raii::ShaderModule> graphic::pipeline::getShaderModule(
    const vk::raii::Device& device,
    const std::filesystem::path& shaderDir
) {
    std::vector<char> shaderCode = readFile(shaderDir / "shader.slang.spv");

    vk::raii::ShaderModule vertShaderModule = createShaderModule(device, shaderCode);
    vk::raii::ShaderModule fragShaderModule = createShaderModule(device, shaderCode);

    return std::make_tuple(std::move(vertShaderModule), std::move(fragShaderModule));
}

vk::raii::PipelineLayout graphic::pipeline::createPipelineLayout(
    const vk::raii::Device& device,
    const vk::raii::DescriptorSetLayout& descriptorSetLayout,
    const vk::raii::ShaderModule& vertShaderModule,
    const vk::raii::ShaderModule& fragShaderModule
) {
    vk::PipelineLayoutCreateInfo pipelineLayoutInfo{
        .setLayoutCount = 1,
        .pSetLayouts = &*descriptorSetLayout,
        .pushConstantRangeCount = 0,
        .pPushConstantRanges = nullptr
    };

    return vk::raii::PipelineLayout(device, pipelineLayoutInfo);
}

vk::raii::Pipeline graphic::pipeline::createGraphicsPipeline(
    const vk::raii::Device& device,
    const vk::raii::PipelineLayout& pipelineLayout,
    vk::Format colorFormat,
    const vk::raii::ShaderModule& vertShaderModule,
    const vk::raii::ShaderModule& fragShaderModule,
    vk::Extent2D extent
) {
    std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages = {
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex,
            .module = *vertShaderModule,
            .pName = "vertMain",
        },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment,
            .module = *fragShaderModule,
            .pName = "fragMain",
        },
    };

    std::array<vk::DynamicState, 2> dynamicStates = {
        vk::DynamicState::eViewport,
        vk::DynamicState::eScissor,
    };

    vk::PipelineDynamicStateCreateInfo dynamicStateInfo{
        .dynamicStateCount = static_cast<uint32_t>(dynamicStates.size()),
        .pDynamicStates = dynamicStates.data(),
    };

    auto bindingDescription = graphic::Vertex::getBindingDescription();
    auto attributeDescriptions = graphic::Vertex::getAttributeDescriptions();

    vk::PipelineVertexInputStateCreateInfo vertexInputInfo{
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &bindingDescription,
        .vertexAttributeDescriptionCount = static_cast<uint32_t>(attributeDescriptions.size()),
        .pVertexAttributeDescriptions = attributeDescriptions.data(),
    };

    vk::PipelineInputAssemblyStateCreateInfo inputAssemblyInfo{
        .topology = vk::PrimitiveTopology::eTriangleList,
        .primitiveRestartEnable = vk::False,
    };

    vk::Viewport viewport = graphic::newViewport(extent);
    vk::Rect2D scissor = graphic::newScissor(extent);

    vk::PipelineViewportStateCreateInfo viewportStateInfo{
        .viewportCount = 1,
        .pViewports = &viewport,
        .scissorCount = 1,
        .pScissors = &scissor,
    };

    vk::PipelineRasterizationStateCreateInfo rasterizationStateInfo{
        .depthClampEnable = vk::False,
        .rasterizerDiscardEnable = vk::False,
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eBack,
        .frontFace = vk::FrontFace::eCounterClockwise,
        .depthBiasEnable = vk::False,
        .depthBiasConstantFactor = 0.0f,
        .depthBiasClamp = 0.0f,
        .depthBiasSlopeFactor = 0.0f,
        .lineWidth = 1.0f,
    };

    vk::PipelineMultisampleStateCreateInfo multisampleStateInfo{
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
        .sampleShadingEnable = vk::False,
        .minSampleShading = 1.0f,
        .pSampleMask = nullptr,
        .alphaToCoverageEnable = vk::False,
        .alphaToOneEnable = vk::False,
    };

    vk::PipelineColorBlendAttachmentState colorBlendAttachment{
        .blendEnable = vk::False,
        .srcColorBlendFactor = vk::BlendFactor::eOne,
        .dstColorBlendFactor = vk::BlendFactor::eZero,
        .colorBlendOp = vk::BlendOp::eAdd,
        .srcAlphaBlendFactor = vk::BlendFactor::eOne,
        .dstAlphaBlendFactor = vk::BlendFactor::eZero,
        .alphaBlendOp = vk::BlendOp::eAdd,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };

    vk::PipelineColorBlendStateCreateInfo colorBlendStateInfo{
        .logicOpEnable = vk::False,
        .logicOp = vk::LogicOp::eCopy,
        .attachmentCount = 1,
        .pAttachments = &colorBlendAttachment,
        .blendConstants = {{0.0f, 0.0f, 0.0f, 0.0f}},
    };

    vk::PipelineRenderingCreateInfo renderingInfo{
        .colorAttachmentCount = 1, .pColorAttachmentFormats = &colorFormat
    };

    vk::GraphicsPipelineCreateInfo pipelineInfo{
        .pNext = &renderingInfo,
        .stageCount = static_cast<uint32_t>(shaderStages.size()),
        .pStages = shaderStages.data(),
        .pVertexInputState = &vertexInputInfo,
        .pInputAssemblyState = &inputAssemblyInfo,
        .pViewportState = &viewportStateInfo,
        .pRasterizationState = &rasterizationStateInfo,
        .pMultisampleState = &multisampleStateInfo,
        .pDepthStencilState = nullptr,
        .pColorBlendState = &colorBlendStateInfo,
        .pDynamicState = &dynamicStateInfo,
        .layout = *pipelineLayout,
        .renderPass = nullptr,
        .subpass = 0,
        .basePipelineHandle = nullptr,
        .basePipelineIndex = -1,
    };

    return device.createGraphicsPipeline(nullptr, pipelineInfo);
}