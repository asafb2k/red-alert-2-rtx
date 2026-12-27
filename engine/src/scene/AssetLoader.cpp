#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <nlohmann/json.hpp>
#include <tiny_gltf.h>
#include <meshoptimizer.h>

#include "scene/AssetLoader.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>

namespace ra2r {

namespace {

std::string ToLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string StripAssetVariantSuffix(const std::string& stem) {
    std::string out = stem;
    static const char* kSuffixes[] = {"_lod0", "_lod1", "_lod2", "_lod3", "_hulk", "_d"};
    bool stripped = true;
    while (stripped) {
        stripped = false;
        std::string low = ToLowerAscii(out);
        for (const char* suf : kSuffixes) {
            size_t len = std::strlen(suf);
            if (low.size() > len && low.compare(low.size() - len, len, suf) == 0) {
                out.erase(out.size() - len);
                stripped = true;
                break;
            }
        }
    }
    return out;
}

bool IsSingleAssetDirectory(const std::filesystem::path& dir) {
    if (!std::filesystem::exists(dir) || !std::filesystem::is_directory(dir)) return false;
    std::string firstBase;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (!entry.is_regular_file()) continue;
        std::string ext = ToLowerAscii(entry.path().extension().string());
        if (ext != ".glb" && ext != ".gltf") continue;
        std::string b = ToLowerAscii(StripAssetVariantSuffix(entry.path().stem().string()));
        if (firstBase.empty()) {
            firstBase = b;
        } else if (b != firstBase) {
            return false; // Shared multi-asset directory (e.g. env_temperate_river_tile/export)
        }
    }
    return !firstBase.empty();
}

std::string FindCompanionTexture(const std::filesystem::path& dir, const std::string& stemPrefix, const std::string& suffix) {
    static const char* kExts[] = {".ktx2", ".dds", ".png", ".jpg", ".tga"};
    std::string baseStem = StripAssetVariantSuffix(stemPrefix);
    // Prefer 2k/ companion PNGs when present (4x faster CPU decode while keeping full 1024px+ GPU sharpness),
    // and check variants_tex/, variants/, and sets/ subdirs for dedicated _D/_HULK and multi-set _hcm PBR atlases!
    std::vector<std::filesystem::path> searchDirs;
    auto pushIfDir = [&](const std::filesystem::path& p) {
        if (std::filesystem::exists(p) && std::filesystem::is_directory(p)) searchDirs.push_back(p);
    };
    pushIfDir(dir / "variants_tex");
    pushIfDir(dir / "variants" / "2k");
    pushIfDir(dir / "variants");
    pushIfDir(dir / "damaged");
    pushIfDir(dir / "hulk");
    pushIfDir(dir / "base_tex" / "2k");
    pushIfDir(dir / "base_tex");
    pushIfDir(dir / "2k");
    searchDirs.push_back(dir);
    if (std::filesystem::exists(dir / "sets") && std::filesystem::is_directory(dir / "sets")) {
        pushIfDir(dir / "sets" / "2k");
        searchDirs.push_back(dir / "sets");
        for (const auto& sub : std::filesystem::directory_iterator(dir / "sets")) {
            if (!sub.is_directory()) continue;
            if (ToLowerAscii(sub.path().filename().string()) == "2k") continue;
            pushIfDir(sub.path() / "2k");
            searchDirs.push_back(sub.path());
        }
    }

    // 1. Exact variant stem FIRST (e.g. all_gi_D_alb.png, sov_conyard_HULK_alb.png in dir or variants_tex/)
    if (ToLowerAscii(stemPrefix) != ToLowerAscii(baseStem)) {
        for (const auto& sd : searchDirs) {
            for (const char* ext : kExts) {
                auto candidate = sd / (stemPrefix + suffix + ext);
                if (std::filesystem::exists(candidate)) {
                    return candidate.string();
                }
            }
        }
    }

    // 2. Stripped baseStem fallback (e.g. prop_pine_tree_alb.png, sov_war_factory_alb.png)
    for (const auto& sd : searchDirs) {
        for (const char* ext : kExts) {
            auto candidate = sd / (baseStem + suffix + ext);
            if (std::filesystem::exists(candidate)) {
                return candidate.string();
            }
        }
    }

    // 3. Fallback suffix scan ONLY if directory belongs to a single asset (prevents cross-contamination in shared prop dirs!)
    if (IsSingleAssetDirectory(dir)) {
        for (const auto& sd : searchDirs) {
            if (sd.filename() == "variants_tex") continue; // never cross-match _D/_HULK textures onto intact meshes
            if (!std::filesystem::exists(sd) || !std::filesystem::is_directory(sd)) continue;
            for (const auto& entry : std::filesystem::directory_iterator(sd)) {
                if (!entry.is_regular_file()) continue;
                std::string low = ToLowerAscii(entry.path().filename().string());
                for (const char* ext : kExts) {
                    std::string tail = suffix + ext;
                    if (low.size() >= tail.size() && low.compare(low.size() - tail.size(), tail.size(), tail) == 0) {
                        return entry.path().string();
                    }
                }
            }
        }
    }
    return "";
}

uint32_t FloatBits(float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

} // namespace

void AssetLoader::ComputeNormalsAndTangents(std::vector<Vertex>& vertices,
                                            const std::vector<uint32_t>& indices,
                                            bool computeNormals,
                                            bool computeTangents) {
    if (computeNormals) {
        for (auto& v : vertices) v.normal = glm::vec3(0.0f);
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            uint32_t i0 = indices[i], i1 = indices[i + 1], i2 = indices[i + 2];
            glm::vec3 e1 = vertices[i1].pos - vertices[i0].pos;
            glm::vec3 e2 = vertices[i2].pos - vertices[i0].pos;
            glm::vec3 n = glm::cross(e1, e2);
            vertices[i0].normal += n;
            vertices[i1].normal += n;
            vertices[i2].normal += n;
        }
        for (auto& v : vertices) {
            float l = glm::length(v.normal);
            v.normal = (l > 1e-6f) ? (v.normal / l) : glm::vec3(0.0f, 1.0f, 0.0f);
        }
    }

