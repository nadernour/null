#include "renderer/rhi/image.h"
#include "core/assert.h"
#include "core/format.h"
#include "core/logger.h"
#include "renderer/rhi/device.h"
#include "renderer/rhi/memory_allocator.h"
#include "renderer/rhi/utils.h"

namespace ne {

Image::Image(Device* iDevice, const Config& iConfig) : mDevice(iDevice), mConfig(iConfig) {
  NE_ASSERT(mConfig.width > 0 && mConfig.height > 0, "Image dimensions must be greater than 0");
  NE_ASSERT(!mConfig.cube || mConfig.width == mConfig.height, "A cube's faces must be square");
  const uint32_t layerCount = mConfig.cube ? 6 : 1;

  VkImageCreateInfo imageInfo{};
  imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.flags = mConfig.cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
  imageInfo.imageType = VK_IMAGE_TYPE_2D;
  imageInfo.extent.width = mConfig.width;
  imageInfo.extent.height = mConfig.height;
  imageInfo.extent.depth = 1;
  imageInfo.mipLevels = mConfig.mipLevels;
  imageInfo.arrayLayers = layerCount;
  imageInfo.format = mConfig.format;
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage = mConfig.usage;
  imageInfo.samples = mConfig.samples;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  const MemoryAllocator::ImageAllocation allocation = mDevice->getMemoryAllocator()->createImage(imageInfo, mConfig.debugName);
  mImage = allocation.image;
  mAllocation = allocation.allocation;

  VkImageAspectFlags aspectMask = mConfig.aspectMask != 0 ? mConfig.aspectMask : vk_utils::deduceAspectFlags(mConfig.format);

  VkImageViewCreateInfo viewInfo{};
  viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  viewInfo.image = mImage;
  viewInfo.viewType = mConfig.cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
  viewInfo.format = mConfig.format;
  viewInfo.subresourceRange.aspectMask = aspectMask;
  viewInfo.subresourceRange.baseMipLevel = 0;
  viewInfo.subresourceRange.levelCount = mConfig.mipLevels;
  viewInfo.subresourceRange.baseArrayLayer = 0;
  viewInfo.subresourceRange.layerCount = layerCount;
  mSubresourceRange = viewInfo.subresourceRange;

  VK_CHECK(vkCreateImageView(mDevice->getDevice(), &viewInfo, nullptr, &mImageView));

  if (mConfig.cube) {
    VkImageViewCreateInfo faceViewInfo = viewInfo;
    faceViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    faceViewInfo.subresourceRange.levelCount = 1;
    faceViewInfo.subresourceRange.layerCount = 1;
    for (uint32_t face = 0; face < layerCount; ++face) {
      faceViewInfo.subresourceRange.baseArrayLayer = face;
      VK_CHECK(vkCreateImageView(mDevice->getDevice(), &faceViewInfo, nullptr, &mFaceViews[face]));
    }
  }

  mCurrentLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  mCurrentAccessMask = VK_ACCESS_2_NONE;
  mCurrentStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

  if (!mConfig.debugName.empty()) {
    vk_utils::setDebugObjectName(mDevice->getDevice(), mImage, mConfig.debugName);
    vk_utils::setDebugObjectName(mDevice->getDevice(), mImageView, mConfig.debugName + "_View");
    for (uint32_t face = 0; face < 6 && mFaceViews[face] != VK_NULL_HANDLE; ++face) {
      vk_utils::setDebugObjectName(mDevice->getDevice(), mFaceViews[face],
                                   ne::format("%s_Face%u", mConfig.debugName.c_str(), face));
    }
  }

  NE_VERBOSE("Allocated Image%s: Extent %ux%u%s | Format: %s | Samples: %u",
             (mConfig.debugName.empty() ? "" : ne::format(" '%s'", mConfig.debugName.c_str())).c_str(), mConfig.width,
             mConfig.height, mConfig.cube ? " x 6 (cube)" : "", string_VkFormat(mConfig.format),
             static_cast<uint32_t>(mConfig.samples));
}

Image::~Image() {
  for (VkImageView faceView : mFaceViews) {
    vkDestroyImageView(mDevice->getDevice(), faceView, nullptr); // A non-cube's are null, which this ignores
  }
  vkDestroyImageView(mDevice->getDevice(), mImageView, nullptr);
  mDevice->getMemoryAllocator()->destroyImage(mImage, mAllocation);
}

VkImageMemoryBarrier2 Image::transitionBarrier(VkImageLayout iNewLayout, VkAccessFlags2 iDstAccessMask,
                                               VkPipelineStageFlags2 iDstStageMask) {
  const VkImageMemoryBarrier2 barrier = vk_utils::makeImageBarrier(mImage, mSubresourceRange, mCurrentLayout, iNewLayout,
                                                                   mCurrentAccessMask, iDstAccessMask, mCurrentStageMask,
                                                                   iDstStageMask);
  mCurrentLayout = iNewLayout;
  mCurrentAccessMask = iDstAccessMask;
  mCurrentStageMask = iDstStageMask;
  return barrier;
}

void Image::transition(VkCommandBuffer iCommandBuffer, VkImageLayout iNewLayout, VkAccessFlags2 iDstAccessMask,
                       VkPipelineStageFlags2 iDstStageMask) {
  const VkImageMemoryBarrier2 barrier = transitionBarrier(iNewLayout, iDstAccessMask, iDstStageMask);
  vk_utils::pipelineBarrier(iCommandBuffer, {&barrier, 1});
}

} // namespace ne
