#pragma once

#include <vulkan/vulkan_core.h>
#include <vector>

struct FrameInfo {
  uint32_t frameNumber{};
  VkCommandBuffer commandBuffer;
  VkImage swapchainImg;
  uint32_t swapchainImgIndex;
  VkSemaphore available;
  VkSemaphore finished;
  VkFence inFlightFence;
};

