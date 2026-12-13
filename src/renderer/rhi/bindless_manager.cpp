#include "renderer/rhi/bindless_manager.h"
#include "renderer/rhi/sampler_manager.h"
#include "renderer/rhi/utils.h"
#include <array>

namespace ne {

BindlessManager::BindlessManager(VkDevice iDevice, SamplerManager* iSamplerManager, const Config& iConfig)
    : mDevice(iDevice), mConfig(iConfig), mSampledImageSlots(iConfig.maxSampledImages),
      mStorageImageSlots(vk_utils::kMaxStorageImages) {
  NE_ASSERT(mDevice != VK_NULL_HANDLE, "Device must not be VK_NULL_HANDLE");
  NE_ASSERT(iSamplerManager != nullptr, "SamplerManager cannot be null in BindlessManager");
  NE_ASSERT(mConfig.samplerBinding != mConfig.sampledImageBinding && mConfig.samplerBinding != mConfig.storageImageBinding &&
                mConfig.sampledImageBinding != mConfig.storageImageBinding,
            "The bindless arrays need a binding each");

  const uint32_t samplerCount = static_cast<uint32_t>(iSamplerManager->getSamplers().size());

  // SamplerManager's immutable samplers, the sampled images, and the storage images. Update-after-bind, so the samplers
  // count only against the update-after-bind limits.
  std::array<VkDescriptorSetLayoutBinding, 3> bindings{};

  bindings[0].binding = mConfig.samplerBinding;
  bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
  bindings[0].descriptorCount = samplerCount;
  bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
  bindings[0].pImmutableSamplers = iSamplerManager->getSamplers().data();

  bindings[1].binding = mConfig.sampledImageBinding;
  bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
  bindings[1].descriptorCount = mConfig.maxSampledImages;
  bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
  bindings[1].pImmutableSamplers = nullptr;

  bindings[2].binding = mConfig.storageImageBinding;
  bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  bindings[2].descriptorCount = vk_utils::kMaxStorageImages;
  bindings[2].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  bindings[2].pImmutableSamplers = nullptr;

  std::array<VkDescriptorBindingFlags, 3> bindingFlags{};
  bindingFlags[0] = 0;
  bindingFlags[1] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
  bindingFlags[2] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;

  VkDescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsInfo{};
  bindingFlagsInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
  bindingFlagsInfo.bindingCount = static_cast<uint32_t>(bindingFlags.size());
  bindingFlagsInfo.pBindingFlags = bindingFlags.data();

  VkDescriptorSetLayoutCreateInfo layoutInfo{};
  layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  layoutInfo.pNext = &bindingFlagsInfo;
  layoutInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
  layoutInfo.bindingCount = static_cast<uint32_t>(bindings.size());
  layoutInfo.pBindings = bindings.data();

  VK_CHECK(vkCreateDescriptorSetLayout(mDevice, &layoutInfo, nullptr, &mDescriptorSetLayout));
  vk_utils::setDebugObjectName(mDevice, mDescriptorSetLayout, "Bindless_DescriptorSetLayout");

  std::array<VkDescriptorPoolSize, 3> poolSizes{};
  poolSizes[0].type = VK_DESCRIPTOR_TYPE_SAMPLER;
  poolSizes[0].descriptorCount = samplerCount;
  poolSizes[1].type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
  poolSizes[1].descriptorCount = mConfig.maxSampledImages;
  poolSizes[2].type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  poolSizes[2].descriptorCount = vk_utils::kMaxStorageImages;

  VkDescriptorPoolCreateInfo poolInfo{};
  poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
  poolInfo.maxSets = 1;
  poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
  poolInfo.pPoolSizes = poolSizes.data();

  VK_CHECK(vkCreateDescriptorPool(mDevice, &poolInfo, nullptr, &mDescriptorPool));
  vk_utils::setDebugObjectName(mDevice, mDescriptorPool, "Bindless_DescriptorPool");

  VkDescriptorSetAllocateInfo allocInfo{};
  allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  allocInfo.descriptorPool = mDescriptorPool;
  allocInfo.descriptorSetCount = 1;
  allocInfo.pSetLayouts = &mDescriptorSetLayout;

  VK_CHECK(vkAllocateDescriptorSets(mDevice, &allocInfo, &mDescriptorSet));
  vk_utils::setDebugObjectName(mDevice, mDescriptorSet, "Bindless_DescriptorSet");

  NE_VERBOSE("Initialized BindlessManager: %u samplers, %u max sampled images, %u max storage images", samplerCount,
             mConfig.maxSampledImages, vk_utils::kMaxStorageImages);
}

BindlessManager::~BindlessManager() {
  if (mDescriptorPool != VK_NULL_HANDLE) {
    vkDestroyDescriptorPool(mDevice, mDescriptorPool, nullptr);
    mDescriptorPool = VK_NULL_HANDLE;
    mDescriptorSet = VK_NULL_HANDLE;
  }
  if (mDescriptorSetLayout != VK_NULL_HANDLE) {
    vkDestroyDescriptorSetLayout(mDevice, mDescriptorSetLayout, nullptr);
    mDescriptorSetLayout = VK_NULL_HANDLE;
  }
  NE_VERBOSE("Destroyed BindlessManager resources");
}

uint32_t BindlessManager::registerSampledImage(VkImageView iImageView) {
  NE_ASSERT(hasFreeSampledImageSlot(), "Exceeded maximum bindless sampled images");

  const uint32_t index = mSampledImageSlots.allocate();
  updateSampledImage(index, iImageView);
  return index;
}

void BindlessManager::updateSampledImage(uint32_t iIndex, VkImageView iImageView) {
  NE_ASSERT(iImageView != VK_NULL_HANDLE, "ImageView must be valid to write to a bindless slot");
  NE_ASSERT(mSampledImageSlots.isAllocated(iIndex), "Bindless slot %u isn't registered", iIndex);
  writeImage(mConfig.sampledImageBinding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, iIndex, iImageView,
             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// The slot keeps its old descriptor, which the partially bound array allows as long as no shader reads it
void BindlessManager::releaseSampledImage(uint32_t iIndex) { mSampledImageSlots.release(iIndex); }

uint32_t BindlessManager::registerStorageImage(VkImageView iImageView) {
  NE_ASSERT(iImageView != VK_NULL_HANDLE, "ImageView must be valid to register for storage writes");
  NE_ASSERT(!mStorageImageSlots.isFull(), "Exceeded maximum bindless storage images");

  const uint32_t index = mStorageImageSlots.allocate();
  writeImage(mConfig.storageImageBinding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, index, iImageView, VK_IMAGE_LAYOUT_GENERAL);
  return index;
}

void BindlessManager::releaseStorageImage(uint32_t iIndex) { mStorageImageSlots.release(iIndex); }

void BindlessManager::writeImage(uint32_t iBinding, VkDescriptorType iType, uint32_t iIndex, VkImageView iImageView,
                                 VkImageLayout iLayout) {
  VkDescriptorImageInfo imageInfo{};
  imageInfo.imageView = iImageView;
  imageInfo.imageLayout = iLayout;

  VkWriteDescriptorSet write{};
  write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  write.dstSet = mDescriptorSet;
  write.dstBinding = iBinding;
  write.dstArrayElement = iIndex;
  write.descriptorType = iType;
  write.descriptorCount = 1;
  write.pImageInfo = &imageInfo;

  vkUpdateDescriptorSets(mDevice, 1, &write, 0, nullptr);
}

void BindlessManager::bind(VkCommandBuffer iCommandBuffer, VkPipelineLayout iPipelineLayout, VkPipelineBindPoint iBindPoint) {
  NE_ASSERT(iCommandBuffer != VK_NULL_HANDLE, "Command buffer must not be null");
  NE_ASSERT(iPipelineLayout != VK_NULL_HANDLE, "Pipeline layout must not be null");
  vkCmdBindDescriptorSets(iCommandBuffer, iBindPoint, iPipelineLayout, 0, 1, &mDescriptorSet, 0, nullptr);
}

} // namespace ne
