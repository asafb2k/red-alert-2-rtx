#include "render/Renderer.h"
#include "render/PipelineUtils.h"
#include "core/Log.h"

#include <stb_image_write.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>

namespace ra2r {

namespace {

constexpr uint32_t MAX_INSTANCES = 4096;
constexpr uint32_t MAX_MATERIALS = 1024;
constexpr uint32_t MAX_LIGHTS    = 128;
constexpr uint32_t MAX_VFX_VERTS = 65536;

VkDescriptorSetLayoutBinding MakeBinding(uint32_t b, VkDescriptorType t, VkShaderStageFlags s, uint32_t count = 1) {
    VkDescriptorSetLayoutBinding bind{};
    bind.binding = b;
    bind.descriptorType = t;
    bind.descriptorCount = count;
    bind.stageFlags = s;
    return bind;
}

VkWriteDescriptorSet WriteImg(VkDescriptorSet set, uint32_t binding, VkDescriptorType type,
                              const VkDescriptorImageInfo* info) {
    VkWriteDescriptorSet w{};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set;
    w.dstBinding = binding;
    w.descriptorCount = 1;
    w.descriptorType = type;
    w.pImageInfo = info;
    return w;
}

} // namespace

bool Renderer::Init(VulkanContext* ctx, uint32_t width, uint32_t height, const std::string& shaderDir) {
    ctx_ = ctx;
    width_ = width;
    height_ = height;

    // Create linear wrap (16x aniso) & linear clamp samplers
    VkSamplerCreateInfo sCI{};
    sCI.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sCI.magFilter = VK_FILTER_LINEAR;
    sCI.minFilter = VK_FILTER_LINEAR;
    sCI.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sCI.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sCI.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sCI.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sCI.anisotropyEnable = VK_TRUE;
    sCI.maxAnisotropy = 16.0f;
    sCI.maxLod = VK_LOD_CLAMP_NONE;
    vkCreateSampler(ctx_->Device(), &sCI, nullptr, &linearWrapSampler_);

    sCI.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sCI.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sCI.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sCI.anisotropyEnable = VK_FALSE;
    sCI.maxAnisotropy = 1.0f;
    vkCreateSampler(ctx_->Device(), &sCI, nullptr, &linearClampSampler_);

    // Allocate persistent Material SSBO
    materialBuffer_ = ctx_->CreateBuffer(
        sizeof(GpuMaterial) * MAX_MATERIALS,
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);

    // Per-frame sync, command buffers, GPU timestamp pools, and dynamic SSBO/UBOs
    for (int i = 0; i < 2; ++i) {
        auto& f = frames_[i];
        VkCommandBufferAllocateInfo cbAI{};
        cbAI.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbAI.commandPool = ctx_->CommandPool();
        cbAI.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbAI.commandBufferCount = 1;
        vkAllocateCommandBuffers(ctx_->Device(), &cbAI, &f.cmd);

        VkFenceCreateInfo fCI{};
        fCI.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fCI.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateFence(ctx_->Device(), &fCI, nullptr, &f.inFlightFence);

        VkSemaphoreCreateInfo semCI{};
        semCI.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        vkCreateSemaphore(ctx_->Device(), &semCI, nullptr, &f.imageAvailSem);
        vkCreateSemaphore(ctx_->Device(), &semCI, nullptr, &f.renderDoneSem);

        VkQueryPoolCreateInfo qpCI{};
        qpCI.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        qpCI.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qpCI.queryCount = 8;
        vkCreateQueryPool(ctx_->Device(), &qpCI, nullptr, &f.timestampPool);

        f.uboBuffer = ctx_->CreateBuffer(
            sizeof(FrameUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);

        f.instanceBuffer = ctx_->CreateBuffer(
            sizeof(GpuInstance) * MAX_INSTANCES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);

        f.lightBuffer = ctx_->CreateBuffer(
            sizeof(GpuLight) * MAX_LIGHTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);

        f.vfxVertexBuffer = ctx_->CreateBuffer(
            sizeof(VfxVertex) * MAX_VFX_VERTS, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    }

    if (!CreateDescriptorLayoutsAndPools()) return false;
    if (!CreateRenderTargets()) return false;
    if (!CreatePipelines(shaderDir)) return false;
    UpdatePassDescriptorSets();

    RA2R_INFO("Renderer initialized (%ux%u, 4-Pass Deferred + VK_KHR_ray_query + SVGF Denoiser + Bloom + AgX)",
              width_, height_);
    return true;
}

bool Renderer::CreateDescriptorLayoutsAndPools() {
    VkDevice dev = ctx_->Device();

    // Set 0: Global Scene + TLAS + Bindless Textures
    {
        std::array<VkDescriptorSetLayoutBinding, 8> b = {
            MakeBinding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_ALL),
            MakeBinding(1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_ALL),
            MakeBinding(3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_ALL),
            MakeBinding(4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(5, VK_DESCRIPTOR_TYPE_SAMPLER, VK_SHADER_STAGE_ALL),
            MakeBinding(6, VK_DESCRIPTOR_TYPE_SAMPLER, VK_SHADER_STAGE_ALL),
            MakeBinding(7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_ALL, MAX_BINDLESS_TEXTURES)
        };
        std::array<VkDescriptorBindingFlags, 8> flags{};
        flags[7] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;

        VkDescriptorSetLayoutBindingFlagsCreateInfo bfCI{};
        bfCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
        bfCI.bindingCount = static_cast<uint32_t>(flags.size());
        bfCI.pBindingFlags = flags.data();

        VkDescriptorSetLayoutCreateInfo ci{};
        ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        ci.pNext = &bfCI;
        ci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
        ci.bindingCount = static_cast<uint32_t>(b.size());
        ci.pBindings = b.data();
        if (vkCreateDescriptorSetLayout(dev, &ci, nullptr, &set0Layout_) != VK_SUCCESS) return false;
    }

    // Set 1: RT Lighting
    {
        std::array<VkDescriptorSetLayoutBinding, 9> b = {
            MakeBinding(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(3, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(6, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(7, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(8, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
        };
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = static_cast<uint32_t>(b.size());
        ci.pBindings = b.data();
        if (vkCreateDescriptorSetLayout(dev, &ci, nullptr, &rtSetLayout_) != VK_SUCCESS) return false;
    }

    // Set 1: Temporal Denoise
    {
        std::array<VkDescriptorSetLayoutBinding, 15> b = {
            MakeBinding(0,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(1,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(2,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(3,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(4,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(5,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(6,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(7,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(8,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(9,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(10, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(11, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(12, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(13, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(14, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
        };
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = static_cast<uint32_t>(b.size());
        ci.pBindings = b.data();
        if (vkCreateDescriptorSetLayout(dev, &ci, nullptr, &temporalSetLayout_) != VK_SUCCESS) return false;
    }

    // Set 1: À-Trous Spatial Denoise
    {
        std::array<VkDescriptorSetLayoutBinding, 7> b = {
            MakeBinding(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(3, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(5, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(6, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
        };
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = static_cast<uint32_t>(b.size());
        ci.pBindings = b.data();
        if (vkCreateDescriptorSetLayout(dev, &ci, nullptr, &atrousSetLayout_) != VK_SUCCESS) return false;
    }

    // Set 1: Bloom Down/Up
    {
        std::array<VkDescriptorSetLayoutBinding, 3> b = {
            MakeBinding(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
        };
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = static_cast<uint32_t>(b.size());
        ci.pBindings = b.data();
        if (vkCreateDescriptorSetLayout(dev, &ci, nullptr, &bloomSetLayout_) != VK_SUCCESS) return false;
    }

    // Set 1: Composite Stage 0 & 1
    {
        std::array<VkDescriptorSetLayoutBinding, 14> b = {
            MakeBinding(0,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(1,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(2,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(3,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(4,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(5,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(6,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(7,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(8,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(9,  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(10, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(11, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(12, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
            MakeBinding(13, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT),
        };
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = static_cast<uint32_t>(b.size());
        ci.pBindings = b.data();
        if (vkCreateDescriptorSetLayout(dev, &ci, nullptr, &compositeSetLayout_) != VK_SUCCESS) return false;
    }

    // Descriptor Pool
    std::array<VkDescriptorPoolSize, 6> poolSizes = {{
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 16},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 32},
        {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 8},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 16},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, MAX_BINDLESS_TEXTURES * 2 + 256},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 128},
    }};
    VkDescriptorPoolCreateInfo pCI{};
    pCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pCI.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pCI.maxSets = 64;
    pCI.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
    pCI.pPoolSizes = poolSizes.data();
    if (vkCreateDescriptorPool(dev, &pCI, nullptr, &descPool_) != VK_SUCCESS) return false;

    auto allocSet = [&](VkDescriptorSetLayout layout) -> VkDescriptorSet {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = descPool_;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &layout;
        VkDescriptorSet s = VK_NULL_HANDLE;
        vkAllocateDescriptorSets(dev, &ai, &s);
        return s;
    };

    for (int i = 0; i < 2; ++i) {
        frames_[i].set0 = allocSet(set0Layout_);
        temporalSets_[i] = allocSet(temporalSetLayout_);
        atrousIter0Sets_[i] = allocSet(atrousSetLayout_);
        compositeStage0Sets_[i] = allocSet(compositeSetLayout_);
        compositeStage1Sets_[i] = allocSet(compositeSetLayout_);
    }
    rtSet_ = allocSet(rtSetLayout_);
    atrousIter1Set_ = allocSet(atrousSetLayout_);
    atrousIter2Set_ = allocSet(atrousSetLayout_);
    for (uint32_t m = 0; m < BLOOM_MIPS; ++m) bloomDownSets_[m] = allocSet(bloomSetLayout_);
    for (uint32_t m = 0; m < BLOOM_MIPS - 1; ++m) bloomUpSets_[m] = allocSet(bloomSetLayout_);

    // Write static buffers & samplers into Set 0 [0..1]
    for (int i = 0; i < 2; ++i) {
        VkDescriptorBufferInfo uboInfo{frames_[i].uboBuffer.buffer, 0, sizeof(FrameUBO)};
        VkDescriptorBufferInfo instInfo{frames_[i].instanceBuffer.buffer, 0, sizeof(GpuInstance) * MAX_INSTANCES};
        VkDescriptorBufferInfo matInfo{materialBuffer_.buffer, 0, sizeof(GpuMaterial) * MAX_MATERIALS};
        VkDescriptorBufferInfo lightInfo{frames_[i].lightBuffer.buffer, 0, sizeof(GpuLight) * MAX_LIGHTS};
        VkDescriptorImageInfo wrapSamp{linearWrapSampler_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo clampSamp{linearClampSampler_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};

        std::array<VkWriteDescriptorSet, 6> w{};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, frames_[i].set0, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &uboInfo, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, frames_[i].set0, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &instInfo, nullptr};
        w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, frames_[i].set0, 3, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &matInfo, nullptr};
        w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, frames_[i].set0, 4, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &lightInfo, nullptr};
        w[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, frames_[i].set0, 5, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &wrapSamp, nullptr, nullptr};
        w[5] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, frames_[i].set0, 6, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &clampSamp, nullptr, nullptr};
        vkUpdateDescriptorSets(dev, static_cast<uint32_t>(w.size()), w.data(), 0, nullptr);
    }

    return true;
}

bool Renderer::CreateRenderTargets() {
    auto mkColor = [&](VkFormat fmt, VkImageUsageFlags usage, uint32_t w, uint32_t h) {
        return ctx_->CreateImage(w, h, fmt, usage, VK_IMAGE_ASPECT_COLOR_BIT, 1);
    };

    VkImageUsageFlags gUsage   = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    VkImageUsageFlags csUsage  = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

    gAlbedo_           = mkColor(VK_FORMAT_R8G8B8A8_UNORM,      gUsage, width_, height_);
    gNormal_           = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, gUsage, width_, height_);
    prevNormal_        = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, width_, height_);
    gORM_              = mkColor(VK_FORMAT_R8G8B8A8_UNORM,      gUsage, width_, height_);
    gEmissive_         = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, gUsage, width_, height_);
    gMotion_           = mkColor(VK_FORMAT_R16G16_SFLOAT,       gUsage, width_, height_);
    gWaterNormalDepth_ = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, gUsage, width_, height_);
    vfxColor_          = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, gUsage, width_, height_);

    gDepth_ = ctx_->CreateImage(width_, height_, VK_FORMAT_D32_SFLOAT,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT, 1);

    rtDirect_     = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
    rtDiff_       = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
    rtSpec_       = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);

    for (int i = 0; i < 2; ++i) {
        histDiff_[i]   = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
        histSpec_[i]   = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
        histDirect_[i] = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
        histMeta_[i]   = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
    }

    atrousADiff_ = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
    atrousASpec_ = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
    atrousBDiff_ = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
    atrousBSpec_ = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);

    hdrScene_        = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, width_, height_);
    dummyHdrStorage_ = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 1, 1);
    dummyLdrStorage_ = mkColor(VK_FORMAT_R8G8B8A8_UNORM,      VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 1, 1);
    ldrOutput_       = mkColor(VK_FORMAT_R8G8B8A8_UNORM,
                               VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                               VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                               width_, height_);

    // Bloom pyramid (5 levels: W/2 .. W/32)
    uint32_t bw = std::max(1u, width_ / 2);
    uint32_t bh = std::max(1u, height_ / 2);
    for (uint32_t m = 0; m < BLOOM_MIPS; ++m) {
        bloomDown_[m] = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, bw, bh);
        if (m < BLOOM_MIPS - 1) {
            bloomUp_[m] = mkColor(VK_FORMAT_R16G16B16A16_SFLOAT, csUsage, bw, bh);
        }
        bw = std::max(1u, bw / 2);
        bh = std::max(1u, bh / 2);
    }

    // Staging readback buffer for 4K PNG capture
    readbackBuffer_ = ctx_->CreateBuffer(
        static_cast<VkDeviceSize>(width_) * height_ * 4,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);

    // Initialize history & dummy images to valid layouts so frame 0 has 0 validation errors
    ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
        auto initRead = [&](VkImage im) {
            TransitionImage(cmd, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_PIPELINE_STAGE_2_NONE, 0,
                            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        };
        auto initGen = [&](VkImage im) {
            TransitionImage(cmd, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                            VK_PIPELINE_STAGE_2_NONE, 0,
                            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        };
        initRead(prevNormal_.image);
        for (int i = 0; i < 2; ++i) {
            initRead(histDiff_[i].image);
            initRead(histSpec_[i].image);
            initRead(histDirect_[i].image);
            initRead(histMeta_[i].image);
        }
        initGen(dummyHdrStorage_.image);
        initGen(dummyLdrStorage_.image);
    });

    frameCounter_ = 0;
    return true;
}

void Renderer::DestroyRenderTargets() {
    auto d = [&](AllocatedImage& im) { ctx_->DestroyImage(im); };
    d(gAlbedo_); d(gNormal_); d(prevNormal_); d(gORM_); d(gEmissive_);
    d(gMotion_); d(gDepth_); d(gWaterNormalDepth_); d(vfxColor_);
    d(rtDirect_); d(rtDiff_); d(rtSpec_);
    for (int i = 0; i < 2; ++i) {
        d(histDiff_[i]); d(histSpec_[i]); d(histDirect_[i]); d(histMeta_[i]);
    }
    d(atrousADiff_); d(atrousASpec_); d(atrousBDiff_); d(atrousBSpec_);
    d(hdrScene_); d(dummyHdrStorage_); d(dummyLdrStorage_); d(ldrOutput_);
    for (uint32_t m = 0; m < BLOOM_MIPS; ++m) d(bloomDown_[m]);
    for (uint32_t m = 0; m < BLOOM_MIPS - 1; ++m) d(bloomUp_[m]);
    ctx_->DestroyBuffer(readbackBuffer_);
}

bool Renderer::CreatePipelines(const std::string& shaderDir) {
    VkDevice dev = ctx_->Device();

    // 1. G-Buffer, Water & VFX Graphics Pipeline Layout
    {
        VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(uint32_t)};
        VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        ci.setLayoutCount = 1;
        ci.pSetLayouts = &set0Layout_;
        ci.pushConstantRangeCount = 1;
        ci.pPushConstantRanges = &pc;
        if (vkCreatePipelineLayout(dev, &ci, nullptr, &gbufferPipeLayout_) != VK_SUCCESS) return false;
    }

    // Helper for Vertex input (48-byte Vertex)
    VkVertexInputBindingDescription vBind{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    std::array<VkVertexInputAttributeDescription, 3> vAttrs = {{
        {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
        {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32},
    }};
    VkPipelineVertexInputStateCreateInfo vInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vInput.vertexBindingDescriptionCount = 1;
    vInput.pVertexBindingDescriptions = &vBind;
    vInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(vAttrs.size());
    vInput.pVertexAttributeDescriptions = vAttrs.data();

    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rast{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rast.polygonMode = VK_POLYGON_MODE_FILL;
    rast.cullMode = VK_CULL_MODE_NONE; // supports single & double sided cleanly
    rast.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rast.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    std::array<VkDynamicState, 2> dynStates = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = static_cast<uint32_t>(dynStates.size());
    dyn.pDynamicStates = dynStates.data();

    // 1a. G-Buffer Pipeline (5 color attachments + D32 depth)
    {
        VkShaderModule vs = LoadShaderModule(dev, shaderDir + "/gbuffer.vert.spv");
        VkShaderModule fs = LoadShaderModule(dev, shaderDir + "/gbuffer.frag.spv");
        if (!vs || !fs) return false;

        std::array<VkPipelineShaderStageCreateInfo, 2> stages = {{
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr},
        }};

        std::array<VkFormat, 5> colorFmts = {
            VK_FORMAT_R8G8B8A8_UNORM,
            VK_FORMAT_R16G16B16A16_SFLOAT,
            VK_FORMAT_R8G8B8A8_UNORM,
            VK_FORMAT_R16G16B16A16_SFLOAT,
            VK_FORMAT_R16G16_SFLOAT
        };
        VkPipelineRenderingCreateInfo rendCI{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendCI.colorAttachmentCount = static_cast<uint32_t>(colorFmts.size());
        rendCI.pColorAttachmentFormats = colorFmts.data();
        rendCI.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

        std::array<VkPipelineColorBlendAttachmentState, 5> blends{};
        for (auto& b : blends) b.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = static_cast<uint32_t>(blends.size());
        cb.pAttachments = blends.data();

        VkGraphicsPipelineCreateInfo gCI{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gCI.pNext = &rendCI;
        gCI.stageCount = 2;
        gCI.pStages = stages.data();
        gCI.pVertexInputState = &vInput;
        gCI.pInputAssemblyState = &ia;
        gCI.pViewportState = &vp;
        gCI.pRasterizationState = &rast;
        gCI.pMultisampleState = &ms;
        gCI.pDepthStencilState = &ds;
        gCI.pColorBlendState = &cb;
        gCI.pDynamicState = &dyn;
        gCI.layout = gbufferPipeLayout_;

        VkResult r = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gCI, nullptr, &gbufferPipeline_);
        vkDestroyShaderModule(dev, vs, nullptr);
        vkDestroyShaderModule(dev, fs, nullptr);
        if (r != VK_SUCCESS) return false;
    }

    // 1b. Water Surface Pipeline (depth-tested against opaque gDepth, depthWrite=OFF)
    {
        VkShaderModule vs = LoadShaderModule(dev, shaderDir + "/water.vert.spv");
        VkShaderModule fs = LoadShaderModule(dev, shaderDir + "/water.frag.spv");
        if (!vs || !fs) return false;

        std::array<VkPipelineShaderStageCreateInfo, 2> stages = {{
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr},
        }};

        VkFormat wFmt = VK_FORMAT_R16G16B16A16_SFLOAT;
        VkPipelineRenderingCreateInfo rendCI{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendCI.colorAttachmentCount = 1;
        rendCI.pColorAttachmentFormats = &wFmt;
        rendCI.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

        VkPipelineDepthStencilStateCreateInfo dsWater = ds;
        dsWater.depthWriteEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &blend;

        VkVertexInputAttributeDescription waterAttr{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
        VkPipelineVertexInputStateCreateInfo waterInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        waterInput.vertexBindingDescriptionCount = 1;
        waterInput.pVertexBindingDescriptions = &vBind;
        waterInput.vertexAttributeDescriptionCount = 1;
        waterInput.pVertexAttributeDescriptions = &waterAttr;

        VkGraphicsPipelineCreateInfo gCI{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gCI.pNext = &rendCI;
        gCI.stageCount = 2;
        gCI.pStages = stages.data();
        gCI.pVertexInputState = &waterInput;
        gCI.pInputAssemblyState = &ia;
        gCI.pViewportState = &vp;
        gCI.pRasterizationState = &rast;
        gCI.pMultisampleState = &ms;
        gCI.pDepthStencilState = &dsWater;
        gCI.pColorBlendState = &cb;
        gCI.pDynamicState = &dyn;
        gCI.layout = gbufferPipeLayout_;

        VkResult r = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gCI, nullptr, &waterPipeline_);
        vkDestroyShaderModule(dev, vs, nullptr);
        vkDestroyShaderModule(dev, fs, nullptr);
        if (r != VK_SUCCESS) return false;
    }

    // 1c. 3D Volumetric VFX Pipeline (additive HDR glow, depth-tested against gDepth)
    {
        VkShaderModule vs = LoadShaderModule(dev, shaderDir + "/vfx.vert.spv");
        VkShaderModule fs = LoadShaderModule(dev, shaderDir + "/vfx.frag.spv");
        if (!vs || !fs) return false;

        std::array<VkPipelineShaderStageCreateInfo, 2> stages = {{
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr},
        }};

        VkVertexInputBindingDescription vfxBind{0, sizeof(VfxVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        std::array<VkVertexInputAttributeDescription, 3> vfxAttrs = {{
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(VfxVertex, pos)},
            {1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(VfxVertex, uv)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(VfxVertex, color)},
        }};
        VkPipelineVertexInputStateCreateInfo vfxInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vfxInput.vertexBindingDescriptionCount = 1;
        vfxInput.pVertexBindingDescriptions = &vfxBind;
        vfxInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(vfxAttrs.size());
        vfxInput.pVertexAttributeDescriptions = vfxAttrs.data();

        VkFormat vfxFmt = VK_FORMAT_R16G16B16A16_SFLOAT;
        VkPipelineRenderingCreateInfo rendCI{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendCI.colorAttachmentCount = 1;
        rendCI.pColorAttachmentFormats = &vfxFmt;
        rendCI.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

        VkPipelineDepthStencilStateCreateInfo dsVfx = ds;
        dsVfx.depthWriteEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.colorBlendOp = VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.alphaBlendOp = VK_BLEND_OP_ADD;
        blend.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &blend;

        VkGraphicsPipelineCreateInfo gCI{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gCI.pNext = &rendCI;
        gCI.stageCount = 2;
        gCI.pStages = stages.data();
        gCI.pVertexInputState = &vfxInput;
        gCI.pInputAssemblyState = &ia;
        gCI.pViewportState = &vp;
        gCI.pRasterizationState = &rast;
        gCI.pMultisampleState = &ms;
        gCI.pDepthStencilState = &dsVfx;
        gCI.pColorBlendState = &cb;
        gCI.pDynamicState = &dyn;
        gCI.layout = gbufferPipeLayout_;

        VkResult r = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gCI, nullptr, &vfxPipeline_);
        vkDestroyShaderModule(dev, vs, nullptr);
        vkDestroyShaderModule(dev, fs, nullptr);
        if (r != VK_SUCCESS) return false;
    }

    // 2. Compute Pipelines
    auto makeCompLayout = [&](VkDescriptorSetLayout set1, uint32_t pcSize) -> VkPipelineLayout {
        std::array<VkDescriptorSetLayout, 2> sets = {set0Layout_, set1};
        VkPushConstantRange pc{VK_SHADER_STAGE_COMPUTE_BIT, 0, pcSize};
        VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        ci.setLayoutCount = 2;
        ci.pSetLayouts = sets.data();
        if (pcSize > 0) {
            ci.pushConstantRangeCount = 1;
            ci.pPushConstantRanges = &pc;
        }
        VkPipelineLayout pl = VK_NULL_HANDLE;
        vkCreatePipelineLayout(dev, &ci, nullptr, &pl);
        return pl;
    };

    rtPipeLayout_        = makeCompLayout(rtSetLayout_, 0);
    temporalPipeLayout_  = makeCompLayout(temporalSetLayout_, 0);
    atrousPipeLayout_    = makeCompLayout(atrousSetLayout_, sizeof(int32_t));
    bloomPipeLayout_     = makeCompLayout(bloomSetLayout_, 20);
    compositePipeLayout_ = makeCompLayout(compositeSetLayout_, sizeof(uint32_t));

    rtPipeline_        = CreateComputePipeline(dev, shaderDir + "/rt_lighting.comp.spv", rtPipeLayout_);
    temporalPipeline_  = CreateComputePipeline(dev, shaderDir + "/denoise_temporal.comp.spv", temporalPipeLayout_);
    atrousPipeline_    = CreateComputePipeline(dev, shaderDir + "/denoise_atrous.comp.spv", atrousPipeLayout_);
    bloomDownPipeline_ = CreateComputePipeline(dev, shaderDir + "/bloom_downsample.comp.spv", bloomPipeLayout_);
    bloomUpPipeline_   = CreateComputePipeline(dev, shaderDir + "/bloom_upsample.comp.spv", bloomPipeLayout_);
    compositePipeline_ = CreateComputePipeline(dev, shaderDir + "/composite.comp.spv", compositePipeLayout_);

    return rtPipeline_ && temporalPipeline_ && atrousPipeline_ &&
           bloomDownPipeline_ && bloomUpPipeline_ && compositePipeline_;
}

void Renderer::UpdatePassDescriptorSets() {
    VkDevice dev = ctx_->Device();

    auto ro = [](const AllocatedImage& im) -> VkDescriptorImageInfo {
        return {VK_NULL_HANDLE, im.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    };
    auto rw = [](const AllocatedImage& im) -> VkDescriptorImageInfo {
        return {VK_NULL_HANDLE, im.view, VK_IMAGE_LAYOUT_GENERAL};
    };

    // 1. RT Lighting Set
    {
        VkDescriptorImageInfo imgs[9] = {
            ro(gAlbedo_), ro(gNormal_), ro(gORM_), ro(gEmissive_), ro(gDepth_), ro(gWaterNormalDepth_),
            rw(rtDirect_), rw(rtDiff_), rw(rtSpec_)
        };
        std::array<VkWriteDescriptorSet, 9> w{};
        for (uint32_t i = 0; i < 6; ++i) w[i] = WriteImg(rtSet_, i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[i]);
        for (uint32_t i = 6; i < 9; ++i) w[i] = WriteImg(rtSet_, i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[i]);
        vkUpdateDescriptorSets(dev, 9, w.data(), 0, nullptr);
    }

    // 2. Temporal Sets [curSlot = 0, 1]
    for (int cur = 0; cur < 2; ++cur) {
        int prev = 1 - cur;
        VkDescriptorImageInfo imgs[15] = {
            ro(rtDiff_), ro(rtSpec_), ro(rtDirect_),
            ro(histDiff_[prev]), ro(histSpec_[prev]), ro(histDirect_[prev]),
            ro(gMotion_), ro(gNormal_), ro(prevNormal_), ro(gDepth_), ro(histMeta_[prev]),
            rw(histDiff_[cur]), rw(histSpec_[cur]), rw(histDirect_[cur]), rw(histMeta_[cur])
        };
        std::array<VkWriteDescriptorSet, 15> w{};
        for (uint32_t i = 0; i < 11; ++i) w[i] = WriteImg(temporalSets_[cur], i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[i]);
        for (uint32_t i = 11; i < 15; ++i) w[i] = WriteImg(temporalSets_[cur], i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[i]);
        vkUpdateDescriptorSets(dev, 15, w.data(), 0, nullptr);
    }

    // 3. À-Trous Sets
    auto writeAtrous = [&](VkDescriptorSet s, const AllocatedImage& inD, const AllocatedImage& inS,
                           const AllocatedImage& outD, const AllocatedImage& outS) {
        VkDescriptorImageInfo imgs[7] = {
            ro(inD), ro(inS), ro(gNormal_), ro(gDepth_), ro(gORM_),
            rw(outD), rw(outS)
        };
        std::array<VkWriteDescriptorSet, 7> w{};
        for (uint32_t i = 0; i < 5; ++i) w[i] = WriteImg(s, i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[i]);
        for (uint32_t i = 5; i < 7; ++i) w[i] = WriteImg(s, i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[i]);
        vkUpdateDescriptorSets(dev, 7, w.data(), 0, nullptr);
    };
    writeAtrous(atrousIter0Sets_[0], histDiff_[0], histSpec_[0], atrousADiff_, atrousASpec_);
    writeAtrous(atrousIter0Sets_[1], histDiff_[1], histSpec_[1], atrousADiff_, atrousASpec_);
    writeAtrous(atrousIter1Set_,     atrousADiff_, atrousASpec_, atrousBDiff_, atrousBSpec_);
    writeAtrous(atrousIter2Set_,     atrousBDiff_, atrousBSpec_, atrousADiff_, atrousASpec_);

    // 4. Bloom Downsample & Upsample Sets
    for (uint32_t m = 0; m < BLOOM_MIPS; ++m) {
        const AllocatedImage& src = (m == 0) ? hdrScene_ : bloomDown_[m - 1];
        VkDescriptorImageInfo imgs[3] = {ro(src), rw(bloomDown_[m]), ro(src)};
        std::array<VkWriteDescriptorSet, 3> w = {
            WriteImg(bloomDownSets_[m], 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[0]),
            WriteImg(bloomDownSets_[m], 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[1]),
            WriteImg(bloomDownSets_[m], 2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[2]),
        };
        vkUpdateDescriptorSets(dev, 3, w.data(), 0, nullptr);
    }
    for (int m = static_cast<int>(BLOOM_MIPS) - 2; m >= 0; --m) {
        const AllocatedImage& src = (m == static_cast<int>(BLOOM_MIPS) - 2) ? bloomDown_[BLOOM_MIPS - 1] : bloomUp_[m + 1];
        VkDescriptorImageInfo imgs[3] = {ro(src), rw(bloomUp_[m]), ro(bloomDown_[m])};
        std::array<VkWriteDescriptorSet, 3> w = {
            WriteImg(bloomUpSets_[m], 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[0]),
            WriteImg(bloomUpSets_[m], 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[1]),
            WriteImg(bloomUpSets_[m], 2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[2]),
        };
        vkUpdateDescriptorSets(dev, 3, w.data(), 0, nullptr);
    }

    // 5. Composite Stage 0 (write hdrScene, read dummy) & Stage 1 (read hdrScene, write ldrOutput)
    for (int cur = 0; cur < 2; ++cur) {
        // Stage 0: writes hdrScene_ (GENERAL), binding 13 reads gAlbedo_ (safe SHADER_READ_ONLY dummy)
        {
            VkDescriptorImageInfo imgs[14] = {
                ro(gAlbedo_), ro(gNormal_), ro(gORM_), ro(gEmissive_), ro(gDepth_),
                ro(histDirect_[cur]), ro(atrousADiff_), ro(atrousASpec_),
                ro(vfxColor_), ro(bloomUp_[0]), ro(gWaterNormalDepth_),
                rw(hdrScene_), rw(dummyLdrStorage_), ro(gAlbedo_)
            };
            std::array<VkWriteDescriptorSet, 14> w{};
            for (uint32_t i = 0; i < 11; ++i) w[i] = WriteImg(compositeStage0Sets_[cur], i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[i]);
            w[11] = WriteImg(compositeStage0Sets_[cur], 11, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[11]);
            w[12] = WriteImg(compositeStage0Sets_[cur], 12, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[12]);
            w[13] = WriteImg(compositeStage0Sets_[cur], 13, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[13]);
            vkUpdateDescriptorSets(dev, 14, w.data(), 0, nullptr);
        }
        // Stage 1: reads hdrScene_ (SHADER_READ_ONLY_OPTIMAL) + bloomUp_[0], writes ldrOutput_ (GENERAL)
        {
            VkDescriptorImageInfo imgs[14] = {
                ro(gAlbedo_), ro(gNormal_), ro(gORM_), ro(gEmissive_), ro(gDepth_),
                ro(histDirect_[cur]), ro(atrousADiff_), ro(atrousASpec_),
                ro(vfxColor_), ro(bloomUp_[0]), ro(gWaterNormalDepth_),
                rw(dummyHdrStorage_), rw(ldrOutput_), ro(hdrScene_)
            };
            std::array<VkWriteDescriptorSet, 14> w{};
            for (uint32_t i = 0; i < 11; ++i) w[i] = WriteImg(compositeStage1Sets_[cur], i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[i]);
            w[11] = WriteImg(compositeStage1Sets_[cur], 11, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[11]);
            w[12] = WriteImg(compositeStage1Sets_[cur], 12, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &imgs[12]);
            w[13] = WriteImg(compositeStage1Sets_[cur], 13, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imgs[13]);
            vkUpdateDescriptorSets(dev, 14, w.data(), 0, nullptr);
        }
    }
}

void Renderer::UploadMaterialsAndTextures(const Scene& scene, const TextureManager& texMgr) {
    const auto& mats = scene.Materials();
    size_t count = std::min<size_t>(mats.size(), MAX_MATERIALS);
    if (count > 0) {
        std::memcpy(materialBuffer_.allocInfo.pMappedData, mats.data(), count * sizeof(GpuMaterial));
        vmaFlushAllocation(ctx_->Allocator(), materialBuffer_.allocation, 0, count * sizeof(GpuMaterial));
    }
    for (int i = 0; i < 2; ++i) {
        texMgr.WriteDescriptorSet(frames_[i].set0, 7);
    }
}

bool Renderer::Resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || (width == width_ && height == height_)) return true;
    vkDeviceWaitIdle(ctx_->Device());
    DestroyRenderTargets();
    width_ = width;
    height_ = height;
    if (!ctx_->IsHeadless()) {
        ctx_->DestroySwapchain();
        ctx_->CreateSwapchain(width_, height_);
    }
    if (!CreateRenderTargets()) return false;
    UpdatePassDescriptorSets();
    return true;
}

bool Renderer::RenderFrame(const Scene& scene, AccelStructManager& accelMgr, PassTimingsMs& outTimings,
                           const std::function<void(VkCommandBuffer cmd)>& overlayFn) {
    VkDevice dev = ctx_->Device();
    uint32_t slot = static_cast<uint32_t>(frameCounter_ % 2);
    auto& f = frames_[slot];

    vkWaitForFences(dev, 1, &f.inFlightFence, VK_TRUE, UINT64_MAX);

    // Read back GPU timestamps from previous use of this slot
    if (frameCounter_ >= 2) {
        uint64_t ts[6]{};
        if (vkGetQueryPoolResults(dev, f.timestampPool, 0, 6, sizeof(ts), ts, sizeof(uint64_t),
                                  VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            double toMs = ctx_->TimestampPeriodMs();
            outTimings.tlasBuildMs         = (ts[1] - ts[0]) * toMs;
            outTimings.gbufferMs           = (ts[2] - ts[1]) * toMs;
            outTimings.rtLightingMs        = (ts[3] - ts[2]) * toMs;
            outTimings.denoiseMs           = (ts[4] - ts[3]) * toMs;
            outTimings.vfxBloomCompositeMs = (ts[5] - ts[4]) * toMs;
            outTimings.totalGpuMs          = (ts[5] - ts[0]) * toMs;
        }
    }

    uint32_t scIdx = 0;
    if (!ctx_->IsHeadless()) {
        VkResult acq = vkAcquireNextImageKHR(dev, ctx_->Swapchain(), UINT64_MAX, f.imageAvailSem, VK_NULL_HANDLE, &scIdx);
        if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
            return true;
        }
    }

    vkResetFences(dev, 1, &f.inFlightFence);

    // Upload per-frame UBO, Instances, Lights, VFX vertices
    std::memcpy(f.uboBuffer.allocInfo.pMappedData, &scene.GetFrameUBO(), sizeof(FrameUBO));
    vmaFlushAllocation(ctx_->Allocator(), f.uboBuffer.allocation, 0, sizeof(FrameUBO));

    const auto& insts = scene.GpuInstances();
    size_t instCount = std::min<size_t>(insts.size(), MAX_INSTANCES);
    if (instCount > 0) {
        std::memcpy(f.instanceBuffer.allocInfo.pMappedData, insts.data(), instCount * sizeof(GpuInstance));
        vmaFlushAllocation(ctx_->Allocator(), f.instanceBuffer.allocation, 0, instCount * sizeof(GpuInstance));
    }

    const auto& lights = scene.Lights();
    size_t lightCount = std::min<size_t>(lights.size(), MAX_LIGHTS);
    if (lightCount > 0) {
        std::memcpy(f.lightBuffer.allocInfo.pMappedData, lights.data(), lightCount * sizeof(GpuLight));
        vmaFlushAllocation(ctx_->Allocator(), f.lightBuffer.allocation, 0, lightCount * sizeof(GpuLight));
    }

    const auto& vfxVerts = scene.VfxVertices();
    uint32_t vfxVertCount = static_cast<uint32_t>(std::min<size_t>(vfxVerts.size(), MAX_VFX_VERTS));
    if (vfxVertCount > 0) {
        std::memcpy(f.vfxVertexBuffer.allocInfo.pMappedData, vfxVerts.data(), vfxVertCount * sizeof(VfxVertex));
        vmaFlushAllocation(ctx_->Allocator(), f.vfxVertexBuffer.allocation, 0, vfxVertCount * sizeof(VfxVertex));
    }

    // Bind current slot's TLAS into Set 0 Binding 1
    VkAccelerationStructureKHR tlas = accelMgr.CurrentTLAS(slot);
    VkWriteDescriptorSetAccelerationStructureKHR tlasWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
    tlasWrite.accelerationStructureCount = 1;
    tlasWrite.pAccelerationStructures = &tlas;
    VkWriteDescriptorSet set0TlasW{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    set0TlasW.pNext = &tlasWrite;
    set0TlasW.dstSet = f.set0;
    set0TlasW.dstBinding = 1;
    set0TlasW.descriptorCount = 1;
    set0TlasW.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    vkUpdateDescriptorSets(dev, 1, &set0TlasW, 0, nullptr);

    // Record Command Buffer
    VkCommandBuffer cmd = f.cmd;
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);

    vkCmdResetQueryPool(cmd, f.timestampPool, 0, 6);
    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, f.timestampPool, 0);

    // =========================================================================
    // PASS 0: HARDWARE TLAS REBUILD
    // =========================================================================
    accelMgr.BuildTLAS(cmd, slot, scene.TlasInstances());
    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, f.timestampPool, 1);

    // =========================================================================
    // PASS 1: HIGH-POLY G-BUFFER + WATER RASTER PASS (Dynamic Rendering)
    // =========================================================================
    auto toColorAtt = [&](VkImage im) {
        TransitionImage(cmd, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    };
    toColorAtt(gAlbedo_.image);
    toColorAtt(gNormal_.image);
    toColorAtt(gORM_.image);
    toColorAtt(gEmissive_.image);
    toColorAtt(gMotion_.image);
    toColorAtt(gWaterNormalDepth_.image);
    toColorAtt(vfxColor_.image);

    TransitionImage(cmd, gDepth_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    VK_IMAGE_ASPECT_DEPTH_BIT);

    VkViewport viewport{0.0f, 0.0f, float(width_), float(height_), 0.0f, 1.0f};
    VkRect2D scissor{{0, 0}, {width_, height_}};

    // 1a. Opaque G-Buffer Pass
    {
        auto mkAtt = [](VkImageView v, VkClearColorValue clr) {
            VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            a.imageView = v;
            a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            a.clearValue.color = clr;
            return a;
        };
        VkClearColorValue zeroClr{{0.0f, 0.0f, 0.0f, 0.0f}};
        std::array<VkRenderingAttachmentInfo, 5> colorAtts = {
            mkAtt(gAlbedo_.view, zeroClr),
            mkAtt(gNormal_.view, {{0.0f, 1.0f, 0.0f, 0.0f}}),
            mkAtt(gORM_.view, {{1.0f, 0.5f, 0.0f, 0.0f}}),
            mkAtt(gEmissive_.view, zeroClr),
            mkAtt(gMotion_.view, zeroClr)
        };
        VkRenderingAttachmentInfo depthAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        depthAtt.imageView = gDepth_.view;
        depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depthAtt.clearValue.depthStencil = {1.0f, 0};

        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = scissor;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 5;
        ri.pColorAttachments = colorAtts.data();
        ri.pDepthAttachment = &depthAtt;

        vkCmdBeginRendering(cmd, &ri);
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gbufferPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gbufferPipeLayout_, 0, 1, &f.set0, 0, nullptr);

        for (const auto& d : scene.OpaqueDraws()) {
            const auto& mesh = accelMgr.GetMesh(d.meshIndex);
            VkDeviceSize off = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vertexBuffer.buffer, &off);
            vkCmdBindIndexBuffer(cmd, mesh.indexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
            vkCmdPushConstants(cmd, gbufferPipeLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(uint32_t), &d.gpuInstanceIndex);
            vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
        }
        vkCmdEndRendering(cmd);
    }

    // 1b. Water Surface Pass (reads opaque depth, writes gWaterNormalDepth_)
    {
        VkRenderingAttachmentInfo wAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        wAtt.imageView = gWaterNormalDepth_.view;
        wAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        wAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        wAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        wAtt.clearValue.color = {{0.0f, 1.0f, 0.0f, 0.0f}};

        VkRenderingAttachmentInfo depthAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        depthAtt.imageView = gDepth_.view;
        depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = scissor;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &wAtt;
        ri.pDepthAttachment = &depthAtt;

        vkCmdBeginRendering(cmd, &ri);
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, waterPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gbufferPipeLayout_, 0, 1, &f.set0, 0, nullptr);

        for (const auto& d : scene.WaterDraws()) {
            const auto& mesh = accelMgr.GetMesh(d.meshIndex);
            VkDeviceSize off = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vertexBuffer.buffer, &off);
            vkCmdBindIndexBuffer(cmd, mesh.indexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
            vkCmdPushConstants(cmd, gbufferPipeLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(uint32_t), &d.gpuInstanceIndex);
            vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
        }
        vkCmdEndRendering(cmd);
    }

    // 1c. 3D Volumetric VFX Pass (Tesla lightning arcs, Prism beams, fire/smoke — depth-tested against gDepth!)
    {
        VkRenderingAttachmentInfo vAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        vAtt.imageView = vfxColor_.view;
        vAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        vAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        vAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        vAtt.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};

        VkRenderingAttachmentInfo depthAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        depthAtt.imageView = gDepth_.view;
        depthAtt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = scissor;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &vAtt;
        ri.pDepthAttachment = &depthAtt;

        vkCmdBeginRendering(cmd, &ri);
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vfxPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gbufferPipeLayout_, 0, 1, &f.set0, 0, nullptr);
        if (vfxVertCount > 0) {
            VkDeviceSize off = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &f.vfxVertexBuffer.buffer, &off);
            vkCmdDraw(cmd, vfxVertCount, 1, 0, 0);
        }
        vkCmdEndRendering(cmd);
    }

    // Transition all G-Buffer + Water + VFX + Depth targets to SHADER_READ_ONLY_OPTIMAL for compute passes
    auto gToRead = [&](VkImage im) {
        TransitionImage(cmd, im, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    };
    gToRead(gAlbedo_.image);
    gToRead(gNormal_.image);
    gToRead(gORM_.image);
    gToRead(gEmissive_.image);
    gToRead(gMotion_.image);
    gToRead(gWaterNormalDepth_.image);
    gToRead(vfxColor_.image);
    TransitionImage(cmd, gDepth_.image, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    VK_IMAGE_ASPECT_DEPTH_BIT);

    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, f.timestampPool, 2);

    uint32_t gx = (width_ + 7) / 8;
    uint32_t gy = (height_ + 7) / 8;

    // =========================================================================
    // PASS 2: HARDWARE RAY-TRACED LIGHTING COMPUTE PASS (VK_KHR_ray_query!)
    // =========================================================================
    auto toWriteGen = [&](VkImage im) {
        TransitionImage(cmd, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, 0,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    auto genToRead = [&](VkImage im) {
        TransitionImage(cmd, im, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    };

    toWriteGen(rtDirect_.image);
    toWriteGen(rtDiff_.image);
    toWriteGen(rtSpec_.image);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, rtPipeline_);
    VkDescriptorSet rtSets[2] = {f.set0, rtSet_};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, rtPipeLayout_, 0, 2, rtSets, 0, nullptr);
    vkCmdDispatch(cmd, gx, gy, 1);

    genToRead(rtDirect_.image);
    genToRead(rtDiff_.image);
    genToRead(rtSpec_.image);

    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, f.timestampPool, 3);

    // =========================================================================
    // PASS 3: TEMPORAL ACCUMULATION + 3x EDGE-AWARE À-TROUS DENOISER
    // =========================================================================
    uint32_t curHist = slot;
    toWriteGen(histDiff_[curHist].image);
    toWriteGen(histSpec_[curHist].image);
    toWriteGen(histDirect_[curHist].image);
    toWriteGen(histMeta_[curHist].image);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, temporalPipeline_);
    VkDescriptorSet tempSets[2] = {f.set0, temporalSets_[curHist]};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, temporalPipeLayout_, 0, 2, tempSets, 0, nullptr);
    vkCmdDispatch(cmd, gx, gy, 1);

    genToRead(histDiff_[curHist].image);
    genToRead(histSpec_[curHist].image);
    genToRead(histDirect_[curHist].image);
    genToRead(histMeta_[curHist].image);

    // Copy gNormal_ -> prevNormal_ for next frame's disocclusion check
    TransitionImage(cmd, gNormal_.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    TransitionImage(cmd, prevNormal_.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkImageCopy normCopy{};
    normCopy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    normCopy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    normCopy.extent = {width_, height_, 1};
    vkCmdCopyImage(cmd, gNormal_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   prevNormal_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &normCopy);
    TransitionImage(cmd, gNormal_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    TransitionImage(cmd, prevNormal_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    // À-Trous 3 iterations (step = 1, 2, 4)
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, atrousPipeline_);
    auto runAtrous = [&](VkDescriptorSet set1, int32_t stepSize, VkImage dstD, VkImage dstS) {
        toWriteGen(dstD);
        toWriteGen(dstS);
        VkDescriptorSet sets[2] = {f.set0, set1};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, atrousPipeLayout_, 0, 2, sets, 0, nullptr);
        vkCmdPushConstants(cmd, atrousPipeLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(int32_t), &stepSize);
        vkCmdDispatch(cmd, gx, gy, 1);
        genToRead(dstD);
        genToRead(dstS);
    };
    runAtrous(atrousIter0Sets_[curHist], 1, atrousADiff_.image, atrousASpec_.image);
    runAtrous(atrousIter1Set_,           2, atrousBDiff_.image, atrousBSpec_.image);
    runAtrous(atrousIter2Set_,           4, atrousADiff_.image, atrousASpec_.image);

    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, f.timestampPool, 4);

    // =========================================================================
    // PASS 4: VOLUMETRIC SKY + HDR COMBINE -> 5-MIP BLOOM -> AGX TONEMAP + WIPE
    // =========================================================================
    // 4a. Stage 0: Combine Sky, Denoised RT Lighting, Emissive, 3D VFX -> hdrScene_
    toWriteGen(hdrScene_.image);
    // Ensure bloomUp_[0] is in SHADER_READ_ONLY_OPTIMAL on frame 0 (unused by stage 0, but bound)
    if (frameCounter_ == 0) {
        TransitionImage(cmd, bloomUp_[0].image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compositePipeline_);
        VkDescriptorSet sets[2] = {f.set0, compositeStage0Sets_[curHist]};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compositePipeLayout_, 0, 2, sets, 0, nullptr);
        uint32_t stage0 = 0;
        vkCmdPushConstants(cmd, compositePipeLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(uint32_t), &stage0);
        vkCmdDispatch(cmd, gx, gy, 1);
    }
    genToRead(hdrScene_.image);

    // 4b. 5-Mip Karis HDR Bloom Downsample
    struct BloomPC { float invW, invH, threshold, intensity; uint32_t mip; };
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, bloomDownPipeline_);
    for (uint32_t m = 0; m < BLOOM_MIPS; ++m) {
        toWriteGen(bloomDown_[m].image);
        uint32_t mw = bloomDown_[m].extent.width;
        uint32_t mh = bloomDown_[m].extent.height;
        BloomPC bpc{1.0f / float(mw), 1.0f / float(mh), 1.15f, 1.0f, m};
        VkDescriptorSet sets[2] = {f.set0, bloomDownSets_[m]};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, bloomPipeLayout_, 0, 2, sets, 0, nullptr);
        vkCmdPushConstants(cmd, bloomPipeLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(BloomPC), &bpc);
        vkCmdDispatch(cmd, (mw + 7) / 8, (mh + 7) / 8, 1);
        genToRead(bloomDown_[m].image);
    }

    // 4c. 4-Level Tent HDR Bloom Upsample
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, bloomUpPipeline_);
    for (int m = static_cast<int>(BLOOM_MIPS) - 2; m >= 0; --m) {
        toWriteGen(bloomUp_[m].image);
        uint32_t mw = bloomUp_[m].extent.width;
        uint32_t mh = bloomUp_[m].extent.height;
        BloomPC bpc{1.0f / float(mw), 1.0f / float(mh), 1.15f, 0.72f, static_cast<uint32_t>(m)};
        VkDescriptorSet sets[2] = {f.set0, bloomUpSets_[m]};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, bloomPipeLayout_, 0, 2, sets, 0, nullptr);
        vkCmdPushConstants(cmd, bloomPipeLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(BloomPC), &bpc);
        vkCmdDispatch(cmd, (mw + 7) / 8, (mh + 7) / 8, 1);
        genToRead(bloomUp_[m].image);
    }

    // 4d. Stage 1: HDR + Bloom -> AgX Tonemap + Model-Masked CAS + RTX Split Wipe -> ldrOutput_
    toWriteGen(ldrOutput_.image);
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compositePipeline_);
        VkDescriptorSet sets[2] = {f.set0, compositeStage1Sets_[curHist]};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, compositePipeLayout_, 0, 2, sets, 0, nullptr);
        uint32_t stage1 = 1;
        vkCmdPushConstants(cmd, compositePipeLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(uint32_t), &stage1);
        vkCmdDispatch(cmd, gx, gy, 1);
    }

    // Optional 4K Tactical HUD / Menu Dynamic Rendering Pass onto ldrOutput_ (skipped cleanly for --capture!)
    if (overlayFn) {
        TransitionImage(cmd, ldrOutput_.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

        VkRenderingAttachmentInfo hudAtt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        hudAtt.imageView = ldrOutput_.view;
        hudAtt.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        hudAtt.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        hudAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = scissor;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &hudAtt;

        vkCmdBeginRendering(cmd, &ri);
        overlayFn(cmd);
        vkCmdEndRendering(cmd);

        TransitionImage(cmd, ldrOutput_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    } else {
        // Transition ldrOutput_ directly to TRANSFER_SRC_OPTIMAL
        TransitionImage(cmd, ldrOutput_.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    }

    // If windowed, blit ldrOutput_ -> swapchain image
    if (!ctx_->IsHeadless()) {
        VkImage scImg = ctx_->SwapchainImages()[scIdx];
        TransitionImage(cmd, scImg, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {static_cast<int32_t>(width_), static_cast<int32_t>(height_), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[1] = {static_cast<int32_t>(ctx_->SwapchainExtent().width),
                              static_cast<int32_t>(ctx_->SwapchainExtent().height), 1};
        vkCmdBlitImage(cmd, ldrOutput_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       scImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

        TransitionImage(cmd, scImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    }

    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, f.timestampPool, 5);
    vkEndCommandBuffer(cmd);

    // Submit Command Buffer (Synchronization2)
    VkCommandBufferSubmitInfo cmdSI{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cmdSI.commandBuffer = cmd;

    VkSemaphoreSubmitInfo waitSI{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    waitSI.semaphore = f.imageAvailSem;
    waitSI.stageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;

    VkSemaphoreSubmitInfo sigSI{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    sigSI.semaphore = f.renderDoneSem;
    sigSI.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &cmdSI;
    if (!ctx_->IsHeadless()) {
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &waitSI;
        submit.signalSemaphoreInfoCount = 1;
        submit.pSignalSemaphoreInfos = &sigSI;
    }

    if (vkQueueSubmit2(ctx_->GraphicsQueue(), 1, &submit, f.inFlightFence) != VK_SUCCESS) {
        RA2R_ERROR("vkQueueSubmit2 failed!");
        return false;
    }

    if (!ctx_->IsHeadless()) {
        VkSwapchainKHR sc = ctx_->Swapchain();
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &f.renderDoneSem;
        pi.swapchainCount = 1;
        pi.pSwapchains = &sc;
        pi.pImageIndices = &scIdx;
        vkQueuePresentKHR(ctx_->GraphicsQueue(), &pi);
    }

    frameCounter_++;
    return true;
}

const void* Renderer::ReadbackMappedRGBA() {
    vkDeviceWaitIdle(ctx_->Device());

    ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {width_, height_, 1};
        vkCmdCopyImageToBuffer(cmd, ldrOutput_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               readbackBuffer_.buffer, 1, &region);
    });

    vmaInvalidateAllocation(ctx_->Allocator(), readbackBuffer_.allocation, 0,
                            static_cast<VkDeviceSize>(width_) * height_ * 4);
    return readbackBuffer_.allocInfo.pMappedData;
}

bool Renderer::ReadbackRGBA(void* dstRgba) {
    if (!dstRgba) return false;
    const void* mapped = ReadbackMappedRGBA();
    if (!mapped) return false;
    std::memcpy(dstRgba, mapped, static_cast<size_t>(width_) * height_ * 4);
    return true;
}

bool Renderer::SaveScreenshotPNG(const std::string& outPath) {
    const void* pixels = ReadbackMappedRGBA();
    if (!pixels) return false;

    std::filesystem::path p(outPath);
    if (p.has_parent_path()) {
        std::filesystem::create_directories(p.parent_path());
    }

    int ok = stbi_write_png(outPath.c_str(),
                            static_cast<int>(width_),
                            static_cast<int>(height_),
                            4,
                            pixels,
                            static_cast<int>(width_ * 4));
    if (!ok) {
        RA2R_ERROR("stbi_write_png failed: %s", outPath.c_str());
        return false;
    }
    RA2R_INFO("Saved %ux%u PNG: %s", width_, height_, outPath.c_str());
    return true;
}

void Renderer::Shutdown() {
    if (!ctx_ || !ctx_->Device()) return;
    VkDevice dev = ctx_->Device();
    vkDeviceWaitIdle(dev);

    DestroyRenderTargets();
    ctx_->DestroyBuffer(materialBuffer_);

    for (int i = 0; i < 2; ++i) {
        auto& f = frames_[i];
        if (f.inFlightFence) vkDestroyFence(dev, f.inFlightFence, nullptr);
        if (f.imageAvailSem) vkDestroySemaphore(dev, f.imageAvailSem, nullptr);
        if (f.renderDoneSem) vkDestroySemaphore(dev, f.renderDoneSem, nullptr);
        if (f.timestampPool) vkDestroyQueryPool(dev, f.timestampPool, nullptr);
        ctx_->DestroyBuffer(f.uboBuffer);
        ctx_->DestroyBuffer(f.instanceBuffer);
        ctx_->DestroyBuffer(f.lightBuffer);
        ctx_->DestroyBuffer(f.vfxVertexBuffer);
    }

    auto dp = [&](VkPipeline& p) { if (p) { vkDestroyPipeline(dev, p, nullptr); p = VK_NULL_HANDLE; } };
    auto dpl = [&](VkPipelineLayout& pl) { if (pl) { vkDestroyPipelineLayout(dev, pl, nullptr); pl = VK_NULL_HANDLE; } };
    auto dsl = [&](VkDescriptorSetLayout& l) { if (l) { vkDestroyDescriptorSetLayout(dev, l, nullptr); l = VK_NULL_HANDLE; } };

    dp(gbufferPipeline_); dp(waterPipeline_); dp(vfxPipeline_);
    dp(rtPipeline_); dp(temporalPipeline_); dp(atrousPipeline_);
    dp(bloomDownPipeline_); dp(bloomUpPipeline_); dp(compositePipeline_);

    dpl(gbufferPipeLayout_); dpl(rtPipeLayout_); dpl(temporalPipeLayout_);
    dpl(atrousPipeLayout_); dpl(bloomPipeLayout_); dpl(compositePipeLayout_);

    if (descPool_) vkDestroyDescriptorPool(dev, descPool_, nullptr);
    dsl(set0Layout_); dsl(rtSetLayout_); dsl(temporalSetLayout_);
    dsl(atrousSetLayout_); dsl(bloomSetLayout_); dsl(compositeSetLayout_);

    if (linearWrapSampler_) vkDestroySampler(dev, linearWrapSampler_, nullptr);
    if (linearClampSampler_) vkDestroySampler(dev, linearClampSampler_, nullptr);
}

} // namespace ra2r
