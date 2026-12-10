#pragma once

#include "core/math/math.h"

#include <cstdint>

namespace ne {

// Light from far away, at most one per scene: a sky of one color above the horizon and a ground of one color below, and
// an environment map drawn as the sky
struct EnvironmentComponent {
  static constexpr uint32_t kNoMap = ~0U;

  LinearColor skyColor = LinearColor::White;
  float skyIntensity = 1.0f; // Nits
  LinearColor groundColor = LinearColor::White;
  float groundIntensity = 1.0f; // Nits
  uint32_t map = kNoMap;        // Renderer::createEnvironmentMap's cube
  float mapIntensity = 1.0f;    // Nits per unit of the map
};

} // namespace ne
