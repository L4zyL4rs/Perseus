#pragma once
#include "DrawItemAssembler.h"
#include "FrameInfo.h"
#include "ImageManager.h"
#include "SceneState.h"
#include "ShadowPass.h"
#include "DescriptorSetNumbers.h"
#include "RenderInstance.h"
#include <vector>
#include <vulkan/vulkan_core.h>

// Dynamic rendering requires explicit syncing, also at begin of draw
// What handles this?
// Idea: Transition from undefined->first draw is handled by image manager
// Maybe one can also stack "syncing" actions by specifying the next pipeline
// stage? Something like: manager.sync(handle, VK_PIPELINE_STAGE_COLOR...) Then
// it will automatically generate and write the required barrier Maybe read this
// next: https://www.sctheblog.com/blog/vulkan-synchronization/
//
// From the article:
// vkCmdDraw(). Used to render triangles to attachments. Usually does something
// in stages for *_VERTEX_SHADER_BIT and *_FRAGMENT_SHADER_BIT. Depth and
// stencil operations (both tests and writes) are in stages for
// *_EARLY_FRAGMENT_TESTS_BIT and *_LATE_FRAGMENT_TESTS_BIT. We have already
// seen

class MeshPass {
public:
  ImageManager &imageManager;
  PipelineManager& pipelineManager;
  const AssetManager& assetManager;
  DescriptorAllocator& descriptorAllocator;
  ImageHandle colorHandle;
  ImageHandle depthHandle;
  ShadowOutputs& shadows;

  MeshPass(ImageManager &iM, PipelineManager& pM, AssetManager& aM, DescriptorAllocator& dA, ShadowOutputs& sO)
      : imageManager(iM),
        pipelineManager(pM),
        assetManager(aM),
        descriptorAllocator(dA),
        shadows(sO) {}

  void setAttachments(ImageHandle color, ImageHandle depth) {
    colorHandle = color;
    depthHandle = depth;
  }

  void prepare() {}

  VkImage getOutputImage() const {
    return imageManager.getImg(colorHandle);
  }

  void execute(const FrameInfo& frame, FrameRenderInfo& info, SceneState& scene) {
    const VkCommandBuffer& cmd = frame.commandBuffer;
    beginRendering(cmd);
    setViewportScissor(cmd);
    bindStaticResources(frame, scene);
    draw(frame, info, scene);
    vkCmdEndRendering(cmd);
  }

  void beginRendering(VkCommandBuffer cmd) {
    imageManager.sync(cmd, colorHandle,
                 VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                     VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    imageManager.sync(cmd, depthHandle,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                     VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);

    // std::cout << "Using extent with " << manager.swapExtent.height << " x "
    //           << manager.swapExtent.width << "\n";

    VkRenderingAttachmentInfo colorAttachmentInfo{};
    colorAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAttachmentInfo.imageView = imageManager.getView(colorHandle);
    colorAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    colorAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colorAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    VkRenderingAttachmentInfo depthStencilAttachmentInfo{};
    depthStencilAttachmentInfo.sType =
        VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthStencilAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthStencilAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthStencilAttachmentInfo.imageView = imageManager.getView(depthHandle);
    depthStencilAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    depthStencilAttachmentInfo.clearValue = {1.0, 0.0};

    VkRenderingInfoKHR renderInfo{};
    renderInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO_KHR;
    renderInfo.renderArea.offset = {0, 0};
    renderInfo.renderArea.extent = imageManager.swapExtent;
    renderInfo.layerCount = 1;
    renderInfo.colorAttachmentCount = 1;
    renderInfo.pColorAttachments = &colorAttachmentInfo;
    renderInfo.pDepthAttachment = &depthStencilAttachmentInfo;

    vkCmdBeginRendering(cmd, &renderInfo);
  }

  void setViewportScissor(VkCommandBuffer cmd) {
    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(imageManager.swapExtent.width);
    viewport.height = static_cast<float>(imageManager.swapExtent.height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    vkCmdSetViewport(cmd, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = imageManager.swapExtent;
    vkCmdSetScissor(cmd, 0, 1, &scissor);
  }

  void bindStaticResources(const FrameInfo& frame, SceneState& scene) {
    vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineManager.pipeline(PipelineType::Mesh));
    VkDeviceSize offsets[] = {0};
    vkCmdBindVertexBuffers(frame.commandBuffer, 0, 1, &assetManager.getVertexBuffer(), offsets);
    vkCmdBindIndexBuffer(frame.commandBuffer, assetManager.getIndexBuffer(), 0, VK_INDEX_TYPE_UINT32);
    VkDescriptorSet descriptors[] = { scene.getDescriptor(frame.frameNumber), shadows.descriptor };
    vkCmdBindDescriptorSets( frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineManager.getPipelineLayout(PipelineType::Mesh), DescriptorSet::scene, 2, descriptors, 0, nullptr);
  }

  void draw(const FrameInfo& frame, FrameRenderInfo& info, SceneState& scene) {
    for(auto& mesh : info.meshes) {
      drawMesh(frame, mesh);
    }
  }

  void drawMesh(const FrameInfo& frame, const RenderInstance& instance) {
    // TODO: Clean up this mess, related to assetManager update
    const MeshResource& mesh = assetManager.getMesh(instance.mesh);
    vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineManager.getPipelineLayout(PipelineType::Mesh), DescriptorSet::material, 1, &assetManager.getDescriptors(mesh.texture)[0], 0, nullptr);
    MeshPushConstant pushConstant = {instance.transform};
    vkCmdPushConstants(frame.commandBuffer, pipelineManager.getPipelineLayout(PipelineType::Mesh), VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(MeshPushConstant), &pushConstant);
    vkCmdDrawIndexed(frame.commandBuffer, mesh.end - mesh.start + 1, 1,
                     mesh.start, 0, 0);
  }

};
