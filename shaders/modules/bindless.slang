#language slang 2026
module bindless;

// Each binding is declared once per type its slots are read as; allow() marks the overlap as meant. Read a slot only
// through the declaration that matches it.
[allow("parameterBindingsOverlap")] [vk::binding(0, 0)]
public SamplerState gSamplers[];

[allow("parameterBindingsOverlap")] [vk::binding(0, 0)]
public SamplerComparisonState gComparisonSamplers[];

[allow("parameterBindingsOverlap")] [vk::binding(1, 0)]
public Texture2D gTextures[];

[allow("parameterBindingsOverlap")] [vk::binding(1, 0)]
public TextureCube gCubeTextures[];

[allow("parameterBindingsOverlap")] [vk::binding(1, 0)]
public Texture2DMS<float4> gMsaaTextures[];

// Undo gpu::packTexture
public uint textureIndex(uint packed) {
  return packed & 0xFFFF;
}

public uint samplerIndex(uint packed) {
  return packed >> 16;
}