    if (computeTangents) {
        std::vector<glm::vec3> tan1(vertices.size(), glm::vec3(0.0f));
        std::vector<glm::vec3> tan2(vertices.size(), glm::vec3(0.0f));
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            uint32_t i0 = indices[i], i1 = indices[i + 1], i2 = indices[i + 2];
            const auto& v0 = vertices[i0];
            const auto& v1 = vertices[i1];
            const auto& v2 = vertices[i2];

            glm::vec3 e1 = v1.pos - v0.pos;
            glm::vec3 e2 = v2.pos - v0.pos;
            float du1 = v1.u - v0.u, dv1 = v1.v - v0.v;
            float du2 = v2.u - v0.u, dv2 = v2.v - v0.v;
            float denom = du1 * dv2 - du2 * dv1;
            if (std::fabs(denom) < 1e-8f) continue;
            float r = 1.0f / denom;
            glm::vec3 sdir = (e1 * dv2 - e2 * dv1) * r;
            glm::vec3 tdir = (e2 * du1 - e1 * du2) * r;
            tan1[i0] += sdir; tan1[i1] += sdir; tan1[i2] += sdir;
            tan2[i0] += tdir; tan2[i1] += tdir; tan2[i2] += tdir;
        }
        for (size_t i = 0; i < vertices.size(); ++i) {
            const glm::vec3& n = vertices[i].normal;
            glm::vec3 t = tan1[i];
            t = t - n * glm::dot(n, t);
            float l = glm::length(t);
            if (l > 1e-6f) {
                t /= l;
                float w = (glm::dot(glm::cross(n, t), tan2[i]) < 0.0f) ? -1.0f : 1.0f;
                vertices[i].tangent = glm::vec4(t, w);
            } else {
                glm::vec3 up = (std::fabs(n.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
                vertices[i].tangent = glm::vec4(glm::normalize(glm::cross(up, n)), 1.0f);
            }
        }
    }
}

bool AssetLoader::LoadGLTF(const std::string& path,
                           AccelStructManager& accelMgr,
                           TextureManager& texMgr,
                           std::vector<GpuMaterial>& materials,
                           LoadedModel& outModel) {
    if (!std::filesystem::exists(path)) {
        RA2R_ERROR("GLTF/GLB not found: %s", path.c_str());
        return false;
    }

    tinygltf::Model gltf;
    tinygltf::TinyGLTF loader;
    std::string err, warn;

    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    bool ok = (ext == ".glb")
        ? loader.LoadBinaryFromFile(&gltf, &err, &warn, path)
        : loader.LoadASCIIFromFile(&gltf, &err, &warn, path);

    if (!warn.empty()) RA2R_WARN("tinygltf warning (%s): %s", path.c_str(), warn.c_str());
    if (!ok) {
        RA2R_ERROR("tinygltf failed (%s): %s", path.c_str(), err.c_str());
        return false;
    }

    std::filesystem::path fsPath(path);
    std::filesystem::path dir = fsPath.parent_path();
    std::string stem = fsPath.stem().string();

    outModel = {};
    outModel.name = stem;
    outModel.sourcePath = path;
    outModel.boundsMin = glm::vec3(1e9f);
    outModel.boundsMax = glm::vec3(-1e9f);

    // Companion 4K/2K PBR textures next to GLB (_alb, _nrm, _orm, _ems, _hcm)
    std::string compAlb = FindCompanionTexture(dir, stem, "_alb");
    std::string compNrm = FindCompanionTexture(dir, stem, "_nrm");
    std::string compOrm = FindCompanionTexture(dir, stem, "_orm");
    std::string compEms = FindCompanionTexture(dir, stem, "_ems");
    std::string compHcm = FindCompanionTexture(dir, stem, "_hcm");

    uint32_t compAlbId = compAlb.empty() ? TextureManager::TEX_WHITE  : texMgr.LoadTexture(compAlb, true);
    uint32_t compNrmId = compNrm.empty() ? TextureManager::TEX_NORMAL : texMgr.LoadTexture(compNrm, false);
    uint32_t compOrmId = compOrm.empty() ? TextureManager::TEX_ORM    : texMgr.LoadTexture(compOrm, false);
    uint32_t compEmsId = compEms.empty() ? TextureManager::TEX_BLACK  : texMgr.LoadTexture(compEms, true);
    uint32_t compHcmId = compHcm.empty() ? TextureManager::TEX_BLACK  : texMgr.LoadTexture(compHcm, false);

    // Detect multi-4K texture-set GLBs (e.g. sov_refinery, all_chrono_miner, sov_tesla_tank, sov_barracks, sov_v3)
    int distinctBaseTexSources = 0;
    {
        std::vector<int> seenSrc;
        for (const auto& gm : gltf.materials) {
            int ti = gm.pbrMetallicRoughness.baseColorTexture.index;
            if (ti >= 0 && ti < static_cast<int>(gltf.textures.size())) {
                int src = gltf.textures[ti].source;
                if (src >= 0 && std::find(seenSrc.begin(), seenSrc.end(), src) == seenSrc.end()) {
                    seenSrc.push_back(src);
                }
            }
        }
        distinctBaseTexSources = static_cast<int>(seenSrc.size());
    }
    bool isMultiSetGlb = (distinctBaseTexSources > 1);

    // Upload embedded GLTF images whenever this is a multi-set GLB OR companion PBR maps are missing
    std::vector<uint32_t> embeddedTexIds(gltf.images.size(), TextureManager::TEX_WHITE);
    bool useCompanionsOnly = !isMultiSetGlb && !compAlb.empty() && !compNrm.empty() && !compOrm.empty();
    if (!useCompanionsOnly) {
        for (size_t i = 0; i < gltf.images.size(); ++i) {
            const auto& img = gltf.images[i];
            if (!img.image.empty() && img.width > 0 && img.height > 0) {
                std::vector<uint8_t> rgba;
                const uint8_t* ptr = img.image.data();
                if (img.component == 3) {
                    rgba.resize(static_cast<size_t>(img.width) * img.height * 4);
                    for (int p = 0; p < img.width * img.height; ++p) {
                        rgba[p * 4 + 0] = img.image[p * 3 + 0];
                        rgba[p * 4 + 1] = img.image[p * 3 + 1];
                        rgba[p * 4 + 2] = img.image[p * 3 + 2];
                        rgba[p * 4 + 3] = 255;
                    }
                    ptr = rgba.data();
                }
                std::string nm = ToLowerAscii(img.name);
                bool isSrgb = (nm.find("nrm") == std::string::npos && nm.find("normal") == std::string::npos &&
                               nm.find("orm") == std::string::npos && nm.find("rough") == std::string::npos &&
                               nm.find("metal") == std::string::npos && nm.find("hcm") == std::string::npos &&
                               nm.find("hgt") == std::string::npos);
                embeddedTexIds[i] = texMgr.CreateTextureRGBA8(stem + "_img" + std::to_string(i),
                                                              static_cast<uint32_t>(img.width),
                                                              static_cast<uint32_t>(img.height),
                                                              ptr, isSrgb, true);
            }
        }
    }

    // Build GPU materials (preserving GLASS BLEND RT reflections and multi-4K PBR texture sets!)
    std::vector<uint32_t> matMap(std::max<size_t>(1, gltf.materials.size()), 0);
    if (gltf.materials.empty()) {
        GpuMaterial m{};
        m.tex0 = {compAlbId, compNrmId, compOrmId, compEmsId};
        m.tex1 = {compHcmId, 0u, FloatBits(1.0f), FloatBits(0.5f)};
        if (!compAlb.empty()) m.tex1.y |= MAT_FLAG_HAS_ALB;
        if (!compNrm.empty()) m.tex1.y |= MAT_FLAG_HAS_NRM;
        if (!compOrm.empty()) m.tex1.y |= MAT_FLAG_HAS_ORM;
        if (!compEms.empty()) m.tex1.y |= MAT_FLAG_HAS_EMS;
        if (!compHcm.empty()) m.tex1.y |= MAT_FLAG_HAS_HCM;
        matMap[0] = static_cast<uint32_t>(materials.size());
        materials.push_back(m);
    } else {
        for (size_t mi = 0; mi < gltf.materials.size(); ++mi) {
            const auto& gm = gltf.materials[mi];
            GpuMaterial m{};
            const auto& pbr = gm.pbrMetallicRoughness;
            if (pbr.baseColorFactor.size() == 4) {
                m.baseColorFactor = glm::vec4(pbr.baseColorFactor[0], pbr.baseColorFactor[1],
                                              pbr.baseColorFactor[2], pbr.baseColorFactor[3]);
            }
            m.pbrParams.x = static_cast<float>(pbr.roughnessFactor);
            m.pbrParams.y = static_cast<float>(pbr.metallicFactor);
            m.pbrParams.z = 1.0f;
            m.pbrParams.w = 0.25f;

            if (gm.emissiveFactor.size() == 3) {
                float eMax = std::max({static_cast<float>(gm.emissiveFactor[0]),
                                       static_cast<float>(gm.emissiveFactor[1]),
                                       static_cast<float>(gm.emissiveFactor[2])});
                m.emissiveFactor = glm::vec4(gm.emissiveFactor[0], gm.emissiveFactor[1], gm.emissiveFactor[2],
                                             eMax > 0.01f ? 2.2f : 0.0f);
            }

            std::string matNameLow = ToLowerAscii(gm.name);
            bool isGlass = (gm.alphaMode == "BLEND") || (matNameLow.find("glass") != std::string::npos && pbr.baseColorTexture.index < 0);
            bool hasOwnAnyTex = (pbr.baseColorTexture.index >= 0 || gm.normalTexture.index >= 0 ||
                                 pbr.metallicRoughnessTexture.index >= 0 || gm.emissiveTexture.index >= 0);

            uint32_t albId = TextureManager::TEX_WHITE;
            uint32_t nrmId = TextureManager::TEX_NORMAL;
            uint32_t ormId = TextureManager::TEX_ORM;
            uint32_t emsId = TextureManager::TEX_BLACK;
            uint32_t hcmId = TextureManager::TEX_BLACK;
            uint32_t flags = 0;

            if (isGlass) {
                // Pristine reflective hardware-RT glass: NEVER slap opaque body albedo or HCM onto glass!
                m.pbrParams.x = std::clamp(m.pbrParams.x, 0.02f, 0.14f);
                m.pbrParams.y = 0.0f;
                m.pbrParams.w = 1.0f;
                flags |= MAT_FLAG_GLASS;
            } else if (isMultiSetGlb || (!useCompanionsOnly && hasOwnAnyTex)) {
                auto getEmb = [&](int texIdx, uint32_t fallback, uint32_t flagBit) -> uint32_t {
                    if (texIdx >= 0 && texIdx < static_cast<int>(gltf.textures.size())) {
                        int src = gltf.textures[texIdx].source;
                        if (src >= 0 && src < static_cast<int>(embeddedTexIds.size())) {
                            flags |= flagBit;
                            return embeddedTexIds[src];
                        }
                    }
                    return fallback;
                };
                albId = getEmb(pbr.baseColorTexture.index, TextureManager::TEX_WHITE,  MAT_FLAG_HAS_ALB);
                nrmId = getEmb(gm.normalTexture.index,     TextureManager::TEX_NORMAL, MAT_FLAG_HAS_NRM);
                ormId = getEmb(pbr.metallicRoughnessTexture.index, TextureManager::TEX_ORM, MAT_FLAG_HAS_ORM);
                emsId = getEmb(gm.emissiveTexture.index,   TextureManager::TEX_BLACK,  MAT_FLAG_HAS_EMS);

                // Match per-material companion _hcm texture (e.g. all_chrono_miner_HULL_CAB_hcm.png or baseStem_hcm.png)
                if (pbr.baseColorTexture.index >= 0 && pbr.baseColorTexture.index < static_cast<int>(gltf.textures.size())) {
                    int src = gltf.textures[pbr.baseColorTexture.index].source;
                    if (src >= 0 && src < static_cast<int>(gltf.images.size())) {
                        std::string imgName = gltf.images[src].name;
                        std::string imgLow = ToLowerAscii(imgName);
                        std::string matPrefix = imgName;
                        if (imgLow.size() > 4 && imgLow.compare(imgLow.size() - 4, 4, "_alb") == 0) {
                            matPrefix = imgName.substr(0, imgName.size() - 4);
                        }
                        std::string matHcm = FindCompanionTexture(dir, matPrefix, "_hcm");
                        if (matHcm.empty() && !gm.name.empty()) {
                            std::string mKey = gm.name;
                            std::string mLow = ToLowerAscii(mKey);
                            if (mLow.size() > 4 && mLow.compare(mLow.size() - 4, 4, "_pbr") == 0) {
                                mKey = mKey.substr(0, mKey.size() - 4);
                            }
                            matHcm = FindCompanionTexture(dir, mKey, "_hcm");
                            if (matHcm.empty()) {
                                // Handle primary cab/armor sets whose HCM sits at <asset>_hcm.png (e.g. sov_demo_truck_CAB, sov_dreadnought_ARMOR)
                                std::string mKeyLow = ToLowerAscii(mKey);
                                if (mKeyLow.size() > 4 && mKeyLow.compare(mKeyLow.size() - 4, 4, "_cab") == 0) {
                                    matHcm = FindCompanionTexture(dir, mKey.substr(0, mKey.size() - 4), "_hcm");
                                } else if (mKeyLow.size() > 6 && mKeyLow.compare(mKeyLow.size() - 6, 6, "_armor") == 0) {
                                    matHcm = FindCompanionTexture(dir, mKey.substr(0, mKey.size() - 6), "_hcm");
                                }
                            }
                        }
                        if (!matHcm.empty()) {
                            hcmId = texMgr.LoadTexture(matHcm, false);
                            flags |= MAT_FLAG_HAS_HCM;
                        } else if (!compHcm.empty() && ToLowerAscii(matPrefix) == ToLowerAscii(StripAssetVariantSuffix(stem))) {
                            hcmId = compHcmId;
                            flags |= MAT_FLAG_HAS_HCM;
                        }
                    }
                }
            } else if (hasOwnAnyTex || distinctBaseTexSources == 0) {
                // Single-atlas hero/prop GLB using clean companion 4K PBR maps
                albId = compAlbId;
                nrmId = compNrmId;
                ormId = compOrmId;
                emsId = compEmsId;
                hcmId = compHcmId;
                if (!compAlb.empty()) flags |= MAT_FLAG_HAS_ALB;
                if (!compNrm.empty()) flags |= MAT_FLAG_HAS_NRM;
                if (!compOrm.empty()) flags |= MAT_FLAG_HAS_ORM;
                if (!compEms.empty()) {
                    flags |= MAT_FLAG_HAS_EMS;
                    if (m.emissiveFactor.a <= 0.01f) m.emissiveFactor = glm::vec4(1.0f, 1.0f, 1.0f, 2.2f);
                }
                if (!compHcm.empty()) flags |= MAT_FLAG_HAS_HCM;
            }
            if (gm.alphaMode == "MASK") flags |= MAT_FLAG_ALPHA_CUT;

            m.tex0 = {albId, nrmId, ormId, emsId};
            m.tex1 = {hcmId, flags, FloatBits(1.0f), FloatBits(static_cast<float>(gm.alphaCutoff))};

            matMap[mi] = static_cast<uint32_t>(materials.size());
            materials.push_back(m);
        }
    }

    // Build GPU meshes per GLTF mesh primitive (with meshoptimizer + compacted BLAS!)
    struct MeshPrims {
        std::vector<LoadedNode::PrimitiveRef> refs;
        glm::vec3 bMin = glm::vec3(1e9f);
        glm::vec3 bMax = glm::vec3(-1e9f);
    };
    std::vector<MeshPrims> gltfMeshes(gltf.meshes.size());

    for (size_t mi = 0; mi < gltf.meshes.size(); ++mi) {
        const auto& gm = gltf.meshes[mi];
        for (size_t pi = 0; pi < gm.primitives.size(); ++pi) {
            const auto& prim = gm.primitives[pi];
            if (prim.mode != TINYGLTF_MODE_TRIANGLES && prim.mode != -1) continue;

            auto posIt = prim.attributes.find("POSITION");
            if (posIt == prim.attributes.end()) continue;

            const auto& posAcc = gltf.accessors[posIt->second];
            const auto& posBV  = gltf.bufferViews[posAcc.bufferView];
            const auto& posBuf = gltf.buffers[posBV.buffer];
            const uint8_t* posData = posBuf.data.data() + posBV.byteOffset + posAcc.byteOffset;
            size_t posStride = posAcc.ByteStride(posBV) ? posAcc.ByteStride(posBV) : 12;

            std::vector<Vertex> vertices(posAcc.count);
            for (size_t v = 0; v < posAcc.count; ++v) {
                const float* p = reinterpret_cast<const float*>(posData + v * posStride);
                vertices[v].pos = glm::vec3(p[0], p[1], p[2]);
                vertices[v].u = 0.0f;
                vertices[v].v = 0.0f;
                vertices[v].normal = glm::vec3(0.0f, 1.0f, 0.0f);
                vertices[v].tangent = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
                gltfMeshes[mi].bMin = glm::min(gltfMeshes[mi].bMin, vertices[v].pos);
                gltfMeshes[mi].bMax = glm::max(gltfMeshes[mi].bMax, vertices[v].pos);
            }

            bool hasNormals = false;
            auto nrmIt = prim.attributes.find("NORMAL");
            if (nrmIt != prim.attributes.end()) {
                hasNormals = true;
                const auto& acc = gltf.accessors[nrmIt->second];
                const auto& bv  = gltf.bufferViews[acc.bufferView];
                const uint8_t* d = gltf.buffers[bv.buffer].data.data() + bv.byteOffset + acc.byteOffset;
                size_t stride = acc.ByteStride(bv) ? acc.ByteStride(bv) : 12;
                for (size_t v = 0; v < std::min(acc.count, vertices.size()); ++v) {
                    const float* n = reinterpret_cast<const float*>(d + v * stride);
                    vertices[v].normal = glm::normalize(glm::vec3(n[0], n[1], n[2]));
                }
            }

            auto uvIt = prim.attributes.find("TEXCOORD_0");
            if (uvIt != prim.attributes.end()) {
                const auto& acc = gltf.accessors[uvIt->second];
                const auto& bv  = gltf.bufferViews[acc.bufferView];
                const uint8_t* d = gltf.buffers[bv.buffer].data.data() + bv.byteOffset + acc.byteOffset;
                size_t stride = acc.ByteStride(bv) ? acc.ByteStride(bv) : 8;
                for (size_t v = 0; v < std::min(acc.count, vertices.size()); ++v) {
                    const float* uv = reinterpret_cast<const float*>(d + v * stride);
                    vertices[v].u = uv[0];
                    vertices[v].v = uv[1];
                }
            }

            bool hasTangents = false;
            auto tanIt = prim.attributes.find("TANGENT");
            if (tanIt != prim.attributes.end()) {
                hasTangents = true;
                const auto& acc = gltf.accessors[tanIt->second];
                const auto& bv  = gltf.bufferViews[acc.bufferView];
                const uint8_t* d = gltf.buffers[bv.buffer].data.data() + bv.byteOffset + acc.byteOffset;
                size_t stride = acc.ByteStride(bv) ? acc.ByteStride(bv) : 16;
                for (size_t v = 0; v < std::min(acc.count, vertices.size()); ++v) {
                    const float* t = reinterpret_cast<const float*>(d + v * stride);
                    vertices[v].tangent = glm::vec4(t[0], t[1], t[2], t[3]);
                }
            }

            std::vector<uint32_t> indices;
            if (prim.indices >= 0) {
                const auto& acc = gltf.accessors[prim.indices];
                const auto& bv  = gltf.bufferViews[acc.bufferView];
                const uint8_t* d = gltf.buffers[bv.buffer].data.data() + bv.byteOffset + acc.byteOffset;
                indices.resize(acc.count);
                if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
                    std::memcpy(indices.data(), d, acc.count * sizeof(uint32_t));
                } else if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                    const uint16_t* s = reinterpret_cast<const uint16_t*>(d);
                    for (size_t k = 0; k < acc.count; ++k) indices[k] = s[k];
                } else if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
                    for (size_t k = 0; k < acc.count; ++k) indices[k] = d[k];
                }
            } else {
                indices.resize(vertices.size());
                for (size_t k = 0; k < vertices.size(); ++k) indices[k] = static_cast<uint32_t>(k);
            }

