#pragma once

#include "render/VulkanContext.h"
#include "core/Types.h"
#include <vector>
#include <string>

namespace ra2r {

struct GpuMesh {
    std::string name;
    AllocatedBuffer vertexBuffer;
    AllocatedBuffer indexBuffer;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    uint32_t triangleCount = 0;

    VkAccelerationStructureKHR blas = VK_NULL_HANDLE;
    AllocatedBuffer blasBuffer;
    VkDeviceAddress blasAddress = 0;
    uint64_t originalBlasBytes = 0;
    uint64_t compactedBlasBytes = 0;
    bool buildBlas = true;
};

struct TlasInstanceInput {
    uint32_t meshIndex = 0;
    uint32_t gpuInstanceIndex = 0;
    glm::mat4 transform = glm::mat4(1.0f);
    uint8_t mask = 0xFF;
    bool doubleSided = false;
};

class AccelStructManager {
public:
    bool Init(VulkanContext* ctx, uint32_t maxInstances = 4096);
    void Shutdown();

    // Uploads vertex/index buffers and builds a COMPACTED hardware BLAS
    uint32_t CreateMesh(const std::string& name,
                        const std::vector<Vertex>& vertices,
                        const std::vector<uint32_t>& indices,
                        bool buildBlas = true);

    // Rebuilds hardware TLAS for the current frame on cmd
    void BuildTLAS(VkCommandBuffer cmd, uint32_t frameSlot, const std::vector<TlasInstanceInput>& instances);

    const GpuMesh& GetMesh(uint32_t idx) const { return meshes_[idx]; }
    uint32_t MeshCount() const { return static_cast<uint32_t>(meshes_.size()); }
    VkAccelerationStructureKHR CurrentTLAS(uint32_t frameSlot) const { return tlasSlots_[frameSlot % 2].tlas; }

    uint32_t BlasCount() const { return blasCount_; }
    uint64_t TotalBlasTriangles() const { return totalBlasTriangles_; }
    uint64_t TotalBlasOriginalBytes() const { return totalOriginalBytes_; }
    uint64_t TotalBlasCompactedBytes() const { return totalCompactedBytes_; }
    uint32_t LastTlasInstances() const { return lastTlasInstances_; }
    uint64_t LastTlasTriangles() const { return lastTlasTriangles_; }

private:
    struct TlasSlot {
        VkAccelerationStructureKHR tlas = VK_NULL_HANDLE;
        AllocatedBuffer tlasBuffer;
        AllocatedBuffer instanceBuffer;
        AllocatedBuffer scratchBuffer;
        uint32_t capacity = 0;
    };

    VulkanContext* ctx_ = nullptr;
    VkQueryPool compactQueryPool_ = VK_NULL_HANDLE;
    std::vector<GpuMesh> meshes_;
    TlasSlot tlasSlots_[2]{};
    uint32_t maxInstances_ = 4096;

    uint32_t blasCount_ = 0;
    uint64_t totalBlasTriangles_ = 0;
    uint64_t totalOriginalBytes_ = 0;
    uint64_t totalCompactedBytes_ = 0;
    uint32_t lastTlasInstances_ = 0;
    uint64_t lastTlasTriangles_ = 0;
};

} // namespace ra2r
