#include "render/TextureManager.h"
#include "render/PipelineUtils.h"
#include "core/Log.h"

#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

#ifdef RA2R_HAS_KTX
#include <ktx.h>
#endif

namespace ra2r {

namespace {

std::string ToLowerExt(const std::string& path) {
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

uint32_t CalcMipLevels(uint32_t w, uint32_t h) {
    return static_cast<uint32_t>(std::floor(std::log2(std::max(w, h)))) + 1u;
}

} // namespace

bool TextureManager::Init(VulkanContext* ctx) {
    ctx_ = ctx;

    const uint8_t white[4]  = {255, 255, 255, 255};
    const uint8_t normal[4] = {128, 128, 255, 255};
    const uint8_t orm[4]    = {255, 140,   0, 255};
    const uint8_t black[4]  = {  0,   0,   0, 255};

    CreateTextureRGBA8("default_white",  1, 1, white,  false, false);
    CreateTextureRGBA8("default_normal", 1, 1, normal, false, false);
    CreateTextureRGBA8("default_orm",    1, 1, orm,    false, false);
    CreateTextureRGBA8("default_black",  1, 1, black,  false, false);
    return true;
}

uint32_t TextureManager::CreateTextureRGBA8(const std::string& /*debugName*/, uint32_t width, uint32_t height,
                                            const uint8_t* rgbaPixels, bool srgb, bool generateMips) {
    if (textures_.size() >= MAX_BINDLESS_TEXTURES) {
        RA2R_WARN("Bindless texture capacity reached (%u), returning default white", MAX_BINDLESS_TEXTURES);
        return TEX_WHITE;
    }

    uint32_t w = width, h = height;
    std::vector<uint8_t> downsampled;
    const uint8_t* srcPtr = rgbaPixels;
    // Keep the 7 4K PBR terrain sets crisp at 2048px; cap 30+ unit/building uncompressed RGBA8 maps at 1024px
    // so all 35+ Gold-Stamped multi-material assets + _D/_HULK stay comfortably under 2.5 GB VRAM alongside Blender!
    // Compressed KTX2/DDS BC7 textures always upload at native 4096x4096.
    uint32_t maxDim = (textures_.size() < 28) ? 2048u : 1024u;
    while (w > maxDim && h > maxDim) {
        uint32_t nw = w / 2, nh = h / 2;
        std::vector<uint8_t> nextBuf(static_cast<size_t>(nw) * nh * 4);
        for (uint32_t y = 0; y < nh; ++y) {
            for (uint32_t x = 0; x < nw; ++x) {
                for (int c = 0; c < 4; ++c) {
                    uint32_t s = srcPtr[((y * 2 + 0) * w + (x * 2 + 0)) * 4 + c]
                               + srcPtr[((y * 2 + 0) * w + (x * 2 + 1)) * 4 + c]
                               + srcPtr[((y * 2 + 1) * w + (x * 2 + 0)) * 4 + c]
                               + srcPtr[((y * 2 + 1) * w + (x * 2 + 1)) * 4 + c];
                    nextBuf[(y * nw + x) * 4 + c] = static_cast<uint8_t>((s + 2) >> 2);
                }
            }
        }
        downsampled = std::move(nextBuf);
        srcPtr = downsampled.data();
        w = nw;
        h = nh;
    }

    uint32_t mipLevels = generateMips ? CalcMipLevels(w, h) : 1u;
    VkFormat format = srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;

    AllocatedImage img = ctx_->CreateImage(
        w, h, format,
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT, mipLevels);
    if (!img.image) return TEX_WHITE;

    VkDeviceSize byteSize = static_cast<VkDeviceSize>(w) * h * 4;
    AllocatedBuffer staging = ctx_->CreateBuffer(
        byteSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    if (!staging.buffer || !staging.allocInfo.pMappedData) {
        ctx_->DestroyImage(img);
        return TEX_WHITE;
    }
    std::memcpy(staging.allocInfo.pMappedData, srcPtr, byteSize);

    ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels);

        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {w, h, 1};
        vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

        // Generate mip chain via hardware blit
        int32_t mipW = static_cast<int32_t>(w);
        int32_t mipH = static_cast<int32_t>(h);
        for (uint32_t i = 1; i < mipLevels; ++i) {
            TransitionImage(cmd, img.image,
                            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 1);

            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
            blit.srcOffsets[1] = {mipW, mipH, 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
            blit.dstOffsets[1] = {std::max(1, mipW / 2), std::max(1, mipH / 2), 1};

            vkCmdBlitImage(cmd,
                           img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1, &blit, VK_FILTER_LINEAR);

            TransitionImage(cmd, img.image,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                            VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 1);

            mipW = std::max(1, mipW / 2);
            mipH = std::max(1, mipH / 2);
        }

        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, mipLevels - 1, 1);
    });

