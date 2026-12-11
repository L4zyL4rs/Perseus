#pragma once

#include <stdint.h>

#ifndef PERSEUS_MAX_SHADOW_MAPS_2D
#error "PERSEUS_MAX_SHADOW_MAPS_2D must be provided by CMake"
#endif

namespace RendererLimits {
  inline constexpr uint32_t maxShadowMaps2D = PERSEUS_MAX_SHADOW_MAPS_2D;
}
