#pragma once
#include "AssetManager.h"
#include "DrawItemAssembler.h"
#include "FrameInfo.h"
#include "FrameRenderInfo.h"
#include "SceneState.h"
#include "PipelineBuilder.h"
#include "DescriptorSetNumbers.h"
#include <vulkan/vulkan_core.h>

struct ShadowOutputs {
  VkDescriptorSet descriptor;
};

class ShadowPass {
public:
  ImageManager &imageManager;
  ImageHandle shadowMap;
  PipelineManager &pipelineManager;
  const AssetManager &assetManager;
  DescriptorAllocator &descriptorAllocator;
  ShadowOutputs outputs;
  VkSampler shadowSampler{};

  ShadowPass(ImageManager &iM, PipelineManager &pM, const AssetManager &aM,
             DescriptorAllocator &dA)
      : imageManager(iM),
        pipelineManager(pM),
        assetManager(aM),
        descriptorAllocator(dA) {
    shadowMap = imageManager.allocate(ImageUsageType::ShadowMap, "Shadow map");
    setupShadowpassPipeline();
    setupShadowDescriptor();
  }

  ~ShadowPass() {
    vkDestroySampler(imageManager.context.device, shadowSampler, nullptr); 
  } 

  void setAttachments(ImageHandle shadowMap) { this->shadowMap = shadowMap; }

  void prepare(SceneState& scene) {
    preselectLights(scene);
  }

  VkImage getOutputImage() const {
    return imageManager.getImg(shadowMap);
  }

  void execute(const FrameInfo &frame, FrameRenderInfo &info,
               SceneState &scene) {
    const VkCommandBuffer &cmd = frame.commandBuffer;
    beginRendering(cmd);
    setViewportScissor(cmd);
    bindStaticResources(frame, scene);
    drawShadows(frame, info, scene);
    vkCmdEndRendering(cmd);
  }

  void beginRendering(VkCommandBuffer cmd) {
    imageManager.sync(cmd, shadowMap,
                      VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                          VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                          VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT_KHR);
    VkRenderingAttachmentInfo shadowAttachmentInfo{};
    shadowAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    shadowAttachmentInfo.imageView = imageManager.getView(shadowMap);
    shadowAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    shadowAttachmentInfo.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    shadowAttachmentInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    shadowAttachmentInfo.clearValue = {1.0, 0.0};

    VkRenderingInfo renderInfo{};
    renderInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    renderInfo.renderArea.offset = {0, 0};
    renderInfo.renderArea.extent = imageManager.getExtent(shadowMap);
    renderInfo.layerCount = 1;
    renderInfo.colorAttachmentCount = 0;
    renderInfo.pColorAttachments = nullptr;
    renderInfo.pDepthAttachment = &shadowAttachmentInfo;

    vkCmdBeginRendering(cmd, &renderInfo);
  }

  void bindStaticResources(const FrameInfo &frame, SceneState &scene) {
    vkCmdBindPipeline(
        frame.commandBuffer, 
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        pipelineManager.pipeline(PipelineType::Depth));
    VkDeviceSize offsets[] = {0};
    vkCmdBindVertexBuffers(frame.commandBuffer, 0, 1,
                           &assetManager.getVertexBuffer(), offsets);
    vkCmdBindIndexBuffer(
        frame.commandBuffer, 
        assetManager.getIndexBuffer(), 
        0,
        VK_INDEX_TYPE_UINT32);
    VkDescriptorSet descriptors[] = {scene.getDescriptor(frame.frameNumber)};
    vkCmdBindDescriptorSets(
        frame.commandBuffer, 
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        pipelineManager.getPipelineLayout(PipelineType::Depth), 
        DescriptorSet::scene, 
        1,
        descriptors, 
        0, 
        nullptr);
  }

  void drawShadows(const FrameInfo &frame, const FrameRenderInfo &info,
                   const SceneState &scene) {
    std::span<const LightSource> lights(scene.ubo.lights, scene.ubo.lightCount.x);
    for (auto& light : lights) {
      if(light.shadowMapIndex == -1) {
        continue;
      }
      for (auto &mesh : info.meshes) {
        drawShadow(frame, mesh, light);
      }
    }
  }

  void drawShadow(const FrameInfo &frame, 
                  const RenderInstance &instance,
                  const LightSource &light) {
    const MeshResource mesh = assetManager.getMesh(instance.mesh);
    VkDescriptorSet descriptors[] = {
        outputs.descriptor,
        assetManager.getDescriptors(mesh.texture)[frame.frameNumber]};
    vkCmdBindDescriptorSets(
        frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        pipelineManager.getPipelineLayout(PipelineType::Depth), DescriptorSet::shadows, 2,
        descriptors, 0, nullptr);

    // Use another push constant here, pass light transform
    MeshPushConstant pushConstanst{instance.transform};
    vkCmdPushConstants(frame.commandBuffer,
                       pipelineManager.getPipelineLayout(PipelineType::Depth),
                       VK_SHADER_STAGE_VERTEX_BIT, 0,
                       pipelineManager.pushConstantSizes[PipelineType::Depth],
                       &pushConstanst);
    vkCmdDrawIndexed(frame.commandBuffer, mesh.end - mesh.start + 1, 1,
                     mesh.start, 0, 0);
  }

  // Placeholder for more sophisticated function
  // Just uses first light in scene for now
  void preselectLights(SceneState &scene) {
    LightSource *lights = scene.ubo.lights;
    const int count = scene.ubo.lightCount.x;

    // TODO: Selection logic here

    lights[0].shadowMapIndex = 0;
  }

  void setViewportScissor(VkCommandBuffer cmd) {
    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width =
        static_cast<float>(imageManager.getExtent(shadowMap).width);
    viewport.height =
        static_cast<float>(imageManager.getExtent(shadowMap).height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    vkCmdSetViewport(cmd, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = imageManager.getExtent(shadowMap);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
  }

  void setupShadowDescriptor() {
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;

    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    info.borderColor =
        VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE; // No shadow outside of map

    info.anisotropyEnable = VK_FALSE;
    info.compareEnable = VK_TRUE;
    info.compareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    info.minLod = 0.0f;
    info.maxLod = 0.0f;
    vkCreateSampler(imageManager.context.device, &info, nullptr,
                    &shadowSampler);

    descriptorAllocator.allocate(descriptorAllocator.layouts.shadows,
                                 &outputs.descriptor, 1, "Shadow descriptor");

    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = shadowSampler;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    imageInfo.imageView = imageManager.getView(shadowMap);

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = outputs.descriptor;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &imageInfo;

    vkUpdateDescriptorSets(imageManager.context.device, 1, &write, 0, nullptr);
  }

  void setupShadowpassPipeline() {
    PipelineBuilder builder;
    builder.setDefaults(&pipelineManager, PipelineType::Depth);
    builder.setPipelineDebugLabel("Depth Pipeline");
    builder.addVertShader("assets/shaders/shadowVert.spv");
    builder.enablePushConstants(sizeof(MeshPushConstant), VK_SHADER_STAGE_VERTEX_BIT);
    builder.addDescriptor(descriptorAllocator.layouts.camera);
    builder.setVertexFormat(Vertex::getBindingDescription(), Vertex::getAttributeDescriptions());
    builder.enableDepthWrite();
    builder.setAttachmentFormats(0, nullptr, VK_FORMAT_UNDEFINED, VulkanHelper::findDepthFormat(imageManager.context.physicalDevice));
    builder.setSampleCount(VK_SAMPLE_COUNT_1_BIT);
    builder.build();
  }
};