    ctx_->DestroyBuffer(staging);

    uint32_t idx = static_cast<uint32_t>(textures_.size());
    textures_.push_back(img);
    return idx;
}

void TextureManager::UpdateTextureRGBA8(uint32_t texIdx, uint32_t width, uint32_t height, const uint8_t* rgbaPixels) {
    if (texIdx >= textures_.size() || !rgbaPixels) return;
    auto& img = textures_[texIdx];
    VkDeviceSize byteSize = static_cast<VkDeviceSize>(width) * height * 4;

    AllocatedBuffer staging = ctx_->CreateBuffer(
        byteSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    std::memcpy(staging.allocInfo.pMappedData, rgbaPixels, byteSize);

    ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, 0, 1);

        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {width, height, 1};
        vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, 0, 1);
    });

    ctx_->DestroyBuffer(staging);
}

uint32_t TextureManager::LoadKTX2(const std::string& path, bool srgb) {
#ifdef RA2R_HAS_KTX
    ktxTexture2* kTex = nullptr;
    KTX_error_code err = ktxTexture2_CreateFromNamedFile(path.c_str(), KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &kTex);
    if (err != KTX_SUCCESS || !kTex) {
        RA2R_WARN("Failed to load KTX2: %s (err=%d)", path.c_str(), static_cast<int>(err));
        return TEX_WHITE;
    }

    if (ktxTexture2_NeedsTranscoding(kTex)) {
        err = ktxTexture2_TranscodeBasis(kTex, KTX_TTF_RGBA32, 0);
        if (err != KTX_SUCCESS) {
            ktxTexture_Destroy(ktxTexture(kTex));
            RA2R_WARN("KTX2 transcode failed: %s", path.c_str());
            return TEX_WHITE;
        }
    }

    VkFormat vkFmt = static_cast<VkFormat>(kTex->vkFormat);
    if (vkFmt == VK_FORMAT_UNDEFINED) {
        vkFmt = srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    }

    uint32_t w = kTex->baseWidth;
    uint32_t h = kTex->baseHeight;
    uint32_t mips = std::max(1u, kTex->numLevels);

    AllocatedImage img = ctx_->CreateImage(
        w, h, vkFmt,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT, mips);

    ktx_size_t dataSize = ktxTexture_GetDataSize(ktxTexture(kTex));
    const ktx_uint8_t* dataPtr = ktxTexture_GetData(ktxTexture(kTex));

    AllocatedBuffer staging = ctx_->CreateBuffer(
        dataSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    std::memcpy(staging.allocInfo.pMappedData, dataPtr, dataSize);

    std::vector<VkBufferImageCopy> copies;
    for (uint32_t level = 0; level < mips; ++level) {
        ktx_size_t offset = 0;
        ktxTexture_GetImageOffset(ktxTexture(kTex), level, 0, 0, &offset);
        VkBufferImageCopy c{};
        c.bufferOffset = offset;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        c.imageExtent = {std::max(1u, w >> level), std::max(1u, h >> level), 1};
        copies.push_back(c);
    }

    ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, 0, mips);
        vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<uint32_t>(copies.size()), copies.data());
        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, 0, mips);
    });

    ctx_->DestroyBuffer(staging);
    ktxTexture_Destroy(ktxTexture(kTex));

    uint32_t idx = static_cast<uint32_t>(textures_.size());
    textures_.push_back(img);
    RA2R_INFO("Loaded KTX2 texture [%u]: %s (%ux%u, %u mips)", idx, path.c_str(), w, h, mips);
    return idx;
