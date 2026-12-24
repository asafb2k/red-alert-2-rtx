#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1

#include "render/VulkanContext.h"
#include "core/Log.h"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstring>
#include <set>

namespace ra2r {

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanContext::DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*type*/,
    const VkDebugUtilsMessengerCallbackDataEXT* data,
    void* userData)
{
    auto* self = static_cast<VulkanContext*>(userData);
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        if (self) self->validationErrors_.fetch_add(1);
        RA2R_ERROR("[Vulkan Validation] %s", data->pMessage);
    } else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        RA2R_WARN("[Vulkan Validation] %s", data->pMessage);
    }
    return VK_FALSE;
}

bool VulkanContext::Init(bool headless, bool enableValidation, GLFWwindow* window) {
    headless_ = headless;

    if (volkInitialize() != VK_SUCCESS) {
        RA2R_ERROR("volkInitialize() failed — Vulkan loader not found!");
        return false;
    }

    // Check validation layer availability
    std::vector<const char*> layers;
    if (enableValidation) {
        uint32_t layerCount = 0;
        vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
        std::vector<VkLayerProperties> availLayers(layerCount);
        vkEnumerateInstanceLayerProperties(&layerCount, availLayers.data());
        for (const auto& l : availLayers) {
            if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) {
                layers.push_back("VK_LAYER_KHRONOS_validation");
                validationEnabled_ = true;
                break;
            }
        }
        if (!validationEnabled_) {
            RA2R_WARN("VK_LAYER_KHRONOS_validation requested but not found (set VK_LAYER_PATH to Vulkan SDK Bin).");
        } else {
            RA2R_INFO("Vulkan Khronos Validation Layer ENABLED.");
        }
    }

    // Instance extensions
    std::vector<const char*> instExts;
    if (!headless_) {
        uint32_t glfwExtCount = 0;
        const char** glfwExts = glfwGetRequiredInstanceExtensions(&glfwExtCount);
        for (uint32_t i = 0; i < glfwExtCount; ++i) instExts.push_back(glfwExts[i]);
    }
    if (validationEnabled_) {
        instExts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Red Alert 2: 2026 AAA 4K RTX Remake";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "RA2R Vulkan 1.3 RT Engine";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_3;

    VkDebugUtilsMessengerCreateInfoEXT dbgCI{};
    dbgCI.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    dbgCI.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    dbgCI.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    dbgCI.pfnUserCallback = DebugCallback;
    dbgCI.pUserData = this;

    VkInstanceCreateInfo instCI{};
    instCI.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instCI.pApplicationInfo = &appInfo;
    instCI.enabledLayerCount = static_cast<uint32_t>(layers.size());
    instCI.ppEnabledLayerNames = layers.data();
    instCI.enabledExtensionCount = static_cast<uint32_t>(instExts.size());
    instCI.ppEnabledExtensionNames = instExts.data();
    if (validationEnabled_) {
        instCI.pNext = &dbgCI;
    }

    if (vkCreateInstance(&instCI, nullptr, &instance_) != VK_SUCCESS) {
        RA2R_ERROR("vkCreateInstance failed!");
        return false;
    }
    volkLoadInstance(instance_);

    if (validationEnabled_ && vkCreateDebugUtilsMessengerEXT) {
        vkCreateDebugUtilsMessengerEXT(instance_, &dbgCI, nullptr, &debugMessenger_);
    }

    // Create Win32 Vulkan surface if windowed
    if (!headless_ && window) {
        if (glfwCreateWindowSurface(instance_, window, nullptr, &surface_) != VK_SUCCESS) {
            RA2R_ERROR("glfwCreateWindowSurface failed!");
            return false;
        }
    }

    // Enumerate physical devices and pick best Hardware RT Discrete GPU (RTX 4090!)
    uint32_t devCount = 0;
    vkEnumeratePhysicalDevices(instance_, &devCount, nullptr);
    if (devCount == 0) {
        RA2R_ERROR("No Vulkan physical devices found!");
        return false;
    }
    std::vector<VkPhysicalDevice> gpus(devCount);
    vkEnumeratePhysicalDevices(instance_, &devCount, gpus.data());

    int bestScore = -1;
    uint32_t bestFamily = 0;
    for (VkPhysicalDevice gpu : gpus) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu, &props);

        // Check required extensions
        uint32_t extCount = 0;
        vkEnumerateDeviceExtensionProperties(gpu, nullptr, &extCount, nullptr);
        std::vector<VkExtensionProperties> exts(extCount);
        vkEnumerateDeviceExtensionProperties(gpu, nullptr, &extCount, exts.data());

        auto hasExt = [&](const char* name) {
            for (const auto& e : exts) {
                if (std::strcmp(e.extensionName, name) == 0) return true;
            }
            return false;
        };

        bool rtOk = hasExt(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
                    hasExt(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME) &&
                    hasExt(VK_KHR_RAY_QUERY_EXTENSION_NAME);
        if (!rtOk) continue;
        if (!headless_ && !hasExt(VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;

        // Find graphics + compute (+ present) queue family
        uint32_t qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> qProps(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, qProps.data());

        int chosenFamily = -1;
        for (uint32_t i = 0; i < qCount; ++i) {
            bool gfx = (qProps[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
                       (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT);
            if (!gfx) continue;
            if (!headless_ && surface_) {
                VkBool32 present = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface_, &present);
                if (!present) continue;
            }
            chosenFamily = static_cast<int>(i);
            break;
        }
        if (chosenFamily < 0) continue;

        int score = 100;
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 10000;
        if (props.vendorID == 0x10DE) score += 500; // NVIDIA
        if (score > bestScore) {
            bestScore = score;
            physicalDevice_ = gpu;
            bestFamily = static_cast<uint32_t>(chosenFamily);
        }
    }

    if (physicalDevice_ == VK_NULL_HANDLE) {
        RA2R_ERROR("No Vulkan 1.3 GPU with VK_KHR_acceleration_structure + VK_KHR_ray_query found!");
        return false;
    }

    graphicsQueueFamily_ = bestFamily;
    hasRayTracing_ = true;

    // Query device properties including acceleration structure properties
    VkPhysicalDeviceAccelerationStructurePropertiesKHR asProps{};
    asProps.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
    VkPhysicalDeviceProperties2 props2{};
    props2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    props2.pNext = &asProps;
    vkGetPhysicalDeviceProperties2(physicalDevice_, &props2);

    gpuName_ = props2.properties.deviceName;
    timestampPeriodNs_ = props2.properties.limits.timestampPeriod;
    minScratchAlignment_ = std::max(128u, asProps.minAccelerationStructureScratchOffsetAlignment);

    RA2R_INFO("Selected Hardware RT GPU: %s (Vulkan %u.%u.%u, scratchAlign=%u, tsPeriod=%.2f ns)",
              gpuName_.c_str(),
              VK_API_VERSION_MAJOR(props2.properties.apiVersion),
              VK_API_VERSION_MINOR(props2.properties.apiVersion),
              VK_API_VERSION_PATCH(props2.properties.apiVersion),
              minScratchAlignment_,
              timestampPeriodNs_);

    // Build device extension list
    std::vector<const char*> devExts = {
        VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
        VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
        VK_KHR_RAY_QUERY_EXTENSION_NAME,
        VK_KHR_SPIRV_1_4_EXTENSION_NAME,
        VK_KHR_SHADER_FLOAT_CONTROLS_EXTENSION_NAME,
    };
    if (!headless_) {
        devExts.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }

    // Enable Vulkan 1.3 + 1.2 + Hardware RT features cleanly (no duplicate deprecated feature structs)
    VkPhysicalDeviceRayQueryFeaturesKHR rayQueryFeat{};
    rayQueryFeat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    rayQueryFeat.rayQuery = VK_TRUE;

    VkPhysicalDeviceAccelerationStructureFeaturesKHR accelFeat{};
    accelFeat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    accelFeat.accelerationStructure = VK_TRUE;
    accelFeat.pNext = &rayQueryFeat;

    VkPhysicalDeviceVulkan13Features feat13{};
    feat13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    feat13.dynamicRendering = VK_TRUE;
    feat13.synchronization2 = VK_TRUE;
    feat13.shaderDemoteToHelperInvocation = VK_TRUE;
    feat13.pNext = &accelFeat;

    VkPhysicalDeviceVulkan12Features feat12{};
    feat12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    feat12.bufferDeviceAddress = VK_TRUE;
    feat12.descriptorIndexing = VK_TRUE;
    feat12.runtimeDescriptorArray = VK_TRUE;
    feat12.descriptorBindingPartiallyBound = VK_TRUE;
    feat12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    feat12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    feat12.scalarBlockLayout = VK_TRUE;
    feat12.hostQueryReset = VK_TRUE;
    feat12.pNext = &feat13;

    VkPhysicalDeviceFeatures2 feat2{};
    feat2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    feat2.features.shaderInt64 = VK_TRUE;
    feat2.features.samplerAnisotropy = VK_TRUE;
    feat2.features.fillModeNonSolid = VK_TRUE;
    feat2.features.fragmentStoresAndAtomics = VK_TRUE;
    feat2.pNext = &feat12;

    float queuePriority = 1.0f;
    VkDeviceQueueCreateInfo queueCI{};
    queueCI.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueCI.queueFamilyIndex = graphicsQueueFamily_;
    queueCI.queueCount = 1;
    queueCI.pQueuePriorities = &queuePriority;

    VkDeviceCreateInfo devCI{};
    devCI.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    devCI.pNext = &feat2;
    devCI.queueCreateInfoCount = 1;
    devCI.pQueueCreateInfos = &queueCI;
    devCI.enabledExtensionCount = static_cast<uint32_t>(devExts.size());
    devCI.ppEnabledExtensionNames = devExts.data();

    if (vkCreateDevice(physicalDevice_, &devCI, nullptr, &device_) != VK_SUCCESS) {
        RA2R_ERROR("vkCreateDevice failed!");
        return false;
    }
    volkLoadDevice(device_);

    vkGetDeviceQueue(device_, graphicsQueueFamily_, 0, &graphicsQueue_);

    // Create VMA allocator with Buffer Device Address support
    VmaVulkanFunctions vmaFuncs{};
    vmaFuncs.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    vmaFuncs.vkGetDeviceProcAddr   = vkGetDeviceProcAddr;

    VmaAllocatorCreateInfo vmaCI{};
    vmaCI.vulkanApiVersion = VK_API_VERSION_1_3;
    vmaCI.physicalDevice   = physicalDevice_;
    vmaCI.device           = device_;
    vmaCI.instance         = instance_;
    vmaCI.flags            = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    vmaCI.pVulkanFunctions = &vmaFuncs;

    if (vmaCreateAllocator(&vmaCI, &allocator_) != VK_SUCCESS) {
        RA2R_ERROR("vmaCreateAllocator failed!");
        return false;
    }

    // Command pools & upload fence
    VkCommandPoolCreateInfo poolCI{};
    poolCI.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolCI.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolCI.queueFamilyIndex = graphicsQueueFamily_;
    if (vkCreateCommandPool(device_, &poolCI, nullptr, &commandPool_) != VK_SUCCESS) {
        RA2R_ERROR("vkCreateCommandPool failed!");
        return false;
    }
    poolCI.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (vkCreateCommandPool(device_, &poolCI, nullptr, &uploadPool_) != VK_SUCCESS) {
        RA2R_ERROR("vkCreateCommandPool (upload) failed!");
        return false;
    }

    VkFenceCreateInfo fenceCI{};
    fenceCI.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    if (vkCreateFence(device_, &fenceCI, nullptr, &uploadFence_) != VK_SUCCESS) {
        RA2R_ERROR("vkCreateFence failed!");
        return false;
    }

    return true;
}

bool VulkanContext::CreateSwapchain(uint32_t width, uint32_t height) {
    if (headless_ || surface_ == VK_NULL_HANDLE) return true;

    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &caps);

    uint32_t fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &fmtCount, nullptr);
    std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &fmtCount, fmts.data());

    VkSurfaceFormatKHR chosen = fmts[0];
    for (const auto& f : fmts) {
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = f;
            break;
        }
    }
    swapchainFormat_ = chosen.format;

    if (caps.currentExtent.width != UINT32_MAX) {
        swapchainExtent_ = caps.currentExtent;
    } else {
        swapchainExtent_.width  = std::clamp(width,  caps.minImageExtent.width,  caps.maxImageExtent.width);
        swapchainExtent_.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }

    uint32_t imgCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imgCount > caps.maxImageCount) {
        imgCount = caps.maxImageCount;
    }

    VkSwapchainCreateInfoKHR scCI{};
    scCI.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    scCI.surface = surface_;
    scCI.minImageCount = imgCount;
    scCI.imageFormat = chosen.format;
    scCI.imageColorSpace = chosen.colorSpace;
    scCI.imageExtent = swapchainExtent_;
    scCI.imageArrayLayers = 1;
    scCI.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    scCI.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    scCI.preTransform = caps.currentTransform;
    scCI.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    scCI.presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR; // low latency; fallback FIFO if unsupported
    scCI.clipped = VK_TRUE;

    uint32_t pmCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice_, surface_, &pmCount, nullptr);
    std::vector<VkPresentModeKHR> pms(pmCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice_, surface_, &pmCount, pms.data());
    bool hasImmediate = false, hasMailbox = false;
    for (auto pm : pms) {
        if (pm == VK_PRESENT_MODE_MAILBOX_KHR) hasMailbox = true;
        if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) hasImmediate = true;
    }
    scCI.presentMode = hasMailbox ? VK_PRESENT_MODE_MAILBOX_KHR : (hasImmediate ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR);

    if (vkCreateSwapchainKHR(device_, &scCI, nullptr, &swapchain_) != VK_SUCCESS) {
        RA2R_ERROR("vkCreateSwapchainKHR failed!");
        return false;
    }

    uint32_t scImgCount = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &scImgCount, nullptr);
    swapchainImages_.resize(scImgCount);
    vkGetSwapchainImagesKHR(device_, swapchain_, &scImgCount, swapchainImages_.data());

    swapchainViews_.resize(scImgCount);
    for (uint32_t i = 0; i < scImgCount; ++i) {
        VkImageViewCreateInfo ivCI{};
        ivCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivCI.image = swapchainImages_[i];
        ivCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivCI.format = swapchainFormat_;
        ivCI.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCreateImageView(device_, &ivCI, nullptr, &swapchainViews_[i]);
    }
    return true;
}