            if (indices.size() < 3) continue;

            ComputeNormalsAndTangents(vertices, indices, !hasNormals, !hasTangents);

            // Optimize mesh with meshoptimizer for vertex cache & RT traversal locality
            std::vector<uint32_t> optIndices(indices.size());
            meshopt_optimizeVertexCache(optIndices.data(), indices.data(), indices.size(), vertices.size());
            meshopt_optimizeOverdraw(optIndices.data(), optIndices.data(), indices.size(),
                                     &vertices[0].pos.x, vertices.size(), sizeof(Vertex), 1.05f);
            std::vector<Vertex> optVerts(vertices.size());
            size_t newVertCount = meshopt_optimizeVertexFetch(optVerts.data(), optIndices.data(),
                                                              optIndices.size(), vertices.data(),
                                                              vertices.size(), sizeof(Vertex));
            optVerts.resize(newVertCount);

            std::string primName = stem + "_" + (gm.name.empty() ? std::to_string(mi) : gm.name) + "_" + std::to_string(pi);
            uint32_t gpuMeshIdx = accelMgr.CreateMesh(primName, optVerts, optIndices, true);

            uint32_t matIdx = (prim.material >= 0 && prim.material < static_cast<int>(matMap.size()))
                ? matMap[prim.material] : matMap[0];

