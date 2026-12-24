#pragma once

#include "render/VulkanContext.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ra2r {

constexpr uint32_t MAX_BINDLESS_TEXTURES = 4096;

class TextureManager {
public:
    // Guaranteed default bindless slots
    static constexpr uint32_t TEX_WHITE   = 0;
    static constexpr uint32_t TEX_NORMAL  = 1;
    static constexpr uint32_t TEX_ORM     = 2;
    static constexpr uint32_t TEX_BLACK   = 3;

    bool Init(VulkanContext* ctx);
    void Shutdown();

    // Load texture from disk (supports PNG, JPG, TGA, KTX2, DDS)
    uint32_t LoadTexture(const std::string& path, bool srgb);

    // Create texture from RGBA8 pixel data (generates full mip chain)
    uint32_t CreateTextureRGBA8(const std::string& debugName, uint32_t width, uint32_t height,
                                const uint8_t* rgbaPixels, bool srgb, bool generateMips = true);

    // Dynamically update an existing RGBA8 texture in-place (e.g. terrain splat/decal map)
    void UpdateTextureRGBA8(uint32_t texIdx, uint32_t width, uint32_t height, const uint8_t* rgbaPixels);

    // Write all textures into Set 0 Binding 7
    void WriteDescriptorSet(VkDescriptorSet set0, uint32_t binding = 7) const;

    VkImageView GetImageView(uint32_t idx) const {
        return (idx < textures_.size()) ? textures_[idx].view : VK_NULL_HANDLE;
    }

    uint32_t Count() const { return static_cast<uint32_t>(textures_.size()); }

private:
    uint32_t LoadKTX2(const std::string& path, bool srgb);
    uint32_t LoadDDS(const std::string& path, bool srgb);

    VulkanContext* ctx_ = nullptr;
    std::vector<AllocatedImage> textures_;
    std::unordered_map<std::string, uint32_t> pathCache_;
};

} // namespace ra2r
