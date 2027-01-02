#pragma once
#include <cstdint>

// Descriptor set numbers are chosen by
// frequency of change, as recommended by
// Vulkan docs

namespace DescriptorSet {
  constexpr uint32_t scene = 0;
  constexpr uint32_t shadows = 1;
  constexpr uint32_t material = 2;
}