void VulkanContext::DestroySwapchain() {
    for (auto v : swapchainViews_) {
        if (v) vkDestroyImageView(device_, v, nullptr);
    }
    swapchainViews_.clear();
    swapchainImages_.clear();
    if (swapchain_) {
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

AllocatedBuffer VulkanContext::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                            VmaMemoryUsage memUsage, VmaAllocationCreateFlags allocFlags,
                                            VkDeviceSize minAlignment) {
    AllocatedBuffer out{};
    out.size = std::max<VkDeviceSize>(size, 16);

    VkBufferCreateInfo bCI{};
    bCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bCI.size = out.size;
    bCI.usage = usage;
    bCI.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo aCI{};
    aCI.usage = memUsage;
    aCI.flags = allocFlags;

    VkResult res = VK_SUCCESS;
    if (minAlignment > 0) {
        res = vmaCreateBufferWithAlignment(allocator_, &bCI, &aCI, minAlignment, &out.buffer, &out.allocation, &out.allocInfo);
    } else {
        res = vmaCreateBuffer(allocator_, &bCI, &aCI, &out.buffer, &out.allocation, &out.allocInfo);
    }
    if (res != VK_SUCCESS) {
        RA2R_ERROR("vmaCreateBuffer failed (size=%llu, res=%d)", static_cast<unsigned long long>(size), static_cast<int>(res));
        return {};
    }

    if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) {
        out.deviceAddress = GetBufferAddress(out.buffer);
    }
    return out;
}

