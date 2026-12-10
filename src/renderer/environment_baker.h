#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <volk/volk.h>

namespace ne {

class Device;
class FullscreenDraw;
class Image;
struct ImageData;
class ResourceManager;

// Bakes the textures image-based lighting reads, each once at load: the environment BRDF table, and environment maps'
// cubes. Owns what it bakes for its lifetime.
class EnvironmentBaker {
public:
  EnvironmentBaker(Device* iDevice, ResourceManager* iResourceManager);
  ~EnvironmentBaker();

  EnvironmentBaker(const EnvironmentBaker&) = delete;
  EnvironmentBaker& operator=(const EnvironmentBaker&) = delete;
  EnvironmentBaker(EnvironmentBaker&&) = delete;
  EnvironmentBaker& operator=(EnvironmentBaker&&) = delete;

  // renderer/env_brdf.h's table, as gpu::packTexture() packs it
  uint32_t getBrdfTable() const { return mBrdfTable; }

  // Bakes a half-float RGBA equirectangular map into a cube, a quarter of the map's width on a side, and returns the
  // cube's bindless index for EnvironmentComponent::map; EnvironmentComponent::kNoMap, with the reason logged, on failure.
  // Waits for the GPU.
  uint32_t bakeCubemap(const ImageData& iEquirect, const std::string& iDebugName);

private:
  static constexpr VkFormat kCubemapFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

  Device* mDevice = nullptr;
  ResourceManager* mResourceManager = nullptr;
  std::unique_ptr<FullscreenDraw> mEquirectToCube;
  uint32_t mBrdfTable = 0;
  std::vector<std::unique_ptr<Image>> mCubemaps;
};

} // namespace ne
