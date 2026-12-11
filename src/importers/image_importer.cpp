#include "importers/image_importer.h"
#include "core/assert.h"
#include "core/filesystem.h"
#include "core/logger.h"
#include "core/math/math_utils.h"

#include <stb_image.h>

#include <cstring>

namespace ne {

namespace {

constexpr int kChannels = 4; // Always load RGBA8 for Vulkan

ImageData copyPixels(const stbi_uc* iPixels, int iWidth, int iHeight) {
  ImageData image{.width = static_cast<uint32_t>(iWidth), .height = static_cast<uint32_t>(iHeight), .channels = kChannels};
  image.pixels.assign(iPixels, iPixels + image.getSizeInBytes());
  return image;
}

} // namespace

std::optional<ImageData> image_importer::importFromFile(const std::string& iPath) {
  std::string resolvedPath = ne::fs::resolveContentPath(iPath);

  int width = 0;
  int height = 0;
  int channels = 0;
  stbi_uc* pixels = stbi_load(resolvedPath.c_str(), &width, &height, &channels, kChannels);
  if (!pixels) {
    NE_WARN("ImageImporter: Failed to load image from file '%s': %s", resolvedPath.c_str(), stbi_failure_reason());
    return std::nullopt;
  }

  ImageData image = copyPixels(pixels, width, height);
  stbi_image_free(pixels);
  return image;
}

std::optional<ImageData> image_importer::importFromMemory(std::span<const uint8_t> iData) {
  if (iData.empty()) {
    NE_WARN("ImageImporter: Cannot load from empty memory span");
    return std::nullopt;
  }

  int width = 0;
  int height = 0;
  int channels = 0;
  stbi_uc* pixels = stbi_load_from_memory(iData.data(), static_cast<int>(iData.size()), &width, &height, &channels, kChannels);
  if (!pixels) {
    NE_WARN("ImageImporter: Failed to load image from memory: %s", stbi_failure_reason());
    return std::nullopt;
  }

  ImageData image = copyPixels(pixels, width, height);
  stbi_image_free(pixels);
  return image;
}

std::optional<ImageData> image_importer::importHdrFromFile(const std::string& iPath) {
  std::string resolvedPath = ne::fs::resolveContentPath(iPath);

  int width = 0;
  int height = 0;
  int channels = 0;
  float* pixels = stbi_loadf(resolvedPath.c_str(), &width, &height, &channels, kChannels);
  if (!pixels) {
    NE_WARN("ImageImporter: Failed to load HDR image from file '%s': %s", resolvedPath.c_str(), stbi_failure_reason());
    return std::nullopt;
  }

  ImageData image{.width = static_cast<uint32_t>(width),
                  .height = static_cast<uint32_t>(height),
                  .channels = kChannels,
                  .channelType = ImageData::ChannelType::Float16,
                  .srgb = false};
  image.pixels.resize(image.getSizeInBytes());
  const size_t valueCount = image.pixels.size() / sizeof(uint16_t);
  for (size_t i = 0; i < valueCount; ++i) {
    const uint16_t half = math::floatToHalf(math::min(pixels[i], math::kLargestHalf));
    std::memcpy(image.pixels.data() + i * sizeof(uint16_t), &half, sizeof(half));
  }
  stbi_image_free(pixels);
  return image;
}

} // namespace ne