void VulkanContext::DestroyBuffer(AllocatedBuffer& buf) {
    if (buf.buffer != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, buf.buffer, buf.allocation);
        buf = {};
    }
}

AllocatedImage VulkanContext::CreateImage(uint32_t width, uint32_t height, VkFormat format,
                                          VkImageUsageFlags usage, VkImageAspectFlags aspect,
                                          uint32_t mipLevels) {
    AllocatedImage out{};
    out.format = format;
    out.extent = {width, height, 1};
    out.mipLevels = mipLevels;

    VkImageCreateInfo iCI{};
    iCI.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    iCI.imageType = VK_IMAGE_TYPE_2D;
    iCI.format = format;
    iCI.extent = out.extent;
    iCI.mipLevels = mipLevels;
    iCI.arrayLayers = 1;
    iCI.samples = VK_SAMPLE_COUNT_1_BIT;
    iCI.tiling = VK_IMAGE_TILING_OPTIMAL;
    iCI.usage = usage;
    iCI.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo aCI{};
    aCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

    if (vmaCreateImage(allocator_, &iCI, &aCI, &out.image, &out.allocation, nullptr) != VK_SUCCESS) {
        RA2R_ERROR("vmaCreateImage failed (%ux%u fmt=%d)", width, height, static_cast<int>(format));
        return {};
    }

    VkImageViewCreateInfo ivCI{};
    ivCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    ivCI.image = out.image;
    ivCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    ivCI.format = format;
    ivCI.subresourceRange = {aspect, 0, mipLevels, 0, 1};

    if (vkCreateImageView(device_, &ivCI, nullptr, &out.view) != VK_SUCCESS) {
        RA2R_ERROR("vkCreateImageView failed");
        vmaDestroyImage(allocator_, out.image, out.allocation);
        return {};
    }
    return out;
}

