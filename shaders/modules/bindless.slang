#language slang 2026
module bindless;

import gpu;

// Each binding is declared once per type its slots are read as; allow() marks the overlap as meant. Read a slot only
// through the declaration that matches it.
[allow("parameterBindingsOverlap")] [vk::binding(kSamplerBinding, 0)]
public SamplerState gSamplers[];

[allow("parameterBindingsOverlap")] [vk::binding(kSamplerBinding, 0)]
public SamplerComparisonState gComparisonSamplers[];

[allow("parameterBindingsOverlap")] [vk::binding(kSampledImageBinding, 0)]
public Texture2D gTextures[];

[allow("parameterBindingsOverlap")] [vk::binding(kSampledImageBinding, 0)]
public TextureCube gCubeTextures[];

[allow("parameterBindingsOverlap")] [vk::binding(kSampledImageBinding, 0)]
public Texture2DMS<float4> gMsaaTextures[];

[vk::image_format("rgba16f")] [vk::binding(kStorageImageBinding, 0)]
public RWTexture2DArray<float4> gStorageCubes[];
