#pragma once

#include "core/assert.h"
#include "core/math/color.h"
#include "core/math/mat4.h"
#include "core/math/vec2.h"
#include "core/math/vec3.h"
#include "core/math/vec4.h"
#include <cstdint>
#include <type_traits>
#include <volk/volk.h>

// Structs read by the shaders in shaders/; the static_asserts below keep the layouts in sync
namespace ne::gpu {

// The one push-constant range every graphics pipeline shares; Vulkan guarantees 128 bytes
constexpr uint32_t kPushConstantsSize = 128;
constexpr VkShaderStageFlags kPushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

// vkCmdPushConstants must name every stage of the shared range, so every push goes through here
inline void pushConstants(VkCommandBuffer iCommandBuffer, VkPipelineLayout iLayout, const void* iData, uint32_t iSize) {
  NE_ASSERT(iData && iSize > 0 && iSize <= kPushConstantsSize, "Push constants must fit in the shared range");
  vkCmdPushConstants(iCommandBuffer, iLayout, kPushConstantStages, 0, iSize, iData);
}

// What the scene shader writes. The channel views show what the Khronos glTF Sample Viewer's debug channels do, without
// PBR Neutral, so each can be checked against it. shaders/scene.slang repeats the list in this order, which nothing checks.
enum class DebugView : uint32_t {
  Lit,
  Cascades, // Lit, tinted by shadow cascade
  BaseColor,
  Normal,         // After normal mapping
  GeometryNormal, // The vertex normal
  Tangent,
  Bitangent,
  Metallic,
  Roughness,
  Occlusion,
  Emissive,
  Uv,
  Count
};

// The views that show the lit image: the Cascades view is the lit image tinted. The channel views show values, not light.
constexpr bool isLitView(DebugView iView) { return iView == DebugView::Lit || iView == DebugView::Cascades; }

struct Vertex {
  Vec3 pos{0.0f};
  Vec3 normal{0.0f, 0.0f, 1.0f};
  Vec2 uv{0.0f};
  LinearColor color = LinearColor::White;
  Vec4 tangent{1.0f, 0.0f, 0.0f, 1.0f}; // As SubmeshData::tangents
};

// Every type takes the same shader path: w = 0 gives a directional light a distance of 1, and the defaults turn the range
// and cone factors into 1
struct Light {
  Vec4 position{0.0f};     // Point and spot: (world position, 1). Directional: (direction toward the light, 0)
  Vec3 intensity{0.0f};    // Linear color x intensity: lux for directional lights, candela for point and spot lights
  float invRangeSq = 0.0f; // 1 / range^2, 0 without a range
  Vec3 direction{0.0f};    // Where the light travels: its entity's +X
  float spotScale = 0.0f;  // Spot: 1 / max(cos(inner) - cos(outer), 0.001); others: 0
  float spotOffset = 1.0f; // Spot: -cos(outer) * spotScale; others: 1
};

// GlobalUniforms::shadowLight when no light's shadows are drawn, which no light index matches
constexpr uint32_t kNoShadowLight = ~0U;

// The shadow-casting directional light's cascades, which color views shade with
struct ShadowData {
  Mat4 cascades[4]{};        // World position -> (atlas u, atlas v, depth) of each cascade
  Vec4 depthPlane{0.0f};     // The camera's view depth of a world point p: dot(depthPlane.xyz, p) + depthPlane.w
  Vec4 splitDepths{0.0f};    // The view depth where each cascade ends
  Vec4 normalOffsets{0.0f};  // How far each cascade's lookups move along the normal, in meters
  uint32_t atlasTexture = 0; // The atlas, packed with SamplerManager::kShadowSamplerIndex
  float texelSize = 0.0f;    // One atlas texel, in atlas UV
};

// A texture as sampleTexture() in shaders/scene.slang unpacks it: the bindless index in the low 16 bits, and the
// sampler's (its index in SamplerManager::getSamplers()) in the high 16
constexpr uint32_t packTexture(uint32_t iTextureIndex, uint32_t iSamplerIndex) { return iTextureIndex | (iSamplerIndex << 16); }

// What every draw of a view shares
struct GlobalUniforms {
  Mat4 viewProj{};
  Mat4 invViewProj{};
  VkDeviceAddress lights = 0;       // Offset 128, so the addresses stay 8-byte aligned; 0 when lightCount is 0
  VkDeviceAddress shadows = 0;      // ShadowData, read only when shadowLight names a light
  Vec4 eye{0.0f, 0.0f, 0.0f, 1.0f}; // Perspective camera: (position, 1). Orthographic: (backward direction, 0)
  Vec3 skyRadiance{0.0f};           // Nits: color x intensity
  float exposure = 1.0f;            // CameraComponent::getExposure()
  Vec3 groundRadiance{0.0f};        // Nits: color x intensity
  uint32_t lightCount = 0;
  uint32_t debugView = 0;                // DebugView
  uint32_t shadowLight = kNoShadowLight; // The light whose shadows were drawn; kNoShadowLight in shadow views
  uint32_t envBrdfTexture = 0;           // renderer/env_brdf.h's table, as packTexture() packs it
  uint32_t envCubemap = 0;               // As packTexture() packs it; read only when the scene has one
  float envIntensity = 0.0f;             // Nits per unit of envCubemap
};

// One per indirect draw, indexed by SV_DrawIndex
struct DrawInfo {
  VkDeviceAddress vertices = 0;
  uint32_t instanceBaseOffset = 0;
};

struct InstanceData {
  Mat4 modelMatrix;
  Mat4 normalMatrix;
  LinearColor color = LinearColor::White;
  uint32_t materialIndex = 0;
  uint32_t flags = 0; // kInstanceMirrored
};

constexpr uint32_t kInstanceMirrored = 1u << 0;

// glTF metal-roughness, one per material in ResourceManager's material buffer
struct Material {
  LinearColor baseColor = LinearColor::White;
  Vec3 emissive{0.0f}; // Nits
  float metallic = 0.0f;
  float roughness = 0.5f;
  float normalScale = 1.0f;
  float occlusionStrength = 1.0f;
  float alphaCutoff = 0.5f;
  // Each texture as packTexture() packs it
  uint32_t baseColorTexture = 0;
  uint32_t metallicRoughnessTexture = 0;
  uint32_t normalTexture = 0;
  uint32_t occlusionTexture = 0;
  uint32_t emissiveTexture = 0;
  uint32_t flags = 0; // kMaterialHasNormalTexture
};

constexpr uint32_t kMaterialHasNormalTexture = 1u << 0;

// Push constants of shaders/scene.slang
struct ScenePushConstants {
  VkDeviceAddress drawInfos = 0;
  VkDeviceAddress globalUniforms = 0;
  VkDeviceAddress instances = 0;
  VkDeviceAddress materials = 0;
};

// Push constants of shaders/sky.slang
struct SkyPushConstants {
  VkDeviceAddress globalUniforms = 0;
};

// Push constants of shaders/tonemap.slang
struct TonemapPushConstants {
  uint32_t hdrTexture = 0; // Bindless index of the HDR scene color
  uint32_t encodeSrgb = 0; // 0 when the swapchain format encodes sRGB itself
  uint32_t applyCurve = 0; // 0 in debug views, so their values reach the screen unchanged
};

// Push constants of shaders/equirect_to_cube.slang, which draws one face of a cube from an equirectangular map
struct EquirectToCubePushConstants {
  uint32_t equirectTexture = 0; // As packTexture() packs it
  uint32_t face = 0;            // Vulkan's layer order: +X, -X, +Y, -Y, +Z, -Z
  uint32_t faceSize = 0;        // In texels
};

// Push constants of shaders/msaa_resolve.slang
struct ResolvePushConstants {
  uint32_t msaaTexture = 0; // Bindless index of the multisampled scene color
  uint32_t sampleCount = 0;
  uint32_t weighted = 0; // 0 averages the samples plainly, for the views TonemapPushConstants::applyCurve leaves uncurved
};

static_assert(sizeof(ScenePushConstants) == 32, "ScenePushConstants size mismatch!");
static_assert(sizeof(SkyPushConstants) == 8, "SkyPushConstants size mismatch!");
static_assert(sizeof(TonemapPushConstants) == 12, "TonemapPushConstants size mismatch with Slang layout!");
static_assert(sizeof(ResolvePushConstants) == 12, "ResolvePushConstants size mismatch with Slang layout!");
static_assert(sizeof(EquirectToCubePushConstants) == 12, "EquirectToCubePushConstants size mismatch with Slang layout!");
static_assert(sizeof(Vertex) == 64, "Vertex size mismatch with Slang layout!");
static_assert(sizeof(DrawInfo) == 16, "DrawInfo size mismatch with Slang layout!");
static_assert(sizeof(Light) == 52, "Light size mismatch with Slang layout!");
static_assert(sizeof(GlobalUniforms) == 216, "GlobalUniforms size mismatch with Slang layout!");
static_assert(sizeof(ShadowData) == 312, "ShadowData size mismatch with Slang layout!");
static_assert(sizeof(InstanceData) == 152, "InstanceData size mismatch with Slang layout!");
static_assert(sizeof(Material) == 72, "Material size mismatch with Slang layout!");

static_assert(std::is_standard_layout_v<ScenePushConstants>, "ScenePushConstants must be standard layout!");
static_assert(std::is_standard_layout_v<TonemapPushConstants>, "TonemapPushConstants must be standard layout!");
static_assert(std::is_standard_layout_v<ResolvePushConstants>, "ResolvePushConstants must be standard layout!");
static_assert(std::is_standard_layout_v<EquirectToCubePushConstants>, "EquirectToCubePushConstants must be standard layout!");
static_assert(std::is_standard_layout_v<Vertex>, "Vertex must be standard layout!");
static_assert(std::is_standard_layout_v<DrawInfo>, "DrawInfo must be standard layout!");
static_assert(std::is_standard_layout_v<Light>, "Light must be standard layout!");
static_assert(std::is_standard_layout_v<GlobalUniforms>, "GlobalUniforms must be standard layout!");
static_assert(std::is_standard_layout_v<ShadowData>, "ShadowData must be standard layout!");
static_assert(std::is_standard_layout_v<InstanceData>, "InstanceData must be standard layout!");
static_assert(std::is_standard_layout_v<Material>, "Material must be standard layout!");

} // namespace ne::gpu
