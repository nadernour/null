#pragma once

#include "core/assert.h"
#include "../../shaders/shared/gpu_types.h"
#include <cstdint>
#include <volk/volk.h>

// The C++ side of shaders/shared/gpu_types.h: C++ code includes this header, which adds the C++-only helpers
namespace ne::gpu {

// The one push-constant range every graphics pipeline shares; Vulkan guarantees 128 bytes
constexpr uint32_t kPushConstantsSize = 128;
constexpr VkShaderStageFlags kPushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

// vkCmdPushConstants must name every stage of the shared range, so every push goes through here
inline void pushConstants(VkCommandBuffer iCommandBuffer, VkPipelineLayout iLayout, const void* iData, uint32_t iSize) {
  NE_ASSERT(iData && iSize > 0 && iSize <= kPushConstantsSize, "Push constants must fit in the shared range");
  vkCmdPushConstants(iCommandBuffer, iLayout, kPushConstantStages, 0, iSize, iData);
}

// The views that show the lit image: the Cascades view is the lit image tinted. The channel views show values, not light.
constexpr bool isLitView(DebugView iView) { return iView == DebugView::Lit || iView == DebugView::Cascades; }

// A texture as shaders/modules/bindless.slang unpacks it: the bindless index in the low 16 bits, and the
// sampler's (its index in SamplerManager::getSamplers()) in the high 16
constexpr uint32_t packTexture(uint32_t iTextureIndex, uint32_t iSamplerIndex) { return iTextureIndex | (iSamplerIndex << 16); }

} // namespace ne::gpu
