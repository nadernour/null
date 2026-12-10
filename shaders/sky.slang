#language slang latest

[vk::binding(0, 0)]
SamplerState gSamplers[];

// The bindless set's sampled images (scene.slang's gTextures), declared as cubes: this shader reads only the
// environment's cube through them
[vk::binding(1, 0)]
TextureCube gCubeTextures[];

// Mirrors gpu::GlobalUniforms, as scene.slang does, until 7b's shared module; the addresses this shader doesn't read
// are void*
struct GlobalUniforms {
  float4x4 viewProj;
  float4x4 invViewProj;
  void* lights;
  void* shadows;
  float4 eye;
  float3 skyRadiance;
  float exposure;
  float3 groundRadiance;
  uint lightCount;
  uint debugView;
  uint shadowLight;
  uint envBrdfTexture;
  uint envCubemap;
  float envIntensity;
};

struct SkyPushConstants {
  GlobalUniforms* globalUniforms;
};

[vk::push_constant]
SkyPushConstants pc;

struct VSOutput {
  float4 pos : SV_Position;
  float2 ndc;
};

// One triangle covering the screen at depth 0, reverse-Z's far plane
[shader("vertex")]
VSOutput vertMain(uint vertexId : SV_VertexID) {
  float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
  VSOutput output;
  output.ndc = uv * 2.0 - 1.0;
  output.pos = float4(output.ndc, 0.0, 1.0);
  return output;
}

// The environment map along the pixel's ray, through two of its points: depth 1 (the near plane) and 0.5. Depth 0 can't
// be one: with an infinite far plane, it's a point at infinity.
[shader("fragment")]
float4 fragMain(VSOutput vertIn) : SV_TARGET {
  GlobalUniforms* globals = pc.globalUniforms;
  float4 nearPoint = mul(globals->invViewProj, float4(vertIn.ndc, 1.0, 1.0));
  float4 farPoint = mul(globals->invViewProj, float4(vertIn.ndc, 0.5, 1.0));
  float3 dir = farPoint.xyz / farPoint.w - nearPoint.xyz / nearPoint.w;
  uint map = globals->envCubemap;
  float3 radiance = gCubeTextures[map & 0xFFFF].Sample(gSamplers[map >> 16], dir).rgb * globals->envIntensity;
  // Exposed and clamped as scene.slang's shade() is
  return float4(min(radiance * globals->exposure, float3(64000.0)), 1.0);
}
