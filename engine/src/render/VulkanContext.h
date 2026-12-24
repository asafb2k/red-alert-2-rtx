#pragma once

#include <volk.h>
#include <vk_mem_alloc.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <atomic>

struct GLFWwindow;

namespace ra2r {

struct AllocatedBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VmaAllocationInfo allocInfo{};
    VkDeviceSize size = 0;
    VkDeviceAddress deviceAddress = 0;
};

struct AllocatedImage {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent3D extent{0, 0, 1};
    uint32_t mipLevels = 1;
};

class VulkanContext {
public:
    bool Init(bool headless, bool enableValidation, GLFWwindow* window);
    void Shutdown();

    // Resource helpers
    AllocatedBuffer CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VmaMemoryUsage memUsage,
                                 VmaAllocationCreateFlags allocFlags = 0, VkDeviceSize minAlignment = 0);
    void DestroyBuffer(AllocatedBuffer& buf);

    AllocatedImage CreateImage(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage,
                               VkImageAspectFlags aspect, uint32_t mipLevels = 1);
    void DestroyImage(AllocatedImage& img);

    VkDeviceAddress GetBufferAddress(VkBuffer buf) const;
    void ImmediateSubmit(const std::function<void(VkCommandBuffer cmd)>& fn);

    // Swapchain helpers (windowed mode only)
    bool CreateSwapchain(uint32_t width, uint32_t height);
    void DestroySwapchain();

    VkInstance       Instance() const { return instance_; }
    VkPhysicalDevice PhysicalDevice() const { return physicalDevice_; }
    VkDevice         Device() const { return device_; }
    VmaAllocator     Allocator() const { return allocator_; }
    VkQueue          GraphicsQueue() const { return graphicsQueue_; }
    uint32_t         GraphicsQueueFamily() const { return graphicsQueueFamily_; }
    VkCommandPool    CommandPool() const { return commandPool_; }
    VkSurfaceKHR     Surface() const { return surface_; }
    VkSwapchainKHR   Swapchain() const { return swapchain_; }
    VkFormat         SwapchainFormat() const { return swapchainFormat_; }
    VkExtent2D       SwapchainExtent() const { return swapchainExtent_; }
    const std::vector<VkImage>& SwapchainImages() const { return swapchainImages_; }
    const std::vector<VkImageView>& SwapchainViews() const { return swapchainViews_; }

    const std::string& GpuName() const { return gpuName_; }
    double TimestampPeriodMs() const { return static_cast<double>(timestampPeriodNs_) * 1e-6; }
    uint32_t MinAccelStructScratchAlignment() const { return minScratchAlignment_; }
    uint32_t ValidationErrorCount() const { return validationErrors_.load(); }
    bool IsHeadless() const { return headless_; }
    bool HasRayTracing() const { return hasRayTracing_; }

private:
    static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT type,
        const VkDebugUtilsMessengerCallbackDataEXT* data,
        void* userData);

    bool headless_ = false;
    bool validationEnabled_ = false;
    bool hasRayTracing_ = false;
    std::atomic<uint32_t> validationErrors_{0};

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VmaAllocator allocator_ = VK_NULL_HANDLE;

    uint32_t graphicsQueueFamily_ = 0;
    VkQueue graphicsQueue_ = VK_NULL_HANDLE;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandPool uploadPool_ = VK_NULL_HANDLE;
    VkFence uploadFence_ = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat swapchainFormat_ = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D swapchainExtent_{0, 0};
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainViews_;

    std::string gpuName_;
    float timestampPeriodNs_ = 1.0f;
    uint32_t minScratchAlignment_ = 128;
};

} // namespace ra2r
