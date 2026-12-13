#pragma once

#include <string>
#include <vector>
#include <volk/volk.h>

namespace ne {

// What every kind of pipeline shares. The kinds create and destroy it; nothing owns one through this class.
class Pipeline {
public:
  static VkPipelineLayout createPipelineLayout(VkDevice iDevice, const std::vector<VkDescriptorSetLayout>& iDescriptorSetLayouts,
                                               const std::vector<VkPushConstantRange>& iPushConstantRanges,
                                               const std::string& iDebugName = "");
  static void destroyPipelineLayout(VkDevice iDevice, VkPipelineLayout iPipelineLayout);

  Pipeline(const Pipeline&) = delete;
  Pipeline& operator=(const Pipeline&) = delete;

  void bind(VkCommandBuffer iCommandBuffer);

  VkPipeline getPipeline() const { return mPipeline; }
  VkPipelineLayout getPipelineLayout() const { return mPipelineLayout; }

protected:
  Pipeline(VkDevice iDevice, VkPipelineLayout iLayout, VkPipelineBindPoint iBindPoint);
  ~Pipeline();

  VkShaderModule createShaderModule(const std::string& iShaderName);

  VkDevice mDevice = VK_NULL_HANDLE;
  VkPipeline mPipeline = VK_NULL_HANDLE; // Set by the derived constructor
  VkPipelineLayout mPipelineLayout = VK_NULL_HANDLE;

private:
  VkPipelineBindPoint mBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
};

class GraphicsPipeline : public Pipeline {
public:
  enum class DepthMode : uint8_t {
    Disabled,  // UI / 2D overlays
    ReadWrite, // Standard reverse-Z (internally maps to VK_COMPARE_OP_GREATER_OR_EQUAL)
    ReadOnly   // Post-passes, transparents, or decals
  };

  enum class BlendMode : uint8_t {
    Disabled,
    Alpha // Transparent surfaces: color x alpha + what's behind x (1 - alpha)
  };

  // The cull mode and front face aren't part of it: they're dynamic state, which whoever records a draw sets with
  // vkCmdSetCullMode and vkCmdSetFrontFace
  struct Config {
    // The compiled shader, which holds every stage's entry point
    struct Shader {
      std::string name; // Required, like debugName
      std::string vertexEntry = "vertMain";
      std::string fragmentEntry = "fragMain"; // Empty for a vertex-only pipeline, which writes only depth
    };

    struct Depth {
      VkFormat format = VK_FORMAT_UNDEFINED; // Undefined for a pass without depth
      DepthMode mode = DepthMode::ReadWrite;
      // In Vulkan's units: steps of the depth format, and depth per pixel of slope; both 0 leave the bias off
      float biasConstant = 0.0f;
      float biasSlope = 0.0f;
      bool clamp = false; // Clamps depth to the viewport's range instead of clipping at the near and far planes
    };

    Shader shader;         // Required
    std::string debugName; // Required; with no default, GCC warns about a Config that leaves it out
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkFormat colorAttachmentFormat = VK_FORMAT_UNDEFINED; // Undefined for a depth-only pass
    Depth depth{};
    BlendMode blendMode = BlendMode::Disabled;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT; // The pass's attachments' sample count, which Vulkan requires
    bool alphaToCoverage = false; // The first color output's alpha decides how many of a pixel's samples a fragment covers
  };

  GraphicsPipeline(VkDevice iDevice, const Config& iConfig);
};

class ComputePipeline : public Pipeline {
public:
  struct Config {
    std::string shader;    // Required: the compiled shader's name; its entry point is compMain
    std::string debugName; // Required
    VkPipelineLayout layout = VK_NULL_HANDLE;
  };

  ComputePipeline(VkDevice iDevice, const Config& iConfig);
};

} // namespace ne
