#include "renderer/environment_baker.h"
#include "components/environment_component.h"
#include "core/assert.h"
#include "core/image_data.h"
#include "core/logger.h"
#include "renderer/env_brdf.h"
#include "renderer/gpu_types.h"
#include "renderer/resource_manager.h"
#include "renderer/rhi/bindless_manager.h"
#include "renderer/rhi/device.h"
#include "renderer/rhi/image.h"
#include "renderer/rhi/pipeline.h"
#include "renderer/rhi/sampler_manager.h"

namespace ne {

namespace {

constexpr VkFormat kCubemapFormat = VK_FORMAT_R16G16B16A16_SFLOAT; // As bindless.slang declares gStorageCubes

} // namespace

EnvironmentBaker::EnvironmentBaker(Device* iDevice, ResourceManager* iResourceManager)
    : mDevice(iDevice), mResourceManager(iResourceManager) {
  NE_ASSERT(mDevice && mResourceManager);

  mEquirectToCube = std::make_unique<ComputePipeline>(mDevice->getDevice(),
                                                      ComputePipeline::Config{.shader = "equirect_to_cube",
                                                                              .debugName = "EquirectToCube",
                                                                              .layout = mResourceManager->getPipelineLayout()});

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
  if (!bindless.hasFreeSampledImageSlot()) {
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
      .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .cube = true,
      .debugName = iDebugName,
  };
  auto cube = std::make_unique<Image>(mDevice, cubeConfig);

  const uint32_t storageCube = bindless.registerStorageImage(cube->getStorageView(0));
  VkCommandBuffer commandBuffer = mDevice->beginOneTimeCommand();
  bindless.bind(commandBuffer, mResourceManager->getPipelineLayout(), VK_PIPELINE_BIND_POINT_COMPUTE);
  cube->transition(commandBuffer, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
  mEquirectToCube->bind(commandBuffer);
  const gpu::EquirectToCubePushConstants constants{
      .equirectTexture = equirectTexture,
      .storageCube = storageCube,
      .faceSize = faceSize,
  };
  gpu::pushConstants(commandBuffer, mEquirectToCube->getPipelineLayout(), &constants, sizeof(constants));
  const uint32_t groupCount = (faceSize + gpu::kBakeGroupSize - 1) / gpu::kBakeGroupSize;
  vkCmdDispatch(commandBuffer, groupCount, groupCount, 6); // One layer of workgroups per face
  cube->transition(commandBuffer, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
  mDevice->endOneTimeCommand(commandBuffer);
  // The GPU is done with both. The flat map goes before the cube registers, so one free slot is enough for the two.
  bindless.releaseStorageImage(storageCube);
  mResourceManager->destroyTexture(equirectIndex);

  const uint32_t cubeIndex = bindless.registerSampledImage(cube->getImageView());
  NE_VERBOSE("EnvironmentBaker: Environment map '%s' baked from %ux%u into a %ux%u cube", iDebugName.c_str(), iEquirect.width,
             iEquirect.height, faceSize, faceSize);
  mCubemaps.push_back(std::move(cube));
  return cubeIndex;
}

} // namespace ne
