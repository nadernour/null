#language slang 2026

import bindless;
import common;
import gpu;

[vk::push_constant]
ResolvePushConstants pc;

[shader("vertex")]
float4 vertMain(uint vertexId : SV_VertexID) : SV_Position {
  return float4(fullscreenNdc(vertexId), 0.0, 1.0);
}

// Karis 2013, "Tone mapping": weighting each sample by 1 / (1 + luma) gives the samples tonemapped by color / (1 + luma),
// averaged, and tonemapped back, so one bright sample can't outweigh the rest the way it does in a plain average. The
// images are the same size, so each pixel loads its own samples.
[shader("fragment")]
float4 fragMain(float4 position : SV_Position) : SV_TARGET {
  int2 pixel = int2(position.xy);
  float3 sum = float3(0.0);
  float weightSum = 0.0;
  for (uint i = 0; i < pc.sampleCount; ++i) {
    float3 color = gMsaaTextures[pc.msaaTexture].Load(pixel, int(i)).rgb;
    float luma = dot(color, float3(0.2126, 0.7152, 0.0722)); // Rec. 709 luminance, the scene's primaries
    float weight = pc.weighted != 0 ? 1.0 / (1.0 + luma) : 1.0;
    sum += color * weight;
    weightSum += weight;
  }
  return float4(sum / weightSum, 1.0);
}
