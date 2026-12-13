#pragma once

#include "core/slot_allocator.h"
#include "renderer/rhi/utils.h"
#include <cstdint>
#include <volk/volk.h>

namespace ne {

class SamplerManager;

class BindlessManager {
public:
  struct Config {
    // Where the shaders declare each array in set 0; both are required, and must differ
    uint32_t samplerBinding = 0;
    uint32_t sampledImageBinding = 0;
    uint32_t maxSampledImages = vk_utils::kMaxSampledImages;
  };

  BindlessManager(VkDevice iDevice, SamplerManager* iSamplerManager, const Config& iConfig);
  ~BindlessManager();

  BindlessManager(const BindlessManager&) = delete;
  BindlessManager& operator=(const BindlessManager&) = delete;
  BindlessManager(BindlessManager&&) = delete;
  BindlessManager& operator=(BindlessManager&&) = delete;

  uint32_t registerSampledImage(VkImageView iImageView);
  // Points a registered slot at another view. The caller makes sure no submitted frame can still read the slot.
  void updateSampledImage(uint32_t iIndex, VkImageView iImageView);
  // Frees a slot for the next registerSampledImage(), under the same condition
  void releaseSampledImage(uint32_t iIndex);
  void bind(VkCommandBuffer iCommandBuffer, VkPipelineLayout iPipelineLayout);

  VkDescriptorSetLayout getDescriptorSetLayout() const { return mDescriptorSetLayout; }
  VkDescriptorSet getDescriptorSet() const { return mDescriptorSet; }
  uint32_t getRegisteredSampledImageCount() const { return mSampledImageSlots.getAllocatedCount(); }
  uint32_t getMaxSampledImages() const { return mSampledImageSlots.getCapacity(); }
  bool isFull() const { return mSampledImageSlots.isFull(); }

private:
  void writeSampledImage(uint32_t iIndex, VkImageView iImageView);

  VkDevice mDevice = VK_NULL_HANDLE;
  Config mConfig;
  SlotAllocator mSampledImageSlots;
  VkDescriptorPool mDescriptorPool = VK_NULL_HANDLE;
  VkDescriptorSetLayout mDescriptorSetLayout = VK_NULL_HANDLE;
  VkDescriptorSet mDescriptorSet = VK_NULL_HANDLE;
};

} // namespace ne
