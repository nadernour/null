#include "renderer/rhi/pipeline.h"
#include "core/assert.h"
#include "core/filesystem.h"
#include "core/format.h"
#include "core/platform.h"
#include "renderer/rhi/utils.h"

// std
#include <filesystem>
#include <fstream>

namespace ne {

Pipeline::Pipeline(VkDevice iDevice, VkPipelineLayout iLayout, VkPipelineBindPoint iBindPoint)
    : mDevice(iDevice), mPipelineLayout(iLayout), mBindPoint(iBindPoint) {
  NE_ASSERT(mDevice != VK_NULL_HANDLE, "Device must not be VK_NULL_HANDLE");
  NE_ASSERT(mPipelineLayout != VK_NULL_HANDLE, "Pipeline layout must not be VK_NULL_HANDLE");
}

Pipeline::~Pipeline() {
  NE_VERBOSE("Destroyed Pipeline (Pipeline: %p, Layout: %p)", (void*)mPipeline, (void*)mPipelineLayout);
  vkDestroyPipeline(mDevice, mPipeline, nullptr);
}

void Pipeline::bind(VkCommandBuffer iCommandBuffer) { vkCmdBindPipeline(iCommandBuffer, mBindPoint, mPipeline); }

VkPipelineLayout Pipeline::createPipelineLayout(VkDevice iDevice, const std::vector<VkDescriptorSetLayout>& iDescriptorSetLayouts,
                                                const std::vector<VkPushConstantRange>& iPushConstantRanges,
                                                const std::string& iDebugName) {
  NE_ASSERT(iDevice != VK_NULL_HANDLE, "Device must not be null");

  VkPipelineLayoutCreateInfo layoutCreateInfo{};
  layoutCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  layoutCreateInfo.setLayoutCount = static_cast<uint32_t>(iDescriptorSetLayouts.size());
  layoutCreateInfo.pSetLayouts = iDescriptorSetLayouts.empty() ? nullptr : iDescriptorSetLayouts.data();
  layoutCreateInfo.pushConstantRangeCount = static_cast<uint32_t>(iPushConstantRanges.size());
  layoutCreateInfo.pPushConstantRanges = iPushConstantRanges.empty() ? nullptr : iPushConstantRanges.data();

  VkPipelineLayout layout = VK_NULL_HANDLE;
  VK_CHECK(vkCreatePipelineLayout(iDevice, &layoutCreateInfo, nullptr, &layout));
  if (!iDebugName.empty()) {
    vk_utils::setDebugObjectName(iDevice, layout, iDebugName.c_str());
  }
  return layout;
}

void Pipeline::destroyPipelineLayout(VkDevice iDevice, VkPipelineLayout iPipelineLayout) {
  if (iDevice != VK_NULL_HANDLE && iPipelineLayout != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(iDevice, iPipelineLayout, nullptr);
  }
}

VkShaderModule Pipeline::createShaderModule(const std::string& iShaderName) {
  std::string fullPath = ne::fs::resolveShaderPath(iShaderName);
  std::ifstream file(fullPath, std::ios::ate | std::ios::binary);
  NE_ASSERT(file.is_open(), "failed to open file: %s", fullPath.c_str());

  std::vector<char> fileBuffer(file.tellg());
  file.seekg(0, std::ios::beg);
  file.read(fileBuffer.data(), static_cast<std::streamsize>(fileBuffer.size()));
  file.close();

  VkShaderModuleCreateInfo shaderModuleCreateInfo{};
  shaderModuleCreateInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shaderModuleCreateInfo.codeSize = fileBuffer.size();
  shaderModuleCreateInfo.pCode = reinterpret_cast<const uint32_t*>(fileBuffer.data());

  VkShaderModule shaderModule;
  VK_CHECK(vkCreateShaderModule(mDevice, &shaderModuleCreateInfo, nullptr, &shaderModule));

  NE_VERBOSE("Loaded and created shader module: '%s' (Size: %s)", iShaderName.c_str(),
             (vk_utils::formatBytes(fileBuffer.size())).c_str());
  return shaderModule;
}

GraphicsPipeline::GraphicsPipeline(VkDevice iDevice, const Config& iConfig)
    : Pipeline(iDevice, iConfig.layout, VK_PIPELINE_BIND_POINT_GRAPHICS) {
  NE_ASSERT(!iConfig.debugName.empty(), "The pipeline for shader '%s' needs a debug name", iConfig.shader.name.c_str());
  VkShaderModule shaderModule = createShaderModule(iConfig.shader.name);

  VkPipelineShaderStageCreateInfo vertShaderStageCreateInfo{};
  vertShaderStageCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  vertShaderStageCreateInfo.stage = VK_SHADER_STAGE_VERTEX_BIT;
  vertShaderStageCreateInfo.module = shaderModule;
  vertShaderStageCreateInfo.pName = iConfig.shader.vertexEntry.c_str();

  VkPipelineShaderStageCreateInfo fragShaderStageCreateInfo{};
  fragShaderStageCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  fragShaderStageCreateInfo.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  fragShaderStageCreateInfo.module = shaderModule;
  fragShaderStageCreateInfo.pName = iConfig.shader.fragmentEntry.c_str();

  const VkPipelineShaderStageCreateInfo shaderStages[] = {vertShaderStageCreateInfo, fragShaderStageCreateInfo};
  const uint32_t stageCount = iConfig.shader.fragmentEntry.empty() ? 1 : 2;

  VkPipelineVertexInputStateCreateInfo vertexInputStateCreateInfo{};
  vertexInputStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vertexInputStateCreateInfo.vertexBindingDescriptionCount = 0;
  vertexInputStateCreateInfo.pVertexBindingDescriptions = nullptr;
  vertexInputStateCreateInfo.vertexAttributeDescriptionCount = 0;
  vertexInputStateCreateInfo.pVertexAttributeDescriptions = nullptr;

  VkPipelineInputAssemblyStateCreateInfo inputAssemplyStateCreateInfo{};
  inputAssemplyStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  inputAssemplyStateCreateInfo.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo viewportStateCreateInfo{};
  viewportStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  viewportStateCreateInfo.viewportCount = 1;
  viewportStateCreateInfo.pViewports = nullptr;
  viewportStateCreateInfo.scissorCount = 1;
  viewportStateCreateInfo.pScissors = nullptr;

  VkPipelineRasterizationStateCreateInfo rasterizationStateCreateInfo{};
  rasterizationStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  rasterizationStateCreateInfo.depthClampEnable = iConfig.depth.clamp ? VK_TRUE : VK_FALSE; // Needs the depthClamp feature
  rasterizationStateCreateInfo.rasterizerDiscardEnable = VK_FALSE;
  rasterizationStateCreateInfo.polygonMode = VK_POLYGON_MODE_FILL;          // Other modes need the fillModeNonSolid feature
  rasterizationStateCreateInfo.cullMode = VK_CULL_MODE_NONE;                // Ignored: dynamic state
  rasterizationStateCreateInfo.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; // Ignored: dynamic state
  const bool hasDepthBias = iConfig.depth.biasConstant != 0.0f || iConfig.depth.biasSlope != 0.0f;
  rasterizationStateCreateInfo.depthBiasEnable = hasDepthBias ? VK_TRUE : VK_FALSE;
  rasterizationStateCreateInfo.depthBiasConstantFactor = iConfig.depth.biasConstant;
  rasterizationStateCreateInfo.depthBiasClamp = 0.0f; // Any other value requires the depthBiasClamp feature
  rasterizationStateCreateInfo.depthBiasSlopeFactor = iConfig.depth.biasSlope;
  rasterizationStateCreateInfo.lineWidth = 1.0f; // Other widths need the wideLines feature

  VkPipelineMultisampleStateCreateInfo multisampleStateCreateInfo{};
  multisampleStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  multisampleStateCreateInfo.rasterizationSamples = iConfig.samples;
  multisampleStateCreateInfo.sampleShadingEnable = VK_FALSE;
  multisampleStateCreateInfo.minSampleShading = 0.0f;
  multisampleStateCreateInfo.pSampleMask = nullptr;
  multisampleStateCreateInfo.alphaToCoverageEnable = iConfig.alphaToCoverage ? VK_TRUE : VK_FALSE;
  multisampleStateCreateInfo.alphaToOneEnable = VK_FALSE;

  VkPipelineDepthStencilStateCreateInfo depthStencilStateCreateInfo{};
  depthStencilStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
  depthStencilStateCreateInfo.depthTestEnable = iConfig.depth.mode != DepthMode::Disabled ? VK_TRUE : VK_FALSE;
  depthStencilStateCreateInfo.depthWriteEnable = iConfig.depth.mode == DepthMode::ReadWrite ? VK_TRUE : VK_FALSE;
  depthStencilStateCreateInfo.depthBoundsTestEnable = VK_FALSE;
  depthStencilStateCreateInfo.minDepthBounds = 0.0f;
  depthStencilStateCreateInfo.maxDepthBounds = 1.0f;
  depthStencilStateCreateInfo.stencilTestEnable = VK_FALSE;
  depthStencilStateCreateInfo.depthCompareOp =
      iConfig.depth.mode != DepthMode::Disabled ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_ALWAYS;

  // The write mask leaves alpha out, so only the color factors matter
  const bool alphaBlend = iConfig.blendMode == BlendMode::Alpha;
  VkPipelineColorBlendAttachmentState colorBendAttachmentState{};
  colorBendAttachmentState.blendEnable = alphaBlend ? VK_TRUE : VK_FALSE;
  colorBendAttachmentState.srcColorBlendFactor = alphaBlend ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ZERO;
  colorBendAttachmentState.dstColorBlendFactor = alphaBlend ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ZERO;
  colorBendAttachmentState.colorBlendOp = VK_BLEND_OP_ADD;
  colorBendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
  colorBendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
  colorBendAttachmentState.alphaBlendOp = VK_BLEND_OP_ADD;
  colorBendAttachmentState.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_G_BIT;

  // One blend state per color attachment: Vulkan requires the count to match the pass, so a depth-only pass has none
  const bool hasColor = iConfig.colorAttachmentFormat != VK_FORMAT_UNDEFINED;
  VkPipelineColorBlendStateCreateInfo colorBlendStateCreateInfo{};
  colorBlendStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  colorBlendStateCreateInfo.logicOpEnable = VK_FALSE;
  colorBlendStateCreateInfo.logicOp = VK_LOGIC_OP_COPY;
  colorBlendStateCreateInfo.attachmentCount = hasColor ? 1 : 0;
  colorBlendStateCreateInfo.pAttachments = hasColor ? &colorBendAttachmentState : nullptr;

  // Cull mode and front face are core dynamic state since Vulkan 1.3
  std::vector<VkDynamicState> dynamicState = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE,
                                              VK_DYNAMIC_STATE_FRONT_FACE};
  VkPipelineDynamicStateCreateInfo dynamicStateCreateInfo{};
  dynamicStateCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  dynamicStateCreateInfo.dynamicStateCount = static_cast<uint32_t>(dynamicState.size());
  dynamicStateCreateInfo.pDynamicStates = dynamicState.data();
  VkPipelineRenderingCreateInfo renderingCreateInfo{};
  renderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
  renderingCreateInfo.colorAttachmentCount = hasColor ? 1 : 0;
  renderingCreateInfo.pColorAttachmentFormats = hasColor ? &iConfig.colorAttachmentFormat : nullptr;
  renderingCreateInfo.depthAttachmentFormat = iConfig.depth.format;
  renderingCreateInfo.stencilAttachmentFormat = (vk_utils::deduceAspectFlags(iConfig.depth.format) & VK_IMAGE_ASPECT_STENCIL_BIT)
                                                    ? iConfig.depth.format
                                                    : VK_FORMAT_UNDEFINED;

