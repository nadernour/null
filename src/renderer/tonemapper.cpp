#include "renderer/tonemapper.h"
#include "core/assert.h"
#include "renderer/gpu_types.h"
#include "renderer/rhi/device.h"
#include "renderer/rhi/pipeline.h"

namespace ne {

Tonemapper::Tonemapper(Device* iDevice, VkPipelineLayout iPipelineLayout, VkFormat iColorFormat) {
  NE_ASSERT(iDevice && iPipelineLayout != VK_NULL_HANDLE && iColorFormat != VK_FORMAT_UNDEFINED);

  Pipeline::Config pipelineConfig{
      .shader = {.name = "tonemap"},
      .debugName = "Tonemap",
      .layout = iPipelineLayout,
      .colorAttachmentFormat = iColorFormat,
      .depth = {.mode = Pipeline::DepthMode::Disabled},
  };
  mPipeline = std::make_unique<Pipeline>(iDevice->getDevice(), pipelineConfig);
}

Tonemapper::~Tonemapper() = default;

void Tonemapper::record(VkCommandBuffer iCommandBuffer, uint32_t iHdrTextureIndex, bool iEncodeSrgb, bool iApplyCurve) {
  mPipeline->bind(iCommandBuffer);
  // The fullscreen triangle winds clockwise, so nothing is culled; the front face is unused, but Vulkan requires it set
  vkCmdSetCullMode(iCommandBuffer, VK_CULL_MODE_NONE);
  vkCmdSetFrontFace(iCommandBuffer, VK_FRONT_FACE_COUNTER_CLOCKWISE);

  const gpu::TonemapPushConstants constants{
      .hdrTexture = iHdrTextureIndex, .encodeSrgb = iEncodeSrgb ? 1u : 0u, .applyCurve = iApplyCurve ? 1u : 0u};
  gpu::pushConstants(iCommandBuffer, mPipeline->getPipelineLayout(), constants);

  vkCmdDraw(iCommandBuffer, 3, 1, 0, 0);
}

} // namespace ne
