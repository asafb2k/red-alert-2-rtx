#include "render/AccelStruct.h"
#include "render/PipelineUtils.h"
#include "core/Log.h"
#include <cstring>
#include <algorithm>

namespace ra2r {

bool AccelStructManager::Init(VulkanContext* ctx, uint32_t maxInstances) {
    ctx_ = ctx;
    maxInstances_ = maxInstances;

    VkQueryPoolCreateInfo qpCI{};
    qpCI.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    qpCI.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
    qpCI.queryCount = 1;
    if (vkCreateQueryPool(ctx_->Device(), &qpCI, nullptr, &compactQueryPool_) != VK_SUCCESS) {
        RA2R_ERROR("Failed to create BLAS compaction query pool");
        return false;
    }

    // Pre-allocate double-buffered TLAS slots
    for (int s = 0; s < 2; ++s) {
        auto& slot = tlasSlots_[s];
        slot.capacity = maxInstances_;

        VkDeviceSize instSize = sizeof(VkAccelerationStructureInstanceKHR) * maxInstances_;
        slot.instanceBuffer = ctx_->CreateBuffer(
            instSize,
            VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
            VMA_MEMORY_USAGE_AUTO,
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT,
            16
        );

        VkAccelerationStructureGeometryInstancesDataKHR instData{};
        instData.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        instData.data.deviceAddress = slot.instanceBuffer.deviceAddress;

        VkAccelerationStructureGeometryKHR geom{};
        geom.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        geom.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        geom.geometry.instances = instData;

        VkAccelerationStructureBuildGeometryInfoKHR buildInfo{};
        buildInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        buildInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        buildInfo.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
        buildInfo.geometryCount = 1;
        buildInfo.pGeometries = &geom;

        VkAccelerationStructureBuildSizesInfoKHR sizes{};
        sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
        vkGetAccelerationStructureBuildSizesKHR(
            ctx_->Device(),
            VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
            &buildInfo,
            &maxInstances_,
            &sizes
        );

        slot.tlasBuffer = ctx_->CreateBuffer(
            sizes.accelerationStructureSize,
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
            0,
            256
        );

        slot.scratchBuffer = ctx_->CreateBuffer(
            sizes.buildScratchSize,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
            0,
            ctx_->MinAccelStructScratchAlignment()
        );

        VkAccelerationStructureCreateInfoKHR asCI{};
        asCI.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
        asCI.buffer = slot.tlasBuffer.buffer;
        asCI.size = sizes.accelerationStructureSize;
        asCI.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;

        if (vkCreateAccelerationStructureKHR(ctx_->Device(), &asCI, nullptr, &slot.tlas) != VK_SUCCESS) {
            RA2R_ERROR("Failed to create TLAS slot %d", s);
            return false;
        }
    }

    return true;
}

uint32_t AccelStructManager::CreateMesh(const std::string& name,
                                        const std::vector<Vertex>& vertices,
                                        const std::vector<uint32_t>& indices,
                                        bool buildBlas) {
    GpuMesh mesh{};
    mesh.name = name;
    mesh.vertexCount = static_cast<uint32_t>(vertices.size());
    mesh.indexCount = static_cast<uint32_t>(indices.size());
    mesh.triangleCount = mesh.indexCount / 3;
    mesh.buildBlas = buildBlas;

    VkDeviceSize vbSize = vertices.size() * sizeof(Vertex);
    VkDeviceSize ibSize = indices.size() * sizeof(uint32_t);

    AllocatedBuffer stagingVB = ctx_->CreateBuffer(
        vbSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    std::memcpy(stagingVB.allocInfo.pMappedData, vertices.data(), vbSize);

    AllocatedBuffer stagingIB = ctx_->CreateBuffer(
        ibSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT);
    std::memcpy(stagingIB.allocInfo.pMappedData, indices.data(), ibSize);

    VkBufferUsageFlags rtReadFlags =
        VK_BUFFER_USAGE_TRANSFER_DST_BIT |
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
        VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;

    mesh.vertexBuffer = ctx_->CreateBuffer(vbSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | rtReadFlags,
                                           VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, 16);
    mesh.indexBuffer  = ctx_->CreateBuffer(ibSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | rtReadFlags,
                                           VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, 4);

    ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
        VkBufferCopy vCopy{0, 0, vbSize};
        vkCmdCopyBuffer(cmd, stagingVB.buffer, mesh.vertexBuffer.buffer, 1, &vCopy);
        VkBufferCopy iCopy{0, 0, ibSize};
        vkCmdCopyBuffer(cmd, stagingIB.buffer, mesh.indexBuffer.buffer, 1, &iCopy);
    });

