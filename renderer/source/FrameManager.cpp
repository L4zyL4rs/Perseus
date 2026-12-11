#include "FrameManager.h"
#include "PipelineBuilder.h"
#include "PipelineManager.h"
#include "SkyPass.h"
#include <complex>
#include <iterator>
#include <regex>
#include <utility>
#include <vulkan/vulkan_core.h>

FrameManager::FrameManager(Swapchain *s)
    : swapchain(s),
      context(swapchain->context),
      window(context->window),
      pipelineManager(context, swapchain),
      scheduler(*context, *swapchain, swapchain->imageManager),
      descriptorAllocator(context, MAX_OBJECTS, &scheduler.MAX_FRAMES_IN_FLIGHT),
      assetManager(context, &scheduler.commandPool, &descriptorAllocator),
      objectManager(&descriptorAllocator, &pipelineManager, &scheduler.commandPool,
                    &assetManager, &scheduler.MAX_FRAMES_IN_FLIGHT),
      fontRenderer(context, &descriptorAllocator, &pipelineManager,
                   &assetManager, &scheduler.commandPool),
      imageManager(swapchain->imageManager),
      meshPass(imageManager),
      skyPass(imageManager),
      shadowPass(imageManager),
      sceneState(descriptorAllocator)
{
  assetManager.createBuffers();
  setupRenderpasses();
  MAIN_LOOP_RUNNING = true;
  // physicsThread = std::thread(&ObjectManager::physics, &objectManager,
  // std::ref(MAIN_LOOP_RUNNING));
}

void FrameManager::cleanup() {
  MAIN_LOOP_RUNNING = false;
  physicsThread.join();
  descriptorAllocator.reset();
  pipelineManager.cleanup();
  objectManager.cleanup();
  fontRenderer.cleanup();
  vkDestroySampler(context->device, shadowSampler, nullptr); 
}

