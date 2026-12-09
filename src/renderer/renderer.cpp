#include "renderer/renderer.h"
#include "components/camera_component.h"
#include "components/transform_component.h"
#include "core/assert.h"
#include "core/ecs.h"
#include "core/logger.h"
#include "platform/window.h"
#include "renderer/fullscreen_draw.h"
#include "renderer/gpu_types.h"
#include "renderer/imgui_manager.h"
#include "renderer/resource_manager.h"
#include "renderer/rhi/bindless_manager.h"
#include "renderer/rhi/device.h"
#include "renderer/rhi/frame_manager.h"
#include "renderer/rhi/image.h"
#include "renderer/rhi/instance.h"
#include "renderer/rhi/utils.h"
#include "renderer/scene_renderer.h"
#include "renderer/shadow_cascades.h"

#include <vulkan/utility/vk_format_utils.h>

#include <array>
#include <bit>
#include <optional>

namespace ne {

namespace {

// Draws land in iRect of the attachments: all of them, or one tile of the shadow atlas
void setViewportAndScissor(VkCommandBuffer iCommandBuffer, const VkRect2D& iRect) {
  const VkViewport viewport{
      .x = static_cast<float>(iRect.offset.x),
      .y = static_cast<float>(iRect.offset.y),
      .width = static_cast<float>(iRect.extent.width),
      .height = static_cast<float>(iRect.extent.height),
      .minDepth = 0.0f,
      .maxDepth = 1.0f,
  };
  vkCmdSetViewport(iCommandBuffer, 0, 1, &viewport);
  vkCmdSetScissor(iCommandBuffer, 0, 1, &iRect);
}

// The primary camera, copied out of the registry
struct PrimaryCamera {
  CameraComponent camera;
  Mat4 world;
};

std::optional<PrimaryCamera> findPrimaryCamera(Registry& ioRegistry) {
  std::optional<PrimaryCamera> primary;
  ioRegistry.view<TransformComponent, CameraComponent>().each(
      [&](const TransformComponent& iTransform, const CameraComponent& iCamera) {
        if (iCamera.primary) {
          NE_ASSERT(!primary, "At most one camera may be primary");
          primary = PrimaryCamera{.camera = iCamera, .world = iTransform.getWorldMatrix()};
        }
      });
  return primary;
}

SceneView makeCameraView(const PrimaryCamera& iPrimary, float iAspectRatio, gpu::DebugView iDebugView) {
  const Mat4& world = iPrimary.world;
  // Orthographic rays are parallel, as if the eye were infinitely far behind the camera
  const Vec3 forward = world[0].xyz().getSafeNormal();
  const bool isOrthographic = iPrimary.camera.projectionType == CameraComponent::ProjectionType::Orthographic;
  return SceneView{
      .viewProj = iPrimary.camera.getViewProjectionMatrix(world, iAspectRatio),
      .eye = isOrthographic ? Vec4(-forward, 0.0f) : Vec4(world[3].xyz(), 1.0f),
      .exposure = iPrimary.camera.getExposure(),
      .debugView = iDebugView,
  };
}

// The most samples, up to iRequested, that the scene targets support: a color and a depth attachment, and a color image
// the resolve samples. Vulkan guarantees 1 and 4 for all three.
VkSampleCountFlagBits findMsaaSamples(const VkPhysicalDeviceLimits& iLimits, uint32_t iRequested) {
  NE_ASSERT(std::has_single_bit(iRequested), "MSAA samples must be a power of 2, not {}", iRequested);
  const VkSampleCountFlags supported =
      iLimits.framebufferColorSampleCounts & iLimits.framebufferDepthSampleCounts & iLimits.sampledImageColorSampleCounts;
  uint32_t samples = iRequested;
  while (samples > 1 && (supported & samples) == 0) {
    samples >>= 1;
  }
  return static_cast<VkSampleCountFlagBits>(samples);
}

// The Cascades view is the lit image tinted, so it keeps the curve; the channel views show their values as they are
bool appliesToneCurve(gpu::DebugView iDebugView) {
  return iDebugView == gpu::DebugView::Lit || iDebugView == gpu::DebugView::Cascades;
}

} // namespace

Renderer::Renderer(Window* iWindow, const Config& iConfig) : mWindow(iWindow) {
  NE_ASSERT(mWindow);

  Instance::Config instanceConfig{
      .appName = iConfig.appName,
      .requiredExtensions = mWindow->getRequiredInstanceExtensions(),
  };
  mInstance = std::make_unique<Instance>(instanceConfig);

  VK_CHECK(mWindow->createSurface(mInstance->getInstance()));

  Device::Config deviceConfig{
      .surface = mWindow->getSurface(),
  };
  mDevice = std::make_unique<Device>(mInstance.get(), deviceConfig);

  mFrameManager = std::make_unique<FrameManager>(mDevice.get(), mWindow);

  mResourceManager = std::make_unique<ResourceManager>(mDevice.get());

  mImGuiManager = std::make_unique<ImGuiManager>(mWindow, mInstance.get(), mDevice.get(), mFrameManager.get());

  mMsaaSamples = findMsaaSamples(mDevice->getPhysicalDeviceProperties().limits, iConfig.msaaSamples);
  if (static_cast<uint32_t>(mMsaaSamples) != iConfig.msaaSamples) {
    NE_WARN("Renderer: {} MSAA samples unsupported; using {}", iConfig.msaaSamples, static_cast<uint32_t>(mMsaaSamples));
  }

  // SceneRenderer's pipelines draw into the scene targets, so they share these formats and sample count
  mDepthFormat = mDevice->findDepthFormat();
  mSceneRenderer =
      std::make_unique<SceneRenderer>(mDevice.get(), mResourceManager.get(), kSceneColorFormat, mDepthFormat, mMsaaSamples);
  const VkPipelineLayout pipelineLayout = mResourceManager->getPipelineLayout();
  if (mMsaaSamples != VK_SAMPLE_COUNT_1_BIT) {
    mMsaaResolve = std::make_unique<FullscreenDraw>(
        mDevice.get(), pipelineLayout,
        FullscreenDraw::Config{.shader = "msaa_resolve", .debugName = "MsaaResolve", .colorFormat = kSceneColorFormat});
  }

  const VkFormat swapchainFormat = mFrameManager->getColorFormat();
  mTonemap = std::make_unique<FullscreenDraw>(
      mDevice.get(), pipelineLayout,
      FullscreenDraw::Config{.shader = "tonemap", .debugName = "Tonemap", .colorFormat = swapchainFormat});
  mEncodeSrgb = !vkuFormatIsSRGB(swapchainFormat);

  createTargets(mFrameManager->getExtent());
  BindlessManager& bindless = *mResourceManager->getBindlessManager();
  mSceneColorTextureIndex = bindless.registerSampledImage(mSceneColorImage->getImageView());
  if (mSceneColorMsaaImage) {
    mSceneColorMsaaTextureIndex = bindless.registerSampledImage(mSceneColorMsaaImage->getImageView());
  }

  // The shadow pipelines draw into it too, so it takes the depth format; its size is fixed, so its slot is written once
  Image::Config shadowAtlasConfig{
      .width = ShadowCascades::kAtlasSize,
      .height = ShadowCascades::kAtlasSize,
      .format = mDepthFormat,
      .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .debugName = "Shadow_Atlas",
  };
  mShadowAtlas = std::make_unique<Image>(mDevice.get(), shadowAtlasConfig);
  mShadowAtlasTextureIndex = mResourceManager->getBindlessManager()->registerSampledImage(mShadowAtlas->getImageView());
}

Renderer::~Renderer() {
  // Reverse order of creation
  mShadowAtlas.reset();
  mSceneDepthImage.reset();
  mSceneColorMsaaImage.reset();
  mSceneColorImage.reset();
  mTonemap.reset();
  mMsaaResolve.reset();
  mSceneRenderer.reset();
  mImGuiManager.reset();
  mResourceManager.reset();
  mFrameManager.reset();
  mDevice.reset();

  mWindow->destroySurface(mInstance->getInstance());

  mInstance.reset();
}

void Renderer::render(Registry& ioRegistry) {
  // Everything created since the last frame reaches the GPU before this frame's draws read it
  mResourceManager->flushUploads();

  // Checked before beginFrame, so the wait for idle never happens while a frame is recording
  const VkExtent2D extent = mFrameManager->getExtent();
  if (extent.width != mSceneColorImage->getConfig().width || extent.height != mSceneColorImage->getConfig().height) {
    mDevice->waitIdle(); // No submitted frame may still read the slots of the images replaced here
    createTargets(extent);
    BindlessManager& bindless = *mResourceManager->getBindlessManager();
    bindless.updateSampledImage(mSceneColorTextureIndex, mSceneColorImage->getImageView());
    if (mSceneColorMsaaImage) {
      bindless.updateSampledImage(mSceneColorMsaaTextureIndex, mSceneColorMsaaImage->getImageView());
    }
    NE_VERBOSE("Renderer: Scene targets resized to {}x{}", extent.width, extent.height);
  }

  // CPU-only work, so it runs before beginFrame's fence wait
  std::optional<SceneView> cameraView;
  std::optional<ShadowCascades> cascades;
  if (const std::optional<PrimaryCamera> primary = findPrimaryCamera(ioRegistry)) {
    const float aspectRatio = static_cast<float>(extent.width) / static_cast<float>(extent.height);
    cameraView = makeCameraView(*primary, aspectRatio, mDebugView);
    mSceneRenderer->prepare(ioRegistry, *cameraView);

    // The cascades follow the camera, so they're computed every frame
    if (const std::optional<SceneRenderer::ShadowLight>& shadowLight = mSceneRenderer->getShadowLight()) {
      cascades = ShadowCascades::compute(primary->camera, primary->world, aspectRatio, shadowLight->world);
    }
  }

  VkCommandBuffer commandBuffer = mFrameManager->beginFrame();
  if (commandBuffer == VK_NULL_HANDLE) {
    return;
  }

  // One layout for every graphics pipeline, so the set stays bound across passes
  mResourceManager->getBindlessManager()->bind(commandBuffer, mResourceManager->getPipelineLayout());

  if (cameraView) {
    UploadAllocator& uploadAllocator = *mFrameManager->getUploadAllocator();
    mSceneRenderer->upload(uploadAllocator);
    if (cascades) {
      const gpu::ShadowData shadowData = cascades->makeShadowData(mShadowAtlasTextureIndex);
      cameraView->shadows = uploadAllocator.upload(&shadowData, sizeof(gpu::ShadowData)).address;
      recordShadowPass(commandBuffer, *cascades);
    }
  }

  recordScenePass(commandBuffer, extent, cameraView ? &*cameraView : nullptr);
  if (mSceneColorMsaaImage) {
    recordResolvePass(commandBuffer, extent);
  }
  recordSwapchainPass(commandBuffer, extent);

  mFrameManager->endFrame();
}

void Renderer::waitIdle() const { mDevice->waitIdle(); }

void Renderer::recordShadowPass(VkCommandBuffer iCommandBuffer, const ShadowCascades& iCascades) {
  mShadowAtlas->transition(iCommandBuffer, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                           VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                           VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT);

  // Every cascade draws into its own tile, so one clear covers them all
  VkRenderingAttachmentInfo depthAttachmentInfo{};
  depthAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
  depthAttachmentInfo.imageView = mShadowAtlas->getImageView();
  depthAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  depthAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  depthAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  depthAttachmentInfo.clearValue.depthStencil = {0.0f, 0}; // Reverse-Z: 0 is the far plane

  VkRenderingInfo renderingInfo{};
  renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
  renderingInfo.renderArea = {.offset = {0, 0}, .extent = {ShadowCascades::kAtlasSize, ShadowCascades::kAtlasSize}};
  renderingInfo.layerCount = 1;
  renderingInfo.pDepthAttachment = &depthAttachmentInfo;

  vkCmdBeginRendering(iCommandBuffer, &renderingInfo);
  for (uint32_t i = 0; i < ShadowCascades::kCount; ++i) {
    setViewportAndScissor(iCommandBuffer, ShadowCascades::getTile(i));
    const SceneView cascadeView{.kind = SceneView::Kind::Shadow, .viewProj = iCascades.viewProj[i]};
    mSceneRenderer->recordView(iCommandBuffer, *mFrameManager->getUploadAllocator(), cascadeView);
  }
  vkCmdEndRendering(iCommandBuffer);
}

void Renderer::recordScenePass(VkCommandBuffer iCommandBuffer, VkExtent2D iExtent, const SceneView* iCameraView) {
  Image& colorImage = mSceneColorMsaaImage ? *mSceneColorMsaaImage : *mSceneColorImage;

  // The shadow atlas, when this frame drew it, turns readable in the same batch
  std::array<VkImageMemoryBarrier2, 3> barriers{};
  size_t barrierCount = 0;
  barriers[barrierCount++] = colorImage.transitionBarrier(
      VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
  barriers[barrierCount++] = mSceneDepthImage->transitionBarrier(
      VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
      VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT);
  if (iCameraView && iCameraView->shadows != 0) {
    barriers[barrierCount++] = mShadowAtlas->transitionBarrier(
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
  }
  vk_utils::pipelineBarrier(iCommandBuffer, {barriers.data(), barrierCount});

  VkRenderingAttachmentInfo colorAttachmentInfo{};
  colorAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
  colorAttachmentInfo.imageView = colorImage.getImageView();
  colorAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  colorAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  colorAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  colorAttachmentInfo.clearValue = {0.1f, 0.1f, 0.1f, 1.0f};

  VkRenderingAttachmentInfo depthAttachmentInfo{};
  depthAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
  depthAttachmentInfo.imageView = mSceneDepthImage->getImageView();
  depthAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  depthAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  depthAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  depthAttachmentInfo.clearValue.depthStencil = {0.0f, 0}; // Reverse-Z: 0 is the far plane

  VkRenderingInfo renderingInfo{};
  renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
  renderingInfo.renderArea = {.offset = {0, 0}, .extent = iExtent};
  renderingInfo.layerCount = 1;
  renderingInfo.colorAttachmentCount = 1;
  renderingInfo.pColorAttachments = &colorAttachmentInfo;
  renderingInfo.pDepthAttachment = &depthAttachmentInfo;

  vkCmdBeginRendering(iCommandBuffer, &renderingInfo);
  if (iCameraView) {
    setViewportAndScissor(iCommandBuffer, renderingInfo.renderArea);
    mSceneRenderer->recordView(iCommandBuffer, *mFrameManager->getUploadAllocator(), *iCameraView);
  }
  vkCmdEndRendering(iCommandBuffer);
}

void Renderer::recordResolvePass(VkCommandBuffer iCommandBuffer, VkExtent2D iExtent) {
  const std::array barriers{
      mSceneColorMsaaImage->transitionBarrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT),
      mSceneColorImage->transitionBarrier(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                     VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT),
  };
  vk_utils::pipelineBarrier(iCommandBuffer, barriers);

  // The resolve writes every pixel, so the old contents are discarded
  VkRenderingAttachmentInfo colorAttachmentInfo{};
  colorAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
  colorAttachmentInfo.imageView = mSceneColorImage->getImageView();
  colorAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  colorAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  colorAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

  VkRenderingInfo renderingInfo{};
  renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
  renderingInfo.renderArea = {.offset = {0, 0}, .extent = iExtent};
  renderingInfo.layerCount = 1;
  renderingInfo.colorAttachmentCount = 1;
  renderingInfo.pColorAttachments = &colorAttachmentInfo;

  vkCmdBeginRendering(iCommandBuffer, &renderingInfo);
  setViewportAndScissor(iCommandBuffer, renderingInfo.renderArea);
  const gpu::ResolvePushConstants constants{
      .msaaTexture = mSceneColorMsaaTextureIndex,
      .sampleCount = static_cast<uint32_t>(mMsaaSamples),
      // The weights stand in for the tone curve, so the views without it average plainly
      .weighted = appliesToneCurve(mDebugView) ? 1u : 0u,
  };
  mMsaaResolve->record(iCommandBuffer, &constants, sizeof(constants));
  vkCmdEndRendering(iCommandBuffer);
}

void Renderer::recordSwapchainPass(VkCommandBuffer iCommandBuffer, VkExtent2D iExtent) {
  // Swapchain images aren't Images, so their barriers are written by hand. The tonemap writes every pixel, so the old
  // contents are discarded.
  const VkImage swapchainImage = mFrameManager->getActiveImage();
  const VkImageSubresourceRange colorSubresourceRange{
      .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
      .baseMipLevel = 0,
      .levelCount = 1,
      .baseArrayLayer = 0,
      .layerCount = 1,
  };
  const std::array barriers{
      mSceneColorImage->transitionBarrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT),
      vk_utils::makeImageBarrier(swapchainImage, colorSubresourceRange, VK_IMAGE_LAYOUT_UNDEFINED,
                                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_2_NONE,
                                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                 FrameManager::kImageAcquiredStage, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT),
  };
  vk_utils::pipelineBarrier(iCommandBuffer, barriers);

  VkRenderingAttachmentInfo colorAttachmentInfo{};
  colorAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
  colorAttachmentInfo.imageView = mFrameManager->getActiveImageView();
  colorAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  colorAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  colorAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

  VkRenderingInfo renderingInfo{};
  renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
  renderingInfo.renderArea = {.offset = {0, 0}, .extent = iExtent};
  renderingInfo.layerCount = 1;
  renderingInfo.colorAttachmentCount = 1;
  renderingInfo.pColorAttachments = &colorAttachmentInfo;

  vkCmdBeginRendering(iCommandBuffer, &renderingInfo);
  setViewportAndScissor(iCommandBuffer, renderingInfo.renderArea);
  const gpu::TonemapPushConstants constants{
      .hdrTexture = mSceneColorTextureIndex,
      .encodeSrgb = mEncodeSrgb ? 1u : 0u,
      .applyCurve = appliesToneCurve(mDebugView) ? 1u : 0u,
  };
  mTonemap->record(iCommandBuffer, &constants, sizeof(constants));
  mImGuiManager->draw(iCommandBuffer);
  vkCmdEndRendering(iCommandBuffer);

  vk_utils::transitionImageLayout(iCommandBuffer, swapchainImage, colorSubresourceRange, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                  VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_NONE,
                                  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT);
}

void Renderer::createTargets(VkExtent2D iExtent) {
  Image::Config colorConfig{
      .width = iExtent.width,
      .height = iExtent.height,
      .format = kSceneColorFormat,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
      .debugName = "Scene_Color",
  };
  mSceneColorImage = std::make_unique<Image>(mDevice.get(), colorConfig);

  if (mMsaaSamples != VK_SAMPLE_COUNT_1_BIT) {
    Image::Config msaaColorConfig = colorConfig;
    msaaColorConfig.samples = mMsaaSamples;
    msaaColorConfig.debugName = "Scene_Color_Msaa";
    mSceneColorMsaaImage = std::make_unique<Image>(mDevice.get(), msaaColorConfig);
  }

  Image::Config depthConfig{
      .width = iExtent.width,
      .height = iExtent.height,
      .format = mDepthFormat,
      .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
      .samples = mMsaaSamples,
      .debugName = "Scene_Depth",
  };
  mSceneDepthImage = std::make_unique<Image>(mDevice.get(), depthConfig);
}

} // namespace ne