void VulkanContext::DestroyImage(AllocatedImage& img) {
    if (img.view) {
        vkDestroyImageView(device_, img.view, nullptr);
    }
    if (img.image) {
        vmaDestroyImage(allocator_, img.image, img.allocation);
    }
    img = {};
}

VkDeviceAddress VulkanContext::GetBufferAddress(VkBuffer buf) const {
    VkBufferDeviceAddressInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    info.buffer = buf;
    return vkGetBufferDeviceAddress(device_, &info);
}

void VulkanContext::ImmediateSubmit(const std::function<void(VkCommandBuffer cmd)>& fn) {
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = uploadPool_;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device_, &allocInfo, &cmd);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);

    fn(cmd);

    vkEndCommandBuffer(cmd);

    VkCommandBufferSubmitInfo cmdInfo{};
    cmdInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    cmdInfo.commandBuffer = cmd;

    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &cmdInfo;

    vkResetFences(device_, 1, &uploadFence_);
    vkQueueSubmit2(graphicsQueue_, 1, &submit, uploadFence_);
    vkWaitForFences(device_, 1, &uploadFence_, VK_TRUE, UINT64_MAX);

    vkFreeCommandBuffers(device_, uploadPool_, 1, &cmd);
}

void VulkanContext::Shutdown() {
    if (device_) {
        vkDeviceWaitIdle(device_);
        DestroySwapchain();
        if (uploadFence_) vkDestroyFence(device_, uploadFence_, nullptr);
        if (uploadPool_)  vkDestroyCommandPool(device_, uploadPool_, nullptr);
        if (commandPool_) vkDestroyCommandPool(device_, commandPool_, nullptr);
        if (allocator_)   vmaDestroyAllocator(allocator_);
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    if (surface_) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }
    if (debugMessenger_ && vkDestroyDebugUtilsMessengerEXT) {
        vkDestroyDebugUtilsMessengerEXT(instance_, debugMessenger_, nullptr);
        debugMessenger_ = VK_NULL_HANDLE;
    }
    if (instance_) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
}

} // namespace ra2r
