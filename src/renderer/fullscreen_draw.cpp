#include "renderer/fullscreen_draw.h"
#include "core/assert.h"
#include "renderer/gpu_types.h"
#include "renderer/rhi/device.h"
#include "renderer/rhi/pipeline.h"

namespace ne {

FullscreenDraw::FullscreenDraw(Device* iDevice, VkPipelineLayout iPipelineLayout, const Config& iConfig) {
  NE_ASSERT(iDevice && iPipelineLayout != VK_NULL_HANDLE && iConfig.colorFormat != VK_FORMAT_UNDEFINED);

  const GraphicsPipeline::Config pipelineConfig{
      .shader = {.name = iConfig.shader},
      .debugName = iConfig.debugName,
      .layout = iPipelineLayout,
      .colorAttachmentFormat = iConfig.colorFormat,
      .depth = {.mode = GraphicsPipeline::DepthMode::Disabled},
  };
  mPipeline = std::make_unique<GraphicsPipeline>(iDevice->getDevice(), pipelineConfig);
}

FullscreenDraw::~FullscreenDraw() = default;

void FullscreenDraw::record(VkCommandBuffer iCommandBuffer, const void* iPushConstants, uint32_t iPushConstantsSize) {
  mPipeline->bind(iCommandBuffer);
  // The fullscreen triangle winds clockwise, so nothing is culled; the front face is unused, but Vulkan requires it set
  vkCmdSetCullMode(iCommandBuffer, VK_CULL_MODE_NONE);
  vkCmdSetFrontFace(iCommandBuffer, VK_FRONT_FACE_COUNTER_CLOCKWISE);
  gpu::pushConstants(iCommandBuffer, mPipeline->getPipelineLayout(), iPushConstants, iPushConstantsSize);
  vkCmdDraw(iCommandBuffer, 3, 1, 0, 0);
}

} // namespace ne
