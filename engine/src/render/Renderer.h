#pragma once

#include "core/Types.h"
#include "render/VulkanContext.h"
#include "render/AccelStruct.h"
#include "render/TextureManager.h"
#include "scene/Scene.h"
#include <functional>
#include <string>
#include <vector>

namespace ra2r {

class Renderer {
public:
    bool Init(VulkanContext* ctx, uint32_t width, uint32_t height, const std::string& shaderDir);
    void Shutdown();

    bool Resize(uint32_t width, uint32_t height);

    // Sync scene materials and bindless textures into GPU descriptors (call after Scene::Load)
    void UploadMaterialsAndTextures(const Scene& scene, const TextureManager& texMgr);

    // Render one complete 4K Hardware-RT frame (optional overlayFn draws HUD onto ldrOutput_ before present/capture)
    bool RenderFrame(const Scene& scene,
                     AccelStructManager& accelMgr,
                     PassTimingsMs& outTimings,
                     const std::function<void(VkCommandBuffer cmd)>& overlayFn = nullptr);

    VkSampler ClampSampler() const { return linearClampSampler_; }

    // Save current rendered LDR frame (RGBA8) directly to PNG on disk
    bool SaveScreenshotPNG(const std::string& outPath);

    // Fast raw RGBA8 GPU->CPU readback (width*height*4 bytes) for real-time FFmpeg rawvideo piping!
    const void* ReadbackMappedRGBA();
    bool ReadbackRGBA(void* dstRgba);

    uint32_t Width() const { return width_; }
    uint32_t Height() const { return height_; }

private:
    bool CreateRenderTargets();
    void DestroyRenderTargets();
    bool CreateDescriptorLayoutsAndPools();
    bool CreatePipelines(const std::string& shaderDir);
    void UpdatePassDescriptorSets();

    VulkanContext* ctx_ = nullptr;
    uint32_t width_ = 1920;
    uint32_t height_ = 1080;
    uint64_t frameCounter_ = 0;

    // Samplers
    VkSampler linearWrapSampler_ = VK_NULL_HANDLE;
    VkSampler linearClampSampler_ = VK_NULL_HANDLE;

    // G-Buffer & Lighting Render Targets
    AllocatedImage gAlbedo_;
    AllocatedImage gNormal_;
    AllocatedImage prevNormal_;
    AllocatedImage gORM_;
    AllocatedImage gEmissive_;
    AllocatedImage gMotion_;
    AllocatedImage gDepth_;
    AllocatedImage gWaterNormalDepth_;

    AllocatedImage rtDirect_;
    AllocatedImage rtDiff_;
    AllocatedImage rtSpec_;

    // Temporal History Ping-Pong [2]
    AllocatedImage histDiff_[2]{};
    AllocatedImage histSpec_[2]{};
    AllocatedImage histDirect_[2]{};
    AllocatedImage histMeta_[2]{};

    // À-Trous Ping-Pong
    AllocatedImage atrousADiff_;
    AllocatedImage atrousASpec_;
    AllocatedImage atrousBDiff_;
    AllocatedImage atrousBSpec_;

    // 3D VFX, HDR Scene, Bloom Pyramid (5 mips), Final LDR Output
    AllocatedImage vfxColor_;
    AllocatedImage hdrScene_;
    AllocatedImage dummyHdrStorage_;
    AllocatedImage dummyLdrStorage_;
    AllocatedImage ldrOutput_;

    static constexpr uint32_t BLOOM_MIPS = 5;
    AllocatedImage bloomDown_[BLOOM_MIPS]{};
    AllocatedImage bloomUp_[BLOOM_MIPS - 1]{};

    // Per-frame GPU buffers [2]
    struct FrameResources {
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence inFlightFence = VK_NULL_HANDLE;
        VkSemaphore imageAvailSem = VK_NULL_HANDLE;
        VkSemaphore renderDoneSem = VK_NULL_HANDLE;
        VkQueryPool timestampPool = VK_NULL_HANDLE;

        AllocatedBuffer uboBuffer;
        AllocatedBuffer instanceBuffer;
        AllocatedBuffer lightBuffer;
        AllocatedBuffer vfxVertexBuffer;
        VkDescriptorSet set0 = VK_NULL_HANDLE;
    };
    FrameResources frames_[2]{};

    AllocatedBuffer materialBuffer_;
    AllocatedBuffer readbackBuffer_;

    // Descriptor Pool & Layouts
    VkDescriptorPool descPool_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout set0Layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout rtSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout temporalSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout atrousSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout bloomSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout compositeSetLayout_ = VK_NULL_HANDLE;

    // Pass Descriptor Sets
    VkDescriptorSet rtSet_ = VK_NULL_HANDLE;
    VkDescriptorSet temporalSets_[2]{};
    VkDescriptorSet atrousIter0Sets_[2]{};
    VkDescriptorSet atrousIter1Set_ = VK_NULL_HANDLE;
    VkDescriptorSet atrousIter2Set_ = VK_NULL_HANDLE;
    VkDescriptorSet bloomDownSets_[BLOOM_MIPS]{};
    VkDescriptorSet bloomUpSets_[BLOOM_MIPS - 1]{};
    VkDescriptorSet compositeStage0Sets_[2]{};
    VkDescriptorSet compositeStage1Sets_[2]{};

    // Pipeline Layouts & Pipelines
    VkPipelineLayout gbufferPipeLayout_ = VK_NULL_HANDLE;
    VkPipeline gbufferPipeline_ = VK_NULL_HANDLE;
    VkPipeline waterPipeline_ = VK_NULL_HANDLE;
    VkPipeline vfxPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout rtPipeLayout_ = VK_NULL_HANDLE;
    VkPipeline rtPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout temporalPipeLayout_ = VK_NULL_HANDLE;
    VkPipeline temporalPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout atrousPipeLayout_ = VK_NULL_HANDLE;
    VkPipeline atrousPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout bloomPipeLayout_ = VK_NULL_HANDLE;
    VkPipeline bloomDownPipeline_ = VK_NULL_HANDLE;
    VkPipeline bloomUpPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout compositePipeLayout_ = VK_NULL_HANDLE;
    VkPipeline compositePipeline_ = VK_NULL_HANDLE;
};

} // namespace ra2r
