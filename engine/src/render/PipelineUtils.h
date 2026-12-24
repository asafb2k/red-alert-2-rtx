#pragma once

#include <volk.h>
#include <string>
#include <vector>

namespace ra2r {

VkShaderModule LoadShaderModule(VkDevice device, const std::string& spvPath);

// Synchronization2 image layout transition helper
void TransitionImage(VkCommandBuffer cmd,
                     VkImage image,
                     VkImageLayout oldLayout,
                     VkImageLayout newLayout,
                     VkPipelineStageFlags2 srcStage,
                     VkAccessFlags2 srcAccess,
                     VkPipelineStageFlags2 dstStage,
                     VkAccessFlags2 dstAccess,
                     VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT,
                     uint32_t baseMip = 0,
                     uint32_t levelCount = 1);

void InsertMemoryBarrier(VkCommandBuffer cmd,
                   VkPipelineStageFlags2 srcStage,
                   VkAccessFlags2 srcAccess,
                   VkPipelineStageFlags2 dstStage,
                   VkAccessFlags2 dstAccess);

VkPipeline CreateComputePipeline(VkDevice device,
                                 const std::string& spvPath,
                                 VkPipelineLayout layout);

} // namespace ra2r