#else
    (void)path; (void)srgb;
    RA2R_WARN("KTX2 not linked in this build: %s", path.c_str());
    return TEX_WHITE;
#endif
}

uint32_t TextureManager::LoadDDS(const std::string& path, bool srgb) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f.is_open()) return TEX_WHITE;
    size_t sz = static_cast<size_t>(f.tellg());
    if (sz < 128) return TEX_WHITE;
    std::vector<uint8_t> buf(sz);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(buf.data()), sz);

    if (std::memcmp(buf.data(), "DDS ", 4) != 0) return TEX_WHITE;

    uint32_t h = *reinterpret_cast<const uint32_t*>(buf.data() + 12);
    uint32_t w = *reinterpret_cast<const uint32_t*>(buf.data() + 16);
    uint32_t mips = std::max(1u, *reinterpret_cast<const uint32_t*>(buf.data() + 28));
    uint32_t fourCC = *reinterpret_cast<const uint32_t*>(buf.data() + 84);

    size_t dataOff = 128;
    VkFormat vkFmt = VK_FORMAT_UNDEFINED;
    uint32_t blockBytes = 16;
    bool blockCompressed = true;

    auto makeCC = [](char a, char b, char c, char d) {
        return static_cast<uint32_t>(a) | (static_cast<uint32_t>(b) << 8) |
               (static_cast<uint32_t>(c) << 16) | (static_cast<uint32_t>(d) << 24);
    };

    if (fourCC == makeCC('D', 'X', 'T', '1')) {
        vkFmt = srgb ? VK_FORMAT_BC1_RGBA_SRGB_BLOCK : VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
        blockBytes = 8;
    } else if (fourCC == makeCC('D', 'X', 'T', '5')) {
        vkFmt = srgb ? VK_FORMAT_BC3_SRGB_BLOCK : VK_FORMAT_BC3_UNORM_BLOCK;
        blockBytes = 16;
    } else if (fourCC == makeCC('A', 'T', 'I', '2') || fourCC == makeCC('B', 'C', '5', 'U')) {
        vkFmt = VK_FORMAT_BC5_UNORM_BLOCK;
        blockBytes = 16;
    } else if (fourCC == makeCC('D', 'X', '1', '0') && sz >= 148) {
        uint32_t dxgi = *reinterpret_cast<const uint32_t*>(buf.data() + 128);
        dataOff = 148;
        if (dxgi == 98 || dxgi == 99) { // BC7_UNORM / BC7_UNORM_SRGB
            vkFmt = (srgb || dxgi == 99) ? VK_FORMAT_BC7_SRGB_BLOCK : VK_FORMAT_BC7_UNORM_BLOCK;
            blockBytes = 16;
        } else if (dxgi == 83) { // BC5_UNORM
            vkFmt = VK_FORMAT_BC5_UNORM_BLOCK;
            blockBytes = 16;
        } else if (dxgi == 71 || dxgi == 72) {
            vkFmt = (srgb || dxgi == 72) ? VK_FORMAT_BC1_RGBA_SRGB_BLOCK : VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
            blockBytes = 8;
        } else if (dxgi == 77 || dxgi == 78) {
            vkFmt = (srgb || dxgi == 78) ? VK_FORMAT_BC3_SRGB_BLOCK : VK_FORMAT_BC3_UNORM_BLOCK;
            blockBytes = 16;
        } else if (dxgi == 28 || dxgi == 29) {
            vkFmt = (srgb || dxgi == 29) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
            blockCompressed = false;
            blockBytes = 4;
        }
    }

    if (vkFmt == VK_FORMAT_UNDEFINED || dataOff >= sz) {
        RA2R_WARN("Unsupported DDS format in %s", path.c_str());
        return TEX_WHITE;
    }

    std::vector<VkBufferImageCopy> copies;
    size_t offset = 0;
    uint32_t validMips = 0;
    for (uint32_t lvl = 0; lvl < mips; ++lvl) {
        uint32_t lw = std::max(1u, w >> lvl);
        uint32_t lh = std::max(1u, h >> lvl);
        size_t lvlBytes = blockCompressed
            ? (static_cast<size_t>((lw + 3) / 4) * ((lh + 3) / 4) * blockBytes)
            : (static_cast<size_t>(lw) * lh * blockBytes);
        if (dataOff + offset + lvlBytes > sz) break;
        VkBufferImageCopy c{};
        c.bufferOffset = offset;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, lvl, 0, 1};
        c.imageExtent = {lw, lh, 1};
        copies.push_back(c);
        offset += lvlBytes;
        validMips++;
    }
    if (validMips == 0) return TEX_WHITE;

    AllocatedImage img = ctx_->CreateImage(
        w, h, vkFmt,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT, validMips);

    AllocatedBuffer staging = ctx_->CreateBuffer(
        offset, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    std::memcpy(staging.allocInfo.pMappedData, buf.data() + dataOff, offset);

    ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, 0, validMips);
        vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<uint32_t>(copies.size()), copies.data());
        TransitionImage(cmd, img.image,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT, 0, validMips);
    });

    ctx_->DestroyBuffer(staging);
    uint32_t idx = static_cast<uint32_t>(textures_.size());
    textures_.push_back(img);
    RA2R_INFO("Loaded DDS texture [%u]: %s (%ux%u, %u mips)", idx, path.c_str(), w, h, validMips);
    return idx;
}

