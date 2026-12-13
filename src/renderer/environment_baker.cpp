#include "renderer/environment_baker.h"
#include "components/environment_component.h"
#include "core/assert.h"
#include "core/image_data.h"
#include "core/logger.h"
#include "renderer/env_brdf.h"
#include "renderer/fullscreen_draw.h"
#include "renderer/gpu_types.h"
#include "renderer/resource_manager.h"
#include "renderer/rhi/bindless_manager.h"
#include "renderer/rhi/device.h"
#include "renderer/rhi/image.h"
#include "renderer/rhi/sampler_manager.h"
#include "renderer/rhi/utils.h"

namespace ne {

EnvironmentBaker::EnvironmentBaker(Device* iDevice, ResourceManager* iResourceManager)
    : mDevice(iDevice), mResourceManager(iResourceManager) {
  NE_ASSERT(mDevice && mResourceManager);

  mEquirectToCube = std::make_unique<FullscreenDraw>(
      mDevice, mResourceManager->getPipelineLayout(),
      FullscreenDraw::Config{.shader = "equirect_to_cube", .debugName = "EquirectToCube", .colorFormat = kCubemapFormat});

  // Clamped, so the table's edge texels hold up to NdotV = 1 and roughness = 1
  const uint32_t brdfSampler = SamplerManager::getTextureSamplerIndex(
      {.filter = TextureFilter::Linear, .wrapU = TextureWrap::Clamp, .wrapV = TextureWrap::Clamp});
  mBrdfTable = gpu::packTexture(mResourceManager->createTexture(buildBrdfTable(), "EnvBrdf_Table"), brdfSampler);
}

EnvironmentBaker::~EnvironmentBaker() = default;

uint32_t EnvironmentBaker::bakeCubemap(const ImageData& iEquirect, const std::string& iDebugName) {
  if (iEquirect.channelType != ImageData::ChannelType::Float16 || iEquirect.channels != 4 || iEquirect.width < 4) {
    NE_ERROR("EnvironmentBaker: Environment map '%s' must be half-float RGBA and at least 4 texels wide; drawing no sky",
             iDebugName.c_str());
    return EnvironmentComponent::kNoMap;
  }
  BindlessManager& bindless = *mResourceManager->getBindlessManager();
  if (bindless.isFull()) {
    NE_ERROR("EnvironmentBaker: Environment map '%s' has no bindless slot left; drawing no sky", iDebugName.c_str());
    return EnvironmentComponent::kNoMap;
  }

  // The bake reads the map from its own slot, so its upload finishes first. Its u wraps around at the map's left and
  // right edges, and its v stops at the poles.
  const uint32_t equirectIndex = mResourceManager->createTexture(iEquirect, iDebugName + "_Equirect");
  const uint32_t equirectTexture = gpu::packTexture(
      equirectIndex, SamplerManager::getTextureSamplerIndex({.wrapU = TextureWrap::Repeat, .wrapV = TextureWrap::Clamp}));
  mResourceManager->flushUploads();

  // A face spans 90 degrees of the map's 360, so a quarter of its width keeps the map's detail at the horizon
  const uint32_t faceSize = iEquirect.width / 4;
  Image::Config cubeConfig{
      .width = faceSize,
      .height = faceSize,
      .format = kCubemapFormat,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .cube = true,
      .debugName = iDebugName,
  };
  auto cube = std::make_unique<Image>(mDevice, cubeConfig);

  // One pass per face; the faces are separate layers, so the passes need no barriers between them
  VkCommandBuffer commandBuffer = mDevice->beginOneTimeCommand();
  bindless.bind(commandBuffer, mResourceManager->getPipelineLayout());
  cube->transition(commandBuffer, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
  const VkRect2D faceRect{.offset = {0, 0}, .extent = {faceSize, faceSize}};
  for (uint32_t face = 0; face < 6; ++face) {
    // The bake writes every texel, so the old contents are discarded
    VkRenderingAttachmentInfo colorAttachmentInfo{};
    colorAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAttachmentInfo.imageView = cube->getFaceView(face);
    colorAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    VkRenderingInfo renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    renderingInfo.renderArea = faceRect;
    renderingInfo.layerCount = 1;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachments = &colorAttachmentInfo;

    vkCmdBeginRendering(commandBuffer, &renderingInfo);
    vk_utils::setViewportAndScissor(commandBuffer, faceRect);
    const gpu::EquirectToCubePushConstants constants{
        .equirectTexture = equirectTexture,
        .face = face,
        .faceSize = faceSize,
    };
    mEquirectToCube->record(commandBuffer, &constants, sizeof(constants));
    vkCmdEndRendering(commandBuffer);
  }
  cube->transition(commandBuffer, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
  mDevice->endOneTimeCommand(commandBuffer);
  // The GPU is done with the flat map; freed before the cube registers, so one free slot is enough for both
  mResourceManager->destroyTexture(equirectIndex);

  const uint32_t cubeIndex = bindless.registerSampledImage(cube->getImageView());
  NE_VERBOSE("EnvironmentBaker: Environment map '%s' baked from %ux%u into a %ux%u cube", iDebugName.c_str(), iEquirect.width,
             iEquirect.height, faceSize, faceSize);
  mCubemaps.push_back(std::move(cube));
  return cubeIndex;
}

} // namespace ne
