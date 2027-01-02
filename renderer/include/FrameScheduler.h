#pragma once

#include "FrameInfo.h"
#include "RenderContext.h"
#include "Swapchain.h"
#include <stdexcept>


// Everything about command buffers and semaphores/fencesgoes here
// Interface to FrameManager should be minimal, mostly just record/end
class FrameScheduler {
  public:
  FrameScheduler(RenderContext& r, Swapchain& s, ImageManager& i) : ctx(r), swapchain(s), imageManager(i), commandPool(&ctx) {
    createFrameSlots();
    createSemaphores();
  }
  RenderContext& ctx;
  Swapchain& swapchain;
  ImageManager& imageManager;
  CommandPool commandPool;
  std::vector<VkSemaphore> semaphoreFinished;
  uint32_t currentFrame{};
  uint32_t MAX_FRAMES_IN_FLIGHT = 2; // TODO: Not make this local
  std::vector<FrameInfo> frameSlots;


  std::optional<FrameInfo> begin() {
    FrameInfo& frame = frameSlots[currentFrame];

    vkWaitForFences(ctx.device, 1, &frame.inFlightFence, VK_TRUE,
                  UINT64_MAX);

    VkResult result = vkAcquireNextImageKHR(
        ctx.device, swapchain.swapChain, UINT64_MAX,
        frame.available, VK_NULL_HANDLE, &frame.swapchainImgIndex);

    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
      std::cout << "Recreating Swapchain!\n";
      swapchain.recreateSwapChain();
      imageManager.recreateSwapchain();
      return {};
    } else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
      throw std::runtime_error("failed to acquire swap chain image!");
    }

    vkResetFences(ctx.device, 1, &frame.inFlightFence);
    vkResetCommandBuffer(frame.commandBuffer, 0);

    frame.swapchainImg = swapchain.images[frame.swapchainImgIndex];

    VkCommandBuffer cb = frame.commandBuffer;
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = 0;                  // Optional
    beginInfo.pInheritanceInfo = nullptr; // Optional
    if (vkBeginCommandBuffer(cb, &beginInfo) != VK_SUCCESS) {
      throw std::runtime_error("failed to begin recording command buffer!");
    }
    return frame;
    //std::cout << "Current frame: " << currentFrame
    //          << "\nImage Index: " << imageIndex << "\n";
    // transitionLayoutRender(imageIndex);


    // transitionLayoutPresent(imageIndex);

    // std::cout << "Command buffer error " << vkEndCommandBuffer(commandBuffer)
    // << "\n";

  }
  
  void end(FrameInfo& frame) {
    VkCommandBuffer cb = frame.commandBuffer;
    if (vkEndCommandBuffer(cb) != VK_SUCCESS) {
      throw std::runtime_error("failed to record command buffer!");
    }

    VkSemaphore waitSemaphores[] = {frame.available};
    VkPipelineStageFlags waitStages[] = {
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
    VkSemaphore signalSemaphores[] = {semaphoreFinished[frame.swapchainImgIndex]};

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = waitSemaphores;
    submitInfo.pWaitDstStageMask = waitStages;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &frame.commandBuffer;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = signalSemaphores;

    if (vkQueueSubmit(ctx.graphicsQueue, 1, &submitInfo,
                      frame.inFlightFence) != VK_SUCCESS) {
      throw std::runtime_error("failed to submit draw command buffer!");
    }

    VkSwapchainKHR swapChains[] = {swapchain.swapChain};

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = signalSemaphores;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = swapChains;
    presentInfo.pImageIndices = &frame.swapchainImgIndex;
    presentInfo.pResults = nullptr; // Optional

    VkResult result = vkQueuePresentKHR(ctx.getPresentQueue(), &presentInfo);

    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR ||
        ctx.window->framebufferResized) {
      ctx.window->framebufferResized = false;
      swapchain.recreateSwapChain();
      imageManager.recreateSwapchain();
      destroySemaphores();
      createSemaphores();
    } else if (result != VK_SUCCESS) {
      throw std::runtime_error("failed to present swap chain image!");
    }
    currentFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
  }

  void createSemaphores() {
    semaphoreFinished.resize(swapchain.images.size());
    
    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for(auto& semaphore : semaphoreFinished) {
      if(vkCreateSemaphore(ctx.device, &semaphoreInfo, nullptr,
                          &semaphore) != VK_SUCCESS) {
        throw std::runtime_error("Failed to create semaphore!");
      }
    }
  }

  void destroySemaphores() {
    for(auto& semaphore : semaphoreFinished) {
      vkDestroySemaphore(ctx.device, semaphore, nullptr);
    }
    semaphoreFinished.clear();
  }

  void createFrameSlots() {
    frameSlots.resize(MAX_FRAMES_IN_FLIGHT);
    for(auto& slot : frameSlots) {
      createCommandBuffer(slot);
      createFrameSyncObjects(slot);
    }
  }
  void createFrameSyncObjects(FrameInfo& slot) {
    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    if(vkCreateSemaphore(ctx.device, &semaphoreInfo, nullptr,
                        &slot.available) != VK_SUCCESS) {
      throw std::runtime_error("Failed to create semaphore!");
    }

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    if (vkCreateFence(ctx.device, &fenceInfo, nullptr,
        &slot.inFlightFence) != VK_SUCCESS) {
      throw std::runtime_error("failed to create fence!");
    }
  }

  void createCommandBuffer(FrameInfo& slot) {
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = commandPool.get();
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;

    if (vkAllocateCommandBuffers(ctx.device, &allocInfo,
                                 &slot.commandBuffer) != VK_SUCCESS) {
      throw std::runtime_error("failed to allocate command buffers!");
    }
  }
};