            uint32_t flags = INST_FLAG_CAST_SHADOW;
            if (prim.material >= 0 && prim.material < static_cast<int>(gltf.materials.size())) {
                if (gltf.materials[prim.material].doubleSided) flags |= INST_FLAG_DOUBLE_SIDED;
                if (gltf.materials[prim.material].alphaMode == "MASK") flags |= INST_FLAG_ALPHA_MASK;
                if (gltf.materials[prim.material].alphaMode == "BLEND") flags |= INST_FLAG_GLASS;
            }

            gltfMeshes[mi].refs.push_back({gpuMeshIdx, matIdx, flags});
            outModel.totalTriangles += optIndices.size() / 3;
        }
    }

    // Preserve full node hierarchy (HULL, TURRET, MANTLET, BARREL, MUZZLE_*, WHEEL_*, TRACK_*)
    outModel.nodes.resize(gltf.nodes.size());
    for (size_t ni = 0; ni < gltf.nodes.size(); ++ni) {
        const auto& gn = gltf.nodes[ni];
        auto& n = outModel.nodes[ni];
        n.name = gn.name.empty() ? ("Node_" + std::to_string(ni)) : gn.name;
        if (gn.matrix.size() == 16) {
            n.hasMatrix = true;
            float m16[16];
            for (int k = 0; k < 16; ++k) m16[k] = static_cast<float>(gn.matrix[k]);
            n.localMatrix = glm::make_mat4(m16);
        } else {
            if (gn.translation.size() == 3)
                n.translation = glm::vec3(gn.translation[0], gn.translation[1], gn.translation[2]);
            if (gn.rotation.size() == 4)
                n.rotation = glm::quat(static_cast<float>(gn.rotation[3]),
                                       static_cast<float>(gn.rotation[0]),
                                       static_cast<float>(gn.rotation[1]),
                                       static_cast<float>(gn.rotation[2]));
            if (gn.scale.size() == 3)
                n.scale = glm::vec3(gn.scale[0], gn.scale[1], gn.scale[2]);
        }
        if (gn.mesh >= 0 && gn.mesh < static_cast<int>(gltfMeshes.size())) {
            n.primitives = gltfMeshes[gn.mesh].refs;
        }
        for (int child : gn.children) {
            if (child >= 0 && child < static_cast<int>(outModel.nodes.size())) {
                outModel.nodes[child].parentIndex = static_cast<int>(ni);
            }
        }
    }

    // Compute true node-hierarchy-transformed world bounds (critical for grounding minY=0 accurately!)
    std::vector<glm::mat4> nodeWorld(outModel.nodes.size(), glm::mat4(1.0f));
    std::vector<bool> nodeEval(outModel.nodes.size(), false);
    auto evalWorld = [&](auto&& self, size_t ni) -> glm::mat4 {
        if (nodeEval[ni]) return nodeWorld[ni];
        const auto& n = outModel.nodes[ni];
        glm::mat4 loc = n.hasMatrix ? n.localMatrix
            : (glm::translate(glm::mat4(1.0f), n.translation) * glm::toMat4(n.rotation) * glm::scale(glm::mat4(1.0f), n.scale));
        glm::mat4 pM = (n.parentIndex >= 0 && n.parentIndex < static_cast<int>(outModel.nodes.size()))
            ? self(self, static_cast<size_t>(n.parentIndex)) : glm::mat4(1.0f);
        nodeWorld[ni] = pM * loc;
        nodeEval[ni] = true;
        return nodeWorld[ni];
    };
    for (size_t ni = 0; ni < gltf.nodes.size(); ++ni) {
        int mi = gltf.nodes[ni].mesh;
        if (mi < 0 || mi >= static_cast<int>(gltfMeshes.size())) continue;
        const auto& mp = gltfMeshes[mi];
        if (mp.bMin.x > mp.bMax.x) continue;
        glm::mat4 W = evalWorld(evalWorld, ni);
        for (int cx = 0; cx < 2; ++cx)
            for (int cy = 0; cy < 2; ++cy)
                for (int cz = 0; cz < 2; ++cz) {
                    glm::vec3 corner(cx ? mp.bMax.x : mp.bMin.x,
                                     cy ? mp.bMax.y : mp.bMin.y,
                                     cz ? mp.bMax.z : mp.bMin.z);
                    glm::vec3 wp = glm::vec3(W * glm::vec4(corner, 1.0f));
                    outModel.boundsMin = glm::min(outModel.boundsMin, wp);
                    outModel.boundsMax = glm::max(outModel.boundsMax, wp);
                }
    }
    if (outModel.boundsMin.x > outModel.boundsMax.x) {
        outModel.boundsMin = glm::vec3(0.0f);
        outModel.boundsMax = glm::vec3(1.0f);
    }

    RA2R_INFO("Loaded GLB/GLTF '%s': %zu nodes, %llu triangles (compacted BLASes built)",
              path.c_str(), outModel.nodes.size(), static_cast<unsigned long long>(outModel.totalTriangles));
    return true;
}

} // namespace ra2r