void FrameManager::draw2(FrameRenderInfo& info) {
  // Swapchain might need recreation, draw will cancel here
  std::optional<FrameInfo> frame = scheduler.begin();
  if(!frame) {
    return;
  }

  updateScene(info);
  transitionLayoutRender(frame->swapchainImg, frame->commandBuffer);
  
  shadowPass.execute(frame->commandBuffer, pipelineManager);
  imageManager.sync(frame->commandBuffer, shadow, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
  skyPass.execute(frame->commandBuffer, pipelineManager);
  meshPass.execute(frame->commandBuffer, pipelineManager);

  resolve(frame->commandBuffer, frame->swapchainImg);

  scheduler.end(*frame);
  
  
}

void FrameManager::updateScene(FrameRenderInfo& info) {
  sceneState.setCamera(info.camPos, info.camUp, info.camForward);
  sceneState.setView(info.viewMatrix);
  sceneState.setProj(info.projMatrix);
  sceneState.setLights(static_cast<uint32_t>(info.lights.size()), info.lights.data());
  sceneState.submit(scheduler.currentFrame);

  // Doesn't really fit here but fine for now
  assembleDrawItems(info);
  skyPass.setCamera(info.camForward, info.camUp, info.verticalFOV, info.horizontalFOV);
  skyPass.setSunPosition(glm::normalize(info.lights[0].pos));
}












void FrameManager::assembleDrawItems(FrameRenderInfo& renderInfo) {
  drawItems.clear();
  meshPass.clearDrawItems();
  shadowPass.clearDrawItems();
  DrawItem item;
  const VkBuffer &vertexBuffer = assetManager.getVertexBuffer();
  const VkBuffer &indexBuffer = assetManager.getIndexBuffer();

  std::vector<VkDescriptorSet> descriptors(3);
  for(auto& obj : renderInfo.meshes) {
    const MeshResource &mesh = assetManager.getMesh(obj.mesh);
    descriptors[0] = sceneState.getDescriptor(scheduler.currentFrame);
    descriptors[1] = assetManager.getDescriptors(mesh.texture)[scheduler.currentFrame];
    descriptors[2] = shadowDescriptor;
    
    item.descriptorSets = descriptors;
    item.transform = obj.transform;
    item.indexBuffer = indexBuffer;
    item.meshBuffer = vertexBuffer;
    item.meshStartIndex = mesh.start;
    item.meshStopIndex = mesh.end;
    item.sortKey = 0;

    if(obj.flags.castsShadow) {
      DrawItem shadowItem = item;
      shadowItem.pipeline = PipelineType::Depth;
      shadowItem.descriptorSets = {descriptors[0]};
      shadowPass.addDrawItem(shadowItem);
    }
    
    item.pipeline = PipelineType::Mesh;
    meshPass.addDrawItem(item);
  }

  drawItems.append_range(fontRenderer.assembleDrawItems(renderInfo.texts, scheduler.currentFrame));
}


// EVERYTHING BELOW IS FRAMEGRAPH LOGIC AND SHOULD BE ITS OWN CLASS ONE DAY

void FrameManager::transitionLayoutPresent(VkImage img, VkCommandBuffer cb) {
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = img;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.baseMipLevel = 0;
  barrier.subresourceRange.levelCount = 1;
  barrier.subresourceRange.baseArrayLayer = 0;
  barrier.subresourceRange.layerCount = 1;
  barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

  vkCmdPipelineBarrier(cb,
                       VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);
}

void FrameManager::transitionLayoutRender(VkImage img, VkCommandBuffer cb) {
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = img;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.baseMipLevel = 0;
  barrier.subresourceRange.levelCount = 1;
  barrier.subresourceRange.baseArrayLayer = 0;
  barrier.subresourceRange.layerCount = 1;
  barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

  vkCmdPipelineBarrier(cb,
                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0,
                       nullptr, 0, nullptr, 1, &barrier);

}

void FrameManager::resolve(VkCommandBuffer cmd, VkImage img) {
  // Transition color image GENERAL -> TRANSFER_SRC_OPTIMAL
  VkImageMemoryBarrier2 colorBarrier{};
  colorBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
  colorBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  colorBarrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
  colorBarrier.dstStageMask = VK_PIPELINE_STAGE_2_RESOLVE_BIT;
  colorBarrier.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
  colorBarrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
  colorBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  colorBarrier.image = meshPass.getOutputImage();
  colorBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  colorBarrier.subresourceRange.baseMipLevel = 0;
  colorBarrier.subresourceRange.levelCount = 1;
  colorBarrier.subresourceRange.baseArrayLayer = 0;
  colorBarrier.subresourceRange.layerCount = 1;

  // Transition swapchain image GENERAL -> TRANSFER_DST_OPTIMAL
  VkImageMemoryBarrier2 swapBarrier{};
  swapBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
  swapBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  swapBarrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
  swapBarrier.dstStageMask = VK_PIPELINE_STAGE_2_RESOLVE_BIT;
  swapBarrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
  swapBarrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
  swapBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  swapBarrier.image = img;
  swapBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  swapBarrier.subresourceRange.baseMipLevel = 0;
  swapBarrier.subresourceRange.levelCount = 1;
  swapBarrier.subresourceRange.baseArrayLayer = 0;
  swapBarrier.subresourceRange.layerCount = 1;

  std::array<VkImageMemoryBarrier2, 2> barriers = {colorBarrier, swapBarrier};

  VkDependencyInfo depInfo{};
  depInfo.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
  depInfo.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
  depInfo.pImageMemoryBarriers = barriers.data();
  vkCmdPipelineBarrier2(cmd, &depInfo);

  VkImageResolve region{};
  region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.srcSubresource.mipLevel = 0;
  region.srcSubresource.baseArrayLayer = 0;
  region.srcSubresource.layerCount = 1;
  region.srcOffset = {0, 0, 0};
  region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.dstSubresource.mipLevel = 0;
  region.dstSubresource.baseArrayLayer = 0;
  region.dstSubresource.layerCount = 1;
  region.dstOffset = {0, 0, 0};
  region.extent = {swapchain->extent.width, swapchain->extent.height, 1};

  vkCmdResolveImage(cmd, meshPass.getOutputImage(),
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    img,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

  VkImageMemoryBarrier2 colorRestoreBarrier{};
  colorRestoreBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
  colorRestoreBarrier.srcStageMask = VK_PIPELINE_STAGE_2_RESOLVE_BIT;
  colorRestoreBarrier.srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
  colorRestoreBarrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  colorRestoreBarrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                                      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
  colorRestoreBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  colorRestoreBarrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
  colorRestoreBarrier.image = meshPass.getOutputImage();
  colorRestoreBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  colorRestoreBarrier.subresourceRange.baseMipLevel = 0;
  colorRestoreBarrier.subresourceRange.levelCount = 1;
  colorRestoreBarrier.subresourceRange.baseArrayLayer = 0;
  colorRestoreBarrier.subresourceRange.layerCount = 1;

  // Transition swapchain image TRANSFER_DST_OPTIMAL -> PRESENT_SRC_KHR
  VkImageMemoryBarrier2 presentBarrier{};
  presentBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
  presentBarrier.srcStageMask = VK_PIPELINE_STAGE_2_RESOLVE_BIT;
  presentBarrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
  presentBarrier.dstStageMask = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
  presentBarrier.dstAccessMask = VK_ACCESS_2_NONE;
  presentBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  presentBarrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  presentBarrier.image = img;
  presentBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  presentBarrier.subresourceRange.baseMipLevel = 0;
  presentBarrier.subresourceRange.levelCount = 1;
  presentBarrier.subresourceRange.baseArrayLayer = 0;
  presentBarrier.subresourceRange.layerCount = 1;

  VkDependencyInfo presentDepInfo{};
  presentDepInfo.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
  std::array<VkImageMemoryBarrier2, 2> finalBarriers = {colorRestoreBarrier,
                                                        presentBarrier};
  presentDepInfo.imageMemoryBarrierCount =
      static_cast<uint32_t>(finalBarriers.size());
  presentDepInfo.pImageMemoryBarriers = finalBarriers.data();
  vkCmdPipelineBarrier2(cmd, &presentDepInfo);

}

// Unneccessary?
void FrameManager::recreateSwapchain() {
  swapchain->recreateSwapChain();
  imageManager.recreateSwapchain();
}

// In the far future: Create pipelines by PipelineKey

void FrameManager::setupSkypassPipeline() {
  PipelineBuilder builder;
  builder.setDefaults(&pipelineManager, PipelineType::Skybox);
  builder.setPipelineDebugLabel("Skypass Pipeline");
  builder.addVertShader("assets/shaders/skyVert.spv");
  builder.addFragShader("assets/shaders/skyFrag.spv");
  builder.disableCulling();
  builder.disableDepthTest();
  builder.disableDepthWrite();
  builder.enablePushConstants(sizeof(SkyPassPushConstant), VK_SHADER_STAGE_FRAGMENT_BIT);
  builder.setAttachmentFormats(1, &swapchain->imageFormat);
  builder.setNoVertexInput();
  builder.build();
}

void FrameManager::setupShadowpassPipeline() {
  PipelineBuilder builder;
  builder.setDefaults(&pipelineManager, PipelineType::Depth);
  builder.setPipelineDebugLabel("Depth Pipeline");
  builder.addVertShader("assets/shaders/shadowVert.spv");
  builder.enablePushConstants(sizeof(MeshPushConstant), VK_SHADER_STAGE_VERTEX_BIT);
  builder.addDescriptor(descriptorAllocator.layouts.camera);
  builder.setVertexFormat(Vertex::getBindingDescription(), Vertex::getAttributeDescriptions());
  builder.enableDepthWrite();
  builder.setAttachmentFormats(0, nullptr, VK_FORMAT_UNDEFINED, VulkanHelper::findDepthFormat(context->physicalDevice));
  builder.setSampleCount(VK_SAMPLE_COUNT_1_BIT);
  builder.build();
}

void FrameManager::setupShadowDescriptor(ImageHandle shadowMap) {
  VkSamplerCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  info.magFilter = VK_FILTER_LINEAR;
  info.minFilter = VK_FILTER_LINEAR;
  info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;

  info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;  // No shadow outside of map

  info.anisotropyEnable = VK_FALSE;
  info.compareEnable = VK_TRUE;
  info.compareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
  info.minLod = 0.0f;
  info.maxLod = 0.0f;
  vkCreateSampler(context->device, &info, nullptr, &shadowSampler);

  descriptorAllocator.allocate(descriptorAllocator.layouts.shadows, &shadowDescriptor, 1, "Shadow descriptor");
  
  VkDescriptorImageInfo imageInfo{};
  imageInfo.sampler = shadowSampler;
  imageInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
  imageInfo.imageView = imageManager.getView(shadowMap);

  VkWriteDescriptorSet write{};
  write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  write.dstSet = shadowDescriptor;
  write.dstBinding = 0;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  write.pImageInfo = &imageInfo;

  vkUpdateDescriptorSets(context->device, 1, &write, 0, nullptr);
}

void FrameManager::setupRenderpasses() {
  ImageHandle color = imageManager.allocate(ImageUsageType::ColorImage, "Color image");
  ImageHandle depth = imageManager.allocate(ImageUsageType::DepthImage, "Depth image");
  shadow = imageManager.allocate(ImageUsageType::ShadowMap, "Shadow map");
  setupShadowDescriptor(shadow);
  setupSkypassPipeline();
  setupShadowpassPipeline();
  skyPass.setAttachments(color);
  shadowPass.setAttachments(shadow);
  meshPass.setAttachments(color, depth);
}