  VkGraphicsPipelineCreateInfo graphicsPipelineCreateInfo{};
  graphicsPipelineCreateInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  graphicsPipelineCreateInfo.pNext = &renderingCreateInfo;
  graphicsPipelineCreateInfo.stageCount = stageCount;
  graphicsPipelineCreateInfo.pStages = shaderStages;
  graphicsPipelineCreateInfo.pVertexInputState = &vertexInputStateCreateInfo;
  graphicsPipelineCreateInfo.pInputAssemblyState = &inputAssemplyStateCreateInfo;
  graphicsPipelineCreateInfo.pTessellationState = nullptr;
  graphicsPipelineCreateInfo.pViewportState = &viewportStateCreateInfo;
  graphicsPipelineCreateInfo.pRasterizationState = &rasterizationStateCreateInfo;
  graphicsPipelineCreateInfo.pMultisampleState = &multisampleStateCreateInfo;
  graphicsPipelineCreateInfo.pDepthStencilState = &depthStencilStateCreateInfo;
  graphicsPipelineCreateInfo.pColorBlendState = &colorBlendStateCreateInfo;
  graphicsPipelineCreateInfo.pDynamicState = &dynamicStateCreateInfo;
  graphicsPipelineCreateInfo.layout = mPipelineLayout;
  graphicsPipelineCreateInfo.renderPass = VK_NULL_HANDLE;
  graphicsPipelineCreateInfo.subpass = 0;
  graphicsPipelineCreateInfo.basePipelineHandle = VK_NULL_HANDLE;
  graphicsPipelineCreateInfo.basePipelineIndex = 0;