    ctx_->DestroyBuffer(stagingVB);
    ctx_->DestroyBuffer(stagingIB);

    // Build and COMPACT Hardware BLAS on RTX 4090 RT cores!
    if (buildBlas && mesh.triangleCount > 0) {
        VkAccelerationStructureGeometryTrianglesDataKHR tris{};
        tris.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        tris.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        tris.vertexData.deviceAddress = mesh.vertexBuffer.deviceAddress;
        tris.vertexStride = sizeof(Vertex);
        tris.maxVertex = mesh.vertexCount - 1;
        tris.indexType = VK_INDEX_TYPE_UINT32;
        tris.indexData.deviceAddress = mesh.indexBuffer.deviceAddress;

        VkAccelerationStructureGeometryKHR geom{};
        geom.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        geom.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
        geom.geometry.triangles = tris;

        VkAccelerationStructureBuildGeometryInfoKHR buildInfo{};
        buildInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        buildInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        buildInfo.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR |
                          VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
        buildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        buildInfo.geometryCount = 1;
        buildInfo.pGeometries = &geom;

        uint32_t primCount = mesh.triangleCount;
        VkAccelerationStructureBuildSizesInfoKHR sizes{};
        sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
        vkGetAccelerationStructureBuildSizesKHR(
            ctx_->Device(),
            VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
            &buildInfo,
            &primCount,
            &sizes
        );

        AllocatedBuffer tempBlasBuf = ctx_->CreateBuffer(
            sizes.accelerationStructureSize,
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, 256);

        AllocatedBuffer scratchBuf = ctx_->CreateBuffer(
            sizes.buildScratchSize,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, ctx_->MinAccelStructScratchAlignment());

        VkAccelerationStructureCreateInfoKHR asCI{};
        asCI.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
        asCI.buffer = tempBlasBuf.buffer;
        asCI.size = sizes.accelerationStructureSize;
        asCI.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;

        VkAccelerationStructureKHR tempBlas = VK_NULL_HANDLE;
        vkCreateAccelerationStructureKHR(ctx_->Device(), &asCI, nullptr, &tempBlas);

        buildInfo.dstAccelerationStructure = tempBlas;
        buildInfo.scratchData.deviceAddress = scratchBuf.deviceAddress;

        VkAccelerationStructureBuildRangeInfoKHR range{};
        range.primitiveCount = primCount;
        const VkAccelerationStructureBuildRangeInfoKHR* pRange = &range;

        vkResetQueryPool(ctx_->Device(), compactQueryPool_, 0, 1);

        ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
            vkCmdBuildAccelerationStructuresKHR(cmd, 1, &buildInfo, &pRange);
            InsertMemoryBarrier(cmd,
                VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
            vkCmdWriteAccelerationStructuresPropertiesKHR(
                cmd, 1, &tempBlas,
                VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR,
                compactQueryPool_, 0);
        });

        VkDeviceSize compactedSize = 0;
        vkGetQueryPoolResults(ctx_->Device(), compactQueryPool_, 0, 1, sizeof(VkDeviceSize),
                              &compactedSize, sizeof(VkDeviceSize), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);

        if (compactedSize > 0 && compactedSize < sizes.accelerationStructureSize) {
            mesh.blasBuffer = ctx_->CreateBuffer(
                compactedSize,
                VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, 256);

            VkAccelerationStructureCreateInfoKHR compCI{};
            compCI.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
            compCI.buffer = mesh.blasBuffer.buffer;
            compCI.size = compactedSize;
            compCI.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
            vkCreateAccelerationStructureKHR(ctx_->Device(), &compCI, nullptr, &mesh.blas);

            VkCopyAccelerationStructureInfoKHR copyInfo{};
            copyInfo.sType = VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR;
            copyInfo.src = tempBlas;
            copyInfo.dst = mesh.blas;
            copyInfo.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;

            ctx_->ImmediateSubmit([&](VkCommandBuffer cmd) {
                vkCmdCopyAccelerationStructureKHR(cmd, &copyInfo);
            });

            vkDestroyAccelerationStructureKHR(ctx_->Device(), tempBlas, nullptr);
            ctx_->DestroyBuffer(tempBlasBuf);
            mesh.originalBlasBytes = sizes.accelerationStructureSize;
            mesh.compactedBlasBytes = compactedSize;
        } else {
            mesh.blas = tempBlas;
            mesh.blasBuffer = tempBlasBuf;
            mesh.originalBlasBytes = sizes.accelerationStructureSize;
            mesh.compactedBlasBytes = sizes.accelerationStructureSize;
        }

        ctx_->DestroyBuffer(scratchBuf);

