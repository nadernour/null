#language slang 2026

import bindless;
import common;
import gpu;

[vk::push_constant]
SkyPushConstants pc;

struct VSOutput {
  float4 pos : SV_Position;
  float2 ndc;
};

// At depth 0, reverse-Z's far plane
[shader("vertex")]
VSOutput vertMain(uint vertexId : SV_VertexID) {
  VSOutput output;
  output.ndc = fullscreenNdc(vertexId);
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
  float3 radiance = gCubeTextures[textureIndex(map)].Sample(gSamplers[samplerIndex(map)], dir).rgb * globals->envIntensity;
  return float4(expose(radiance, globals->exposure), 1.0);
}
