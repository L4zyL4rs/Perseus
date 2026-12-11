#pragma once
#include "FrameRenderInfo.h"
#include "renderObject.h"
#include "FontRenderer.h"
#include "FrameScheduler.h"
#include "ImageManager.h"
#include "MeshPass.h"
#include "SkyPass.h"
#include "ShadowPass.h"
#include "SceneState.h"

extern uint32_t MAX_OBJECTS;

class FrameManager {
public:
    Swapchain* swapchain{};
    RenderContext* context{};
    AppWindow* window{};
    PipelineManager pipelineManager;
    FrameScheduler scheduler;
    DescriptorAllocator descriptorAllocator;
    AssetManager assetManager;
    ObjectManager objectManager;
    FontRenderer fontRenderer;
    ImageManager& imageManager;
    MeshPass meshPass;
    SkyPass skyPass;
    ShadowPass shadowPass;
    std::vector<DrawItem> drawItems;
    std::thread physicsThread{};
    std::atomic<bool> MAIN_LOOP_RUNNING = false;
    SceneState sceneState;
    VkSampler shadowSampler{};
    ImageHandle shadow{};
    VkDescriptorSet shadowDescriptor{};

    FrameManager(Swapchain* s);
    void cleanup();
    void draw2(FrameRenderInfo& info);
    void createCommandBuffers();
    void recordCommandBuffer(VkCommandBuffer commandBuffer, uint32_t imageIndex);
    void draw(FrameRenderInfo& renderInfo);
    void createSyncObjects();
    // Insane naming
    void drawDrawItems(const std::vector<DrawItem>& items, VkCommandBuffer commandBuffer, uint32_t currentFrame);
private:
    void transitionLayoutPresent(VkImage img, VkCommandBuffer cb);
    void transitionLayoutRender(VkImage img, VkCommandBuffer cb);
    void resolve(VkCommandBuffer cmd, VkImage img);
    void setupSkypassPipeline();
    void setupShadowpassPipeline();
    void recreateSwapchain();
    void updateScene(FrameRenderInfo& info);
    void setupRenderpasses();
    void assembleDrawItems(FrameRenderInfo& renderInfo);
    void setupShadowDescriptor(ImageHandle shadowMap);
};