        VkAccelerationStructureDeviceAddressInfoKHR addrInfo{};
        addrInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
        addrInfo.accelerationStructure = mesh.blas;
        mesh.blasAddress = vkGetAccelerationStructureDeviceAddressKHR(ctx_->Device(), &addrInfo);

        blasCount_++;
        totalBlasTriangles_ += mesh.triangleCount;
        totalOriginalBytes_ += mesh.originalBlasBytes;
        totalCompactedBytes_ += mesh.compactedBlasBytes;
    }

    uint32_t idx = static_cast<uint32_t>(meshes_.size());
    meshes_.push_back(mesh);
    return idx;
}

void AccelStructManager::BuildTLAS(VkCommandBuffer cmd, uint32_t frameSlot,
                                   const std::vector<TlasInstanceInput>& instances) {
    auto& slot = tlasSlots_[frameSlot % 2];
    uint32_t count = 0;
    uint64_t triSum = 0;

    auto* dst = static_cast<VkAccelerationStructureInstanceKHR*>(slot.instanceBuffer.allocInfo.pMappedData);
    for (const auto& in : instances) {
        if (count >= slot.capacity) break;
        if (in.meshIndex >= meshes_.size()) continue;
        const auto& mesh = meshes_[in.meshIndex];
        if (!mesh.blas || !mesh.blasAddress) continue;

        VkAccelerationStructureInstanceKHR inst{};
        // Convert column-major glm::mat4 to row-major 3x4 VkTransformMatrixKHR
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 4; ++c) {
                inst.transform.matrix[r][c] = in.transform[c][r];
            }
        }
        inst.instanceCustomIndex = in.gpuInstanceIndex & 0x00FFFFFFu;
        inst.mask = in.mask;
        inst.instanceShaderBindingTableRecordOffset = 0;
        inst.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
        inst.accelerationStructureReference = mesh.blasAddress;
        dst[count++] = inst;
        triSum += mesh.triangleCount;
    }

    vmaFlushAllocation(ctx_->Allocator(), slot.instanceBuffer.allocation, 0,
                       sizeof(VkAccelerationStructureInstanceKHR) * std::max(count, 1u));

    lastTlasInstances_ = count;
    lastTlasTriangles_ = triSum;

    VkAccelerationStructureGeometryInstancesDataKHR instData{};
    instData.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    instData.arrayOfPointers = VK_FALSE;
    instData.data.deviceAddress = slot.instanceBuffer.deviceAddress;

    VkAccelerationStructureGeometryKHR geom{};
    geom.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geom.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geom.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
    geom.geometry.instances = instData;

    VkAccelerationStructureBuildGeometryInfoKHR buildInfo{};
    buildInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    buildInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    buildInfo.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
    buildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    buildInfo.dstAccelerationStructure = slot.tlas;
    buildInfo.geometryCount = 1;
    buildInfo.pGeometries = &geom;
    buildInfo.scratchData.deviceAddress = slot.scratchBuffer.deviceAddress;

    VkAccelerationStructureBuildRangeInfoKHR range{};
    range.primitiveCount = count;
    const VkAccelerationStructureBuildRangeInfoKHR* pRange = &range;

    vkCmdBuildAccelerationStructuresKHR(cmd, 1, &buildInfo, &pRange);

    InsertMemoryBarrier(cmd,
        VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
        VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
}

void AccelStructManager::Shutdown() {
    if (!ctx_) return;
    for (int s = 0; s < 2; ++s) {
        if (tlasSlots_[s].tlas) {
            vkDestroyAccelerationStructureKHR(ctx_->Device(), tlasSlots_[s].tlas, nullptr);
            tlasSlots_[s].tlas = VK_NULL_HANDLE;
        }
        ctx_->DestroyBuffer(tlasSlots_[s].tlasBuffer);
        ctx_->DestroyBuffer(tlasSlots_[s].instanceBuffer);
        ctx_->DestroyBuffer(tlasSlots_[s].scratchBuffer);
    }
    for (auto& m : meshes_) {
        if (m.blas) {
            vkDestroyAccelerationStructureKHR(ctx_->Device(), m.blas, nullptr);
        }
        ctx_->DestroyBuffer(m.blasBuffer);
        ctx_->DestroyBuffer(m.vertexBuffer);
        ctx_->DestroyBuffer(m.indexBuffer);
    }
    meshes_.clear();
    if (compactQueryPool_) {
        vkDestroyQueryPool(ctx_->Device(), compactQueryPool_, nullptr);
        compactQueryPool_ = VK_NULL_HANDLE;
    }
}

} // namespace ra2r
