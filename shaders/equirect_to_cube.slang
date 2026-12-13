#language slang 2026

import bindless;
import common;
import gpu;

[vk::push_constant]
EquirectToCubePushConstants pc;

// The direction through a point st on a cube face, the inverse of the Vulkan spec's direction to face and st:
// https://docs.vulkan.org/spec/latest/chapters/textures.html#textures-cubemap-face-selection
float3 faceDirection(uint face, float2 st) {
  float2 c = st * 2.0 - 1.0; // The spec's (sc, tc), in [-1, 1]
  switch (face) {
    case 0:
      return float3(1.0, -c.y, -c.x); // +X
    case 1:
      return float3(-1.0, -c.y, c.x); // -X
    case 2:
      return float3(c.x, 1.0, c.y); // +Y
    case 3:
      return float3(c.x, -1.0, -c.y); // -Y
    case 4:
      return float3(c.x, -c.y, 1.0); // +Z
    default:
      return float3(-c.x, -c.y, -1.0); // -Z
  }
}

// Where a direction lands in an equirectangular map, in the engine's Z-up frame: the middle column faces +X, the column
// a quarter of the way in from the left +Y, and the top row +Z
float2 equirectUv(float3 dir) {
  return float2(0.5 - atan2(dir.y, dir.x) / (2.0 * kPi), acos(clamp(dir.z, -1.0, 1.0)) / kPi);
}

// Each texel of each face (a dispatch's layer) takes the map's radiance along its direction. Mip 0 explicitly: compute
// shaders have no implicit level.
[shader("compute")]
[numthreads(kBakeGroupSize, kBakeGroupSize, 1)]
void compMain(uint3 texel : SV_DispatchThreadID) {
  // Whole workgroups reach past the edge of a face whose size isn't a multiple of theirs
  if (any(texel.xy >= pc.faceSize)) {
    return;
  }
  float3 dir = normalize(faceDirection(texel.z, (float2(texel.xy) + 0.5) / float(pc.faceSize)));
  uint map = pc.equirectTexture;
  float3 radiance = gTextures[textureIndex(map)].SampleLevel(gSamplers[samplerIndex(map)], equirectUv(dir), 0.0).rgb;
  gStorageCubes[pc.storageCube][texel] = float4(radiance, 1.0);
}
