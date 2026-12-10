#language slang latest

// The bindless set, declared as in scene.slang
[vk::binding(0, 0)]
SamplerState gSamplers[];

[vk::binding(1, 0)]
Texture2D gTextures[];

struct EquirectToCubePushConstants {
  uint equirectTexture;
  uint face;
  uint faceSize;
};

[vk::push_constant]
EquirectToCubePushConstants pc;

static const float kPi = 3.14159265;

// One triangle covering the screen: (-1, -1), (3, -1), (-1, 3)
[shader("vertex")]
float4 vertMain(uint vertexId : SV_VertexID) : SV_Position {
  float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
  return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// The direction through a face's texel coordinates st, each in [0, 1]: the Vulkan spec's "Cube Map Face Selection" table
// and "Cube Map Coordinate Transformation" (s = sc / |rc| / 2 + 1/2, the same for t) solved for the direction, with |rc| = 1
float3 faceDirection(uint face, float2 st) {
  float2 c = st * 2.0 - 1.0; // (sc, tc)
  switch (face) {
    case 0:
      return float3(1.0, -c.y, -c.x); // +X: sc = -rz, tc = -ry
    case 1:
      return float3(-1.0, -c.y, c.x); // -X: sc = +rz, tc = -ry
    case 2:
      return float3(c.x, 1.0, c.y); // +Y: sc = +rx, tc = +rz
    case 3:
      return float3(c.x, -1.0, -c.y); // -Y: sc = +rx, tc = -rz
    case 4:
      return float3(c.x, -c.y, 1.0); // +Z: sc = +rx, tc = -ry
    default:
      return float3(-c.x, -c.y, -1.0); // -Z: sc = -rx, tc = -ry
  }
}

// Where a direction lands in an equirectangular map, in the engine's Z-up frame: the middle column faces +X, the column
// a quarter of the way in from the left +Y, and the top row +Z
float2 equirectUv(float3 dir) {
  return float2(0.5 - atan2(dir.y, dir.x) / (2.0 * kPi), acos(clamp(dir.z, -1.0, 1.0)) / kPi);
}

// Each pixel of the face being drawn takes the map's radiance along its direction. Mip 0 explicitly: u jumps from 1 to 0
// at the map's left and right edge, which would make the implicit level's derivatives huge there.
[shader("fragment")]
float4 fragMain(float4 position : SV_Position) : SV_TARGET {
  float3 dir = normalize(faceDirection(pc.face, position.xy / float(pc.faceSize)));
  uint texture = pc.equirectTexture & 0xFFFF;
  uint sampler = pc.equirectTexture >> 16;
  return float4(gTextures[texture].SampleLevel(gSamplers[sampler], equirectUv(dir), 0.0).rgb, 1.0);
}
