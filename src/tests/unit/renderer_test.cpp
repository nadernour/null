#ifndef NE_BUILD_SHIPPING

#include "tests/test_runner.h"
#include "apps/application.h"
#include "components/environment_component.h"
#include "components/light_component.h"
#include "components/mesh_component.h"
#include "components/transform_component.h"
#include "core/ecs.h"
#include "core/image_data.h"
#include "core/material_data.h"
#include "core/math/math_utils.h"
#include "core/mesh_utils.h"
#include "platform/window.h"
#include "renderer/gpu_types.h"
#include "renderer/renderer.h"
#include "renderer/resource_manager.h"
#include "renderer/rhi/bindless_manager.h"
#include "renderer/rhi/utils.h"

#include <GLFW/glfw3.h>

#include <array>
#include <cstring>
#include <utility>

namespace ne::test {

// In CI this runs the whole frame on lavapipe under synchronization validation; Debug builds abort at exit on any error
NE_TEST_CASE("renderer", "Frames Render Through Scene, Tonemap, And UI") {
  ioContext.app->runForFrames(3);
  NE_TEST_ASSERT(!ioContext.app->getWindow()->shouldClose(), "The window stayed open, so all three frames ran.");
}

// Vulkan guarantees 4 samples for the scene targets, so the default request never falls back; every other test renders
// through the multisampled targets and the resolve
NE_TEST_CASE("renderer", "The Scene Renders With 4x MSAA By Default") {
  NE_TEST_ASSERT(ioContext.app->getRenderer()->getMsaaSamples() == VK_SAMPLE_COUNT_4_BIT,
                 "The renderer kept the 4 samples requested.");
}

// A tiling window manager may ignore the resize; under CI's Xvfb it happens
NE_TEST_CASE("renderer", "A Resize Keeps The Scene Targets' Bindless Slots") {
  const BindlessManager& bindless = *ioContext.app->getResourceManager()->getBindlessManager();
  const uint32_t registeredBefore = bindless.getRegisteredSampledImageCount();
  Window& window = *ioContext.app->getWindow();
  int32_t width = 0, height = 0;
  window.getWindowSize(&width, &height);

  glfwSetWindowSize(window.getGLFWwindow(), 640, 480);
  ioContext.app->runForFrames(3);
  glfwSetWindowSize(window.getGLFWwindow(), width, height);
  ioContext.app->runForFrames(3);

  NE_TEST_ASSERT(bindless.getRegisteredSampledImageCount() == registeredBefore,
                 "Resizing reuses the scene color's and the multisampled color's bindless slots instead of taking new ones.");
}

// More instance data than one upload block holds: it gets a block of its own, and the indirect commands after it start
// another. Debug builds abort on an upload overflow.
NE_TEST_CASE("renderer", "A Frame's Uploads Can Outgrow One Block") {
  ResourceManager& resources = *ioContext.app->getResourceManager();
  Registry& registry = *ioContext.app->getRegistry();
  std::shared_ptr<Mesh> cube = resources.createMesh(mesh_utils::createBoxMeshData());
  std::shared_ptr<Material> material = resources.getDefaultMaterial();

  // Behind BasicApp's camera (at x = -4, looking along +X), so the cubes are clipped and lavapipe stays fast
  std::vector<Entity> entities(vk_utils::kUploadBlockSize / sizeof(gpu::InstanceData) + 1);
  for (Entity& entity : entities) {
    entity = registry.createEntity();
    registry.addComponent<TransformComponent>(entity, Transform(Vec3(-100.0f, 0.0f, 0.0f)));
    registry.addComponent<MeshComponent>(entity, cube, std::vector{material});
  }

  // Both frames in flight add blocks, then the third frame reuses the first frame's
  ioContext.app->runForFrames(3);
  for (Entity entity : entities) {
    registry.destroyEntity(entity);
  }

  NE_TEST_ASSERT(!ioContext.app->getWindow()->shouldClose(), "The window stayed open, so all three frames ran.");
}

// One half-transparent cube per alpha mode, sidedness, and winding, in front of BasicApp's camera, so every scene pipeline
// draws with both cull modes and both front faces, and BasicApp's sun draws the opaque and masked ones through both shadow
// pipelines. Catches, for example, a draw before its dynamic cull mode or front face is set.
NE_TEST_CASE("renderer", "Frames Render Every Alpha Mode, Sidedness, And Winding") {
  ResourceManager& resources = *ioContext.app->getResourceManager();
  Registry& registry = *ioContext.app->getRegistry();
  std::shared_ptr<Mesh> cube = resources.createMesh(mesh_utils::createBoxMeshData(Vec3(0.15f)));

  std::vector<Entity> entities;
  for (AlphaMode alphaMode : {AlphaMode::Opaque, AlphaMode::Mask, AlphaMode::Blend}) {
    for (bool doubleSided : {false, true}) {
      std::shared_ptr<Material> material = resources.createMaterial(MaterialData{
          .name = "Variant",
          .params = {.baseColor = LinearColor{1.0f, 1.0f, 1.0f, 0.5f}, .alphaMode = alphaMode, .doubleSided = doubleSided}});

      for (bool mirrored : {false, true}) {
        Entity entity = registry.createEntity();
        const float y = -0.55f + 0.1f * static_cast<float>(entities.size());
        const Vec3 scale(1.0f, mirrored ? -0.5f : 0.5f, 1.0f);
        registry.addComponent<TransformComponent>(entity, Transform(Vec3(-2.0f, y, 0.0f), Quat::Identity, scale));
        registry.addComponent<MeshComponent>(entity, cube, std::vector{material});
        entities.push_back(entity);
      }
    }
  }

  ioContext.app->runForFrames(3);
  for (Entity entity : entities) {
    registry.destroyEntity(entity);
  }

  NE_TEST_ASSERT(!ioContext.app->getWindow()->shouldClose(), "The window stayed open, so all three frames ran.");
}

// A directional light, a point light with and one without a range, and a spot light, between the camera and the cubes
// and aimed at them
NE_TEST_CASE("renderer", "Frames Render Every Light Type") {
  Registry& registry = *ioContext.app->getRegistry();
  const std::array lights{
      LightComponent{.type = LightComponent::Type::Directional, .intensity = 500.0f},
      LightComponent{.type = LightComponent::Type::Point, .intensity = 50.0f},
      LightComponent{.type = LightComponent::Type::Point, .intensity = 50.0f, .range = 3.0f},
      LightComponent{.type = LightComponent::Type::Spot, .intensity = 500.0f, .innerConeAngle = 0.2f, .outerConeAngle = 0.4f},
  };

  std::vector<Entity> entities;
  for (const LightComponent& light : lights) {
    Entity entity = registry.createEntity();
    registry.addComponent<TransformComponent>(entity, Transform(Vec3(-2.0f, 0.0f, 0.5f)));
    registry.addComponent<LightComponent>(entity, light);
    entities.push_back(entity);
  }

  ioContext.app->runForFrames(3);
  for (Entity entity : entities) {
    registry.destroyEntity(entity);
  }

  NE_TEST_ASSERT(!ioContext.app->getWindow()->shouldClose(), "The window stayed open, so all three frames ran.");
}

// BasicApp always has a sun and a sky, so only this test renders frames without a light buffer: its address stays 0, and
// the shader's light loop never reads it
NE_TEST_CASE("renderer", "Frames Render Without Lights Or An Environment") {
  Registry& registry = *ioContext.app->getRegistry();
  std::vector<std::pair<Entity, LightComponent>> lights;
  registry.view<LightComponent>().each([&](Entity iEntity, const LightComponent& iLight) { lights.emplace_back(iEntity, iLight); });
  std::vector<std::pair<Entity, EnvironmentComponent>> environments;
  registry.view<EnvironmentComponent>().each(
      [&](Entity iEntity, const EnvironmentComponent& iEnvironment) { environments.emplace_back(iEntity, iEnvironment); });
  NE_TEST_ASSERT(!lights.empty() && !environments.empty(), "BasicApp has a sun and an environment to remove.");

  for (const auto& [entity, light] : lights) {
    registry.removeComponent<LightComponent>(entity);
  }
  for (const auto& [entity, environment] : environments) {
    registry.removeComponent<EnvironmentComponent>(entity);
  }
  ioContext.app->runForFrames(3);
  for (const auto& [entity, light] : lights) {
    registry.addComponent<LightComponent>(entity, light);
  }
  for (const auto& [entity, environment] : environments) {
    registry.addComponent<EnvironmentComponent>(entity, environment);
  }

  NE_TEST_ASSERT(!ioContext.app->getWindow()->shouldClose(), "The window stayed open, so all three frames ran.");
}

// A two-color map made here, so the test needs no asset: the bake's dispatch, and the sky drawn between BasicApp's masked
// and blended draws. Its faces are 18 texels wide, which isn't a whole number of the bake's workgroups.
NE_TEST_CASE("renderer", "Frames Render With An Environment Map") {
  ImageData equirect{.width = 72, .height = 36, .channelType = ImageData::ChannelType::Float16, .srgb = false};
  equirect.pixels.resize(equirect.getSizeInBytes());
  for (uint32_t y = 0; y < equirect.height; ++y) {
    const bool isSky = y < equirect.height / 2;
    const std::array<uint16_t, 4> texel{math::floatToHalf(isSky ? 0.6f : 0.5f), math::floatToHalf(isSky ? 0.8f : 0.45f),
                                        math::floatToHalf(isSky ? 1.0f : 0.4f), math::floatToHalf(1.0f)};
    for (uint32_t x = 0; x < equirect.width; ++x) {
      std::memcpy(equirect.pixels.data() + (static_cast<size_t>(y) * equirect.width + x) * sizeof(texel), texel.data(),
                  sizeof(texel));
    }
  }
  const BindlessManager& bindless = *ioContext.app->getResourceManager()->getBindlessManager();
  const uint32_t registeredBefore = bindless.getRegisteredSampledImageCount();
  const uint32_t map = ioContext.app->getRenderer()->createEnvironmentMap(equirect, "Test_Environment");
  NE_TEST_ASSERT(map != EnvironmentComponent::kNoMap, "The map baked into a cube.");
  NE_TEST_ASSERT(bindless.getRegisteredSampledImageCount() == registeredBefore + 1,
                 "Only the cube keeps a bindless slot; the flat map's was released.");

  Registry& registry = *ioContext.app->getRegistry();
  std::vector<Entity> environments;
  registry.view<EnvironmentComponent>().each(
      [&](Entity iEntity, const EnvironmentComponent&) { environments.push_back(iEntity); });
  NE_TEST_ASSERT(environments.size() == 1, "BasicApp has one environment.");
  EnvironmentComponent& environment = registry.getComponent<EnvironmentComponent>(environments[0]);
  const EnvironmentComponent before = environment;
  environment.map = map;
  environment.mapIntensity = 100.0f;
  ioContext.app->runForFrames(3);
  environment = before;

  NE_TEST_ASSERT(!ioContext.app->getWindow()->shouldClose(), "The window stayed open, so all three frames ran.");
}

// One frame in each debug view, so every branch of the scene shader's view switch and both tonemap and resolve paths run
// under validation; the Cascades view reads the shadows of BasicApp's sun
NE_TEST_CASE("renderer", "Frames Render Every Debug View") {
  Renderer& renderer = *ioContext.app->getRenderer();
  const gpu::DebugView before = renderer.getDebugView();
  for (uint32_t view = 0; view < static_cast<uint32_t>(gpu::DebugView::Count); ++view) {
    renderer.setDebugView(static_cast<gpu::DebugView>(view));
    ioContext.app->runForFrames(1);
  }
  renderer.setDebugView(before);

  NE_TEST_ASSERT(!ioContext.app->getWindow()->shouldClose(), "The window stayed open, so every view rendered.");
}

} // namespace ne::test

#endif
