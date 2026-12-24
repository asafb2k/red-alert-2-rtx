#pragma once

#include "core/Types.h"
#include "render/AccelStruct.h"
#include "render/TextureManager.h"
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <vector>

namespace ra2r {

struct LoadedNode {
    std::string name;
    int parentIndex = -1;
    glm::vec3 translation = glm::vec3(0.0f);
    glm::quat rotation    = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale       = glm::vec3(1.0f);
    glm::mat4 localMatrix = glm::mat4(1.0f);
    bool hasMatrix = false;

    // Optional mesh primitives attached to this node
    struct PrimitiveRef {
        uint32_t meshIndex = 0;
        uint32_t materialIndex = 0;
        uint32_t flags = INST_FLAG_CAST_SHADOW;
    };
    std::vector<PrimitiveRef> primitives;
};

struct LoadedModel {
    std::string name;
    std::string sourcePath;
    std::vector<LoadedNode> nodes;
    glm::vec3 boundsMin = glm::vec3(0.0f);
    glm::vec3 boundsMax = glm::vec3(0.0f);
    uint64_t totalTriangles = 0;
};

class AssetLoader {
public:
    static bool LoadGLTF(const std::string& path,
                         AccelStructManager& accelMgr,
                         TextureManager& texMgr,
                         std::vector<GpuMaterial>& materials,
                         LoadedModel& outModel);

    // Compute smooth normals (if missing) & tangents for any triangle mesh
    static void ComputeNormalsAndTangents(std::vector<Vertex>& vertices,
                                          const std::vector<uint32_t>& indices,
                                          bool computeNormals,
                                          bool computeTangents);
};

} // namespace ra2r