  VK_CHECK(vkCreateGraphicsPipelines(mDevice, VK_NULL_HANDLE, 1, &graphicsPipelineCreateInfo, nullptr, &mPipeline));
  vk_utils::setDebugObjectName(mDevice, mPipeline, ne::format("%s_GraphicsPipeline", iConfig.debugName.c_str()).c_str());

  vkDestroyShaderModule(mDevice, shaderModule, nullptr);
  NE_VERBOSE("Created Graphics Pipeline '%s' for shader: '%s' (Pipeline: %p, Layout: %p)", iConfig.debugName.c_str(),
             iConfig.shader.name.c_str(), (void*)mPipeline, (void*)mPipelineLayout);
}

ComputePipeline::ComputePipeline(VkDevice iDevice, const Config& iConfig)
    : Pipeline(iDevice, iConfig.layout, VK_PIPELINE_BIND_POINT_COMPUTE) {
  NE_ASSERT(!iConfig.debugName.empty(), "The pipeline for shader '%s' needs a debug name", iConfig.shader.c_str());
  VkShaderModule shaderModule = createShaderModule(iConfig.shader);

  VkComputePipelineCreateInfo pipelineCreateInfo{};
  pipelineCreateInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipelineCreateInfo.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipelineCreateInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipelineCreateInfo.stage.module = shaderModule;
  pipelineCreateInfo.stage.pName = "compMain";
  pipelineCreateInfo.layout = mPipelineLayout;

  VK_CHECK(vkCreateComputePipelines(mDevice, VK_NULL_HANDLE, 1, &pipelineCreateInfo, nullptr, &mPipeline));
  vk_utils::setDebugObjectName(mDevice, mPipeline, ne::format("%s_ComputePipeline", iConfig.debugName.c_str()).c_str());

  vkDestroyShaderModule(mDevice, shaderModule, nullptr);
  NE_VERBOSE("Created Compute Pipeline '%s' for shader: '%s' (Pipeline: %p, Layout: %p)", iConfig.debugName.c_str(),
             iConfig.shader.c_str(), (void*)mPipeline, (void*)mPipelineLayout);
}

} // namespace ne
