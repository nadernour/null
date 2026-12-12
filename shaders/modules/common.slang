#language slang 2026
module common;

public static const float kPi = 3.14159265;

// One triangle covering the screen: (-1, -1), (3, -1), (-1, 3) in NDC
public float2 fullscreenNdc(uint vertexId) {
  float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
  return uv * 2.0 - 1.0;
}

// Radiance in nits as a color pass writes it to the HDR target: exposed there, so its fp16 holds it, and clamped below
// fp16's 65,504 to catch the rest, such as a mirror under a bright light
public float3 expose(float3 radiance, float exposure) {
  return min(radiance * exposure, float3(64000.0));
}