uint32_t TextureManager::LoadTexture(const std::string& path, bool srgb) {
    if (path.empty() || !std::filesystem::exists(path)) {
        return TEX_WHITE;
    }

    std::string key = path + (srgb ? "|srgb" : "|lin");
    auto it = pathCache_.find(key);
    if (it != pathCache_.end()) return it->second;

    std::string ext = ToLowerExt(path);
    uint32_t idx = TEX_WHITE;
    if (ext == ".ktx2" || ext == ".ktx") {
        idx = LoadKTX2(path, srgb);
    } else if (ext == ".dds") {
        idx = LoadDDS(path, srgb);
    } else {
        int w = 0, h = 0, comp = 0;
        stbi_uc* pixels = stbi_load(path.c_str(), &w, &h, &comp, 4);
        if (pixels && w > 0 && h > 0) {
            idx = CreateTextureRGBA8(path, static_cast<uint32_t>(w), static_cast<uint32_t>(h), pixels, srgb, true);
            stbi_image_free(pixels);
            RA2R_INFO("Loaded image texture [%u]: %s (%dx%d)", idx, path.c_str(), w, h);
        } else {
            RA2R_WARN("stb_image failed on %s", path.c_str());
        }
    }

    pathCache_[key] = idx;
    return idx;
}

void TextureManager::WriteDescriptorSet(VkDescriptorSet set0, uint32_t binding) const {
    if (textures_.empty()) return;
    std::vector<VkDescriptorImageInfo> infos(textures_.size());
    for (size_t i = 0; i < textures_.size(); ++i) {
        infos[i].sampler = VK_NULL_HANDLE;
        infos[i].imageView = textures_[i].view;
        infos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set0;
    write.dstBinding = binding;
    write.dstArrayElement = 0;
    write.descriptorCount = static_cast<uint32_t>(infos.size());
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write.pImageInfo = infos.data();

    vkUpdateDescriptorSets(ctx_->Device(), 1, &write, 0, nullptr);
}

void TextureManager::Shutdown() {
    if (!ctx_) return;
    for (auto& img : textures_) {
        ctx_->DestroyImage(img);
    }
    textures_.clear();
    pathCache_.clear();
}

} // namespace ra2r
