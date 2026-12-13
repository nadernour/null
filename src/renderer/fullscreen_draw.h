#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <volk/volk.h>

namespace ne {

class Device;
class GraphicsPipeline;

// One fullscreen triangle drawn with its own shader, whose vertMain covers the screen and whose fragMain computes every
// pixel (the MSAA resolve, the tonemap)
class FullscreenDraw {
public:
  struct Config {
    std::string shader;                         // Required: the compiled shader's name
    std::string debugName;                      // Required
    VkFormat colorFormat = VK_FORMAT_UNDEFINED; // Required: the pass's color attachment's
  };

  FullscreenDraw(Device* iDevice, VkPipelineLayout iPipelineLayout, const Config& iConfig);
  ~FullscreenDraw();

  FullscreenDraw(const FullscreenDraw&) = delete;
  FullscreenDraw& operator=(const FullscreenDraw&) = delete;
  FullscreenDraw(FullscreenDraw&&) = delete;
  FullscreenDraw& operator=(FullscreenDraw&&) = delete;

  // Draws into the current pass. The caller opens the pass, sets the viewport, and binds the bindless set.
  void record(VkCommandBuffer iCommandBuffer, const void* iPushConstants, uint32_t iPushConstantsSize);

private:
  std::unique_ptr<GraphicsPipeline> mPipeline;
};

} // namespace ne
