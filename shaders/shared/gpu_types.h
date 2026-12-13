#pragma once

// The types C++ and the shaders share, so everything below the setup must compile as both. C++ gets them through
// renderer/gpu_types.h, and shaders through shaders/modules/gpu.slang.

#ifdef __cplusplus

#include "core/math/color.h"
#include "core/math/mat4.h"
#include "core/math/vec2.h"
#include "core/math/vec3.h"
#include "core/math/vec4.h"
#include <cstdint>
#include <volk/volk.h>

#define GPU_PUBLIC

namespace ne::gpu {

template <typename T> using GpuPtr = VkDeviceAddress;

// The structs below pack as the shaders read them only while their math types are plain runs of 4-byte floats
static_assert(sizeof(Vec2) == 8 && alignof(Vec2) == 4, "Vec2 must pack as float2");
static_assert(sizeof(Vec3) == 12 && alignof(Vec3) == 4, "Vec3 must pack as float3");
static_assert(sizeof(Vec4) == 16 && alignof(Vec4) == 4, "Vec4 must pack as float4");
static_assert(sizeof(LinearColor) == 16 && alignof(LinearColor) == 4, "LinearColor must pack as float4");
static_assert(sizeof(Mat4) == 64 && alignof(Mat4) == 4, "Mat4 must pack as float4x4");

#else

#define GPU_PUBLIC public // So the shaders that import the module see the declaration

// clang-format off: it reads these as C++
public typealias GpuPtr<T> = T*;
public typealias Vec2 = float2;
public typealias Vec3 = float3;
public typealias Vec4 = float4;
public typealias LinearColor = float4;
public typealias Mat4 = float4x4;
// clang-format on

#endif // __cplusplus

// The bindless set's bindings, which shaders/modules/bindless.slang declares
GPU_PUBLIC static const uint32_t kSamplerBinding = 0;
GPU_PUBLIC static const uint32_t kSampledImageBinding = 1;
GPU_PUBLIC static const uint32_t kStorageImageBinding = 2;

// A texture and its sampler in one uint: the bindless index in the low 16 bits, and the sampler's (its index in
// SamplerManager::getSamplers()) in the high 16
GPU_PUBLIC inline uint32_t packTexture(uint32_t iTextureIndex, uint32_t iSamplerIndex) {
  return iTextureIndex | (iSamplerIndex << 16);
}
GPU_PUBLIC inline uint32_t textureIndex(uint32_t iPacked) { return iPacked & 0xFFFF; }
GPU_PUBLIC inline uint32_t samplerIndex(uint32_t iPacked) { return iPacked >> 16; }

// What the scene shader writes. The channel views show what the Khronos glTF Sample Viewer's debug channels do, without
// PBR Neutral, so each can be checked against it.
GPU_PUBLIC enum class DebugView : uint32_t {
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

GPU_PUBLIC struct Vertex {
  Vec3 pos = Vec3(0.0f);
  Vec3 normal = Vec3(0.0f, 0.0f, 1.0f);
  Vec2 uv = Vec2(0.0f);
  LinearColor color = {1.0f, 1.0f, 1.0f, 1.0f};
  Vec4 tangent = Vec4(1.0f, 0.0f, 0.0f, 1.0f); // As SubmeshData::tangents
};

// Every type takes the same shader path: w = 0 gives a directional light a distance of 1, and the defaults turn the range
// and cone factors into 1
GPU_PUBLIC struct Light {
  Vec4 position = Vec4(0.0f);  // Point and spot: (world position, 1). Directional: (direction toward the light, 0)
  Vec3 intensity = Vec3(0.0f); // Linear color x intensity: lux for directional lights, candela for point and spot lights
  float invRangeSq = 0.0f;     // 1 / range^2, 0 without a range
  Vec3 direction = Vec3(0.0f); // Where the light travels: its entity's +X
  float spotScale = 0.0f;      // Spot: 1 / max(cos(inner) - cos(outer), 0.001); others: 0
  float spotOffset = 1.0f;     // Spot: -cos(outer) * spotScale; others: 1
};

// GlobalUniforms::shadowLight when no light's shadows are drawn, which no light index matches. Shaders test it and not the
// shadows pointer, since comparing a pointer with null needs the shaderInt64 feature.
GPU_PUBLIC static const uint32_t kNoShadowLight = ~0U;

// The shadow-casting directional light's cascades, which color views shade with
GPU_PUBLIC struct ShadowData {
  Mat4 cascades[4] = {};           // World position -> (atlas u, atlas v, depth) of each cascade
  Vec4 depthPlane = Vec4(0.0f);    // The camera's view depth of a world point p: dot(depthPlane.xyz, p) + depthPlane.w
  Vec4 splitDepths = Vec4(0.0f);   // The view depth where each cascade ends
  Vec4 normalOffsets = Vec4(0.0f); // How far each cascade's lookups move along the normal, in meters
  uint32_t atlasTexture = 0;       // The atlas, packed with SamplerManager::kShadowSamplerIndex
  float texelSize = 0.0f;          // One atlas texel, in atlas UV
};

// What every draw of a view shares
GPU_PUBLIC struct GlobalUniforms {
  Mat4 viewProj = {};
  Mat4 invViewProj = {};
  GpuPtr<Light> lights = {};               // Offset 128, so the addresses stay 8-byte aligned; 0 when lightCount is 0
  GpuPtr<ShadowData> shadows = {};         // Read only when shadowLight names a light
  Vec4 eye = Vec4(0.0f, 0.0f, 0.0f, 1.0f); // Perspective camera: (position, 1). Orthographic: (backward direction, 0)
  Vec3 skyRadiance = Vec3(0.0f);           // Nits: color x intensity
  float exposure = 1.0f;                   // CameraComponent::getExposure()
  Vec3 groundRadiance = Vec3(0.0f);        // Nits: color x intensity
  uint32_t lightCount = 0;
  uint32_t debugView = 0;                // DebugView
  uint32_t shadowLight = kNoShadowLight; // The light whose shadows were drawn; kNoShadowLight in shadow views
  uint32_t envBrdfTexture = 0;           // renderer/env_brdf.h's table, as packTexture() packs it
  uint32_t envCubemap = 0;               // As packTexture() packs it; read only when the scene has one
  float envIntensity = 0.0f;             // Nits per unit of envCubemap
};

// One per indirect draw, indexed by SV_DrawIndex
GPU_PUBLIC struct DrawInfo {
  GpuPtr<Vertex> vertices = {};
  uint32_t instanceBaseOffset = 0;
};

GPU_PUBLIC struct InstanceData {
  Mat4 modelMatrix;
  Mat4 normalMatrix;
  LinearColor color = {1.0f, 1.0f, 1.0f, 1.0f};
  uint32_t materialIndex = 0;
  uint32_t flags = 0; // kInstanceMirrored
};

GPU_PUBLIC static const uint32_t kInstanceMirrored = 1u << 0;

// glTF metal-roughness, one per material in ResourceManager's material buffer
GPU_PUBLIC struct Material {
  LinearColor baseColor = {1.0f, 1.0f, 1.0f, 1.0f};
  Vec3 emissive = Vec3(0.0f); // Nits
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

GPU_PUBLIC static const uint32_t kMaterialHasNormalTexture = 1u << 0;

// Push constants of shaders/scene.slang
GPU_PUBLIC struct ScenePushConstants {
  GpuPtr<DrawInfo> drawInfos = {};
  GpuPtr<GlobalUniforms> globalUniforms = {};
  GpuPtr<InstanceData> instances = {};
  GpuPtr<Material> materials = {};
};

// Push constants of shaders/sky.slang
GPU_PUBLIC struct SkyPushConstants {
  GpuPtr<GlobalUniforms> globalUniforms = {};
};

// Push constants of shaders/tonemap.slang
GPU_PUBLIC struct TonemapPushConstants {
  uint32_t hdrTexture = 0; // Bindless index of the HDR scene color
  uint32_t encodeSrgb = 0; // 0 when the swapchain format encodes sRGB itself
  uint32_t applyCurve = 0; // 0 in debug views, so their values reach the screen unchanged
};

// The bakes' workgroups cover this many texels of one face on a side
GPU_PUBLIC static const uint32_t kBakeGroupSize = 8;

// Push constants of shaders/equirect_to_cube.slang, which fills a cube's faces from an equirectangular map
GPU_PUBLIC struct EquirectToCubePushConstants {
  uint32_t equirectTexture = 0; // As packTexture() packs it
  uint32_t storageCube = 0;     // BindlessManager::registerStorageImage's slot
  uint32_t faceSize = 0;        // In texels
};

// Push constants of shaders/msaa_resolve.slang
GPU_PUBLIC struct ResolvePushConstants {
  uint32_t msaaTexture = 0; // Bindless index of the multisampled scene color
  uint32_t sampleCount = 0;
  uint32_t weighted = 0; // 0 averages the samples plainly, for the views TonemapPushConstants::applyCurve leaves uncurved
};

#undef GPU_PUBLIC

#ifdef __cplusplus
} // namespace ne::gpu
#endif
