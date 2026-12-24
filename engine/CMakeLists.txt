cmake_minimum_required(VERSION 3.24)
project(ra2r LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Keep all FetchContent caches on D:\RA2-Graphics\cache\fetchcontent (never on C:!)
if(NOT DEFINED FETCHCONTENT_BASE_DIR)
    if(EXISTS "D:/RA2-Graphics")
        set(FETCHCONTENT_BASE_DIR "D:/RA2-Graphics/cache/fetchcontent" CACHE PATH "FetchContent cache directory" FORCE)
    endif()
endif()

include(FetchContent)

# Locate Vulkan SDK (prefer D:\VulkanSDK\1.4.370.0)
if(NOT DEFINED ENV{VULKAN_SDK} AND EXISTS "D:/VulkanSDK/1.4.370.0")
    set(ENV{VULKAN_SDK} "D:/VulkanSDK/1.4.370.0")
endif()
if(EXISTS "D:/VulkanSDK/1.4.370.0")
    set(VULKAN_SDK_DIR "D:/VulkanSDK/1.4.370.0" CACHE PATH "Vulkan SDK root")
else()
    set(VULKAN_SDK_DIR "$ENV{VULKAN_SDK}" CACHE PATH "Vulkan SDK root")
endif()

find_package(Vulkan REQUIRED)
find_program(GLSLC_EXECUTABLE
    NAMES glslc
    HINTS "${VULKAN_SDK_DIR}/Bin" "$ENV{VULKAN_SDK}/Bin"
    REQUIRED
)
message(STATUS "Vulkan Include: ${Vulkan_INCLUDE_DIRS}")
message(STATUS "Vulkan glslc:   ${GLSLC_EXECUTABLE}")

# Optional KTX-Software for native KTX2 texture loading
set(RA2R_HAS_KTX OFF)
set(KTX_ROOT "D:/RA2-Graphics/tools/KTX-Software")
if(EXISTS "${KTX_ROOT}/include/ktx.h" AND EXISTS "${KTX_ROOT}/lib/ktx.lib")
    set(RA2R_HAS_KTX ON)
    message(STATUS "Found KTX-Software at ${KTX_ROOT}")
endif()

# ------------------------------------------------------------------------------
# Lightweight, fast-building C++ dependencies (FetchContent cached on D:)
# ------------------------------------------------------------------------------
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE
)

set(VOLK_STATIC_DEFINES VK_USE_PLATFORM_WIN32_KHR CACHE STRING "" FORCE)
FetchContent_Declare(
    volk
    GIT_REPOSITORY https://github.com/zeux/volk.git
    GIT_TAG vulkan-sdk-1.4.370.0
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    vma
    GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
    GIT_TAG v3.3.0
    GIT_SHALLOW TRUE
)

set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
    GIT_SHALLOW TRUE
)

set(TINYGLTF_BUILD_LOADER_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_HEADER_ONLY ON CACHE BOOL "" FORCE)
set(TINYGLTF_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    tinygltf
    GIT_REPOSITORY https://github.com/syoyo/tinygltf.git
    GIT_TAG v2.9.5
    GIT_SHALLOW TRUE
)

set(MESHOPT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_GLTFPACK OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    meshoptimizer
    GIT_REPOSITORY https://github.com/zeux/meshoptimizer.git
    GIT_TAG v0.22
    GIT_SHALLOW TRUE
)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG 0.11.25
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(glfw volk vma glm tinygltf meshoptimizer nlohmann_json)
FetchContent_GetProperties(miniaudio)
if(NOT miniaudio_POPULATED)
    FetchContent_Populate(miniaudio)
endif()
FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
    FetchContent_Populate(imgui)
endif()

# ------------------------------------------------------------------------------
# Shader Compilation (GLSL 4.60 + VK_KHR_ray_query + SPIR-V 1.6)
# ------------------------------------------------------------------------------
set(SHADER_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(SHADER_OUT_DIR "${CMAKE_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${SHADER_OUT_DIR}")

set(SHADER_FILES
    gbuffer.vert
    gbuffer.frag
    water.vert
    water.frag
    rt_lighting.comp
    denoise_temporal.comp
    denoise_atrous.comp
    vfx.vert
    vfx.frag
    bloom_downsample.comp
    bloom_upsample.comp
    composite.comp
)

set(SHADER_SPV_OUTPUTS "")
foreach(SHADER_FILE ${SHADER_FILES})
    set(SRC_PATH "${SHADER_SRC_DIR}/${SHADER_FILE}")
    set(OUT_PATH "${SHADER_OUT_DIR}/${SHADER_FILE}.spv")
    add_custom_command(
        OUTPUT "${OUT_PATH}"
        COMMAND "${GLSLC_EXECUTABLE}"
            --target-env=vulkan1.3
            --target-spv=spv1.6
            -I "${SHADER_SRC_DIR}"
            -O
            "${SRC_PATH}"
            -o "${OUT_PATH}"
        DEPENDS "${SRC_PATH}" "${SHADER_SRC_DIR}/common.glsl"
        COMMENT "Compiling Vulkan 1.3 SPIR-V shader: ${SHADER_FILE}"
        VERBATIM
    )
    list(APPEND SHADER_SPV_OUTPUTS "${OUT_PATH}")
endforeach()

add_custom_target(ra2r_shaders ALL DEPENDS ${SHADER_SPV_OUTPUTS})

# ------------------------------------------------------------------------------
# Main Native C++20 / Vulkan 1.3 Hardware RT Engine Executable: ra2r.exe
# ------------------------------------------------------------------------------
add_executable(ra2r
    src/main.cpp
    src/audio/AudioEngine.cpp
    src/render/VulkanContext.cpp
    src/render/AccelStruct.cpp
    src/render/TextureManager.cpp
    src/render/PipelineUtils.cpp
    src/render/Renderer.cpp
    src/scene/AssetLoader.cpp
    src/scene/AssetRegistry.cpp
    src/scene/ProceduralAssets.cpp
    src/scene/Scene.cpp
    src/sim/RulesLoader.cpp
    src/sim/Pathfinding.cpp
    src/sim/Simulation.cpp
    src/sim/SkirmishAI.cpp
    src/ui/HudOverlay.cpp
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp"
)

add_dependencies(ra2r ra2r_shaders)

target_include_directories(ra2r PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${Vulkan_INCLUDE_DIRS}"
    "${tinygltf_SOURCE_DIR}"
    "${miniaudio_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
)

target_compile_definitions(ra2r PRIVATE
    VK_NO_PROTOTYPES
    VK_USE_PLATFORM_WIN32_KHR
    IMGUI_IMPL_VULKAN_USE_VOLK
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    GLM_FORCE_RADIANS
    GLM_FORCE_DEPTH_ZERO_TO_ONE
    GLM_ENABLE_EXPERIMENTAL
    TINYGLTF_NO_INCLUDE_JSON
    RA2R_SHADER_DIR="${SHADER_OUT_DIR}"
    RA2R_SCENE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenes"
)

target_link_libraries(ra2r PRIVATE
    glfw
    volk::volk
    GPUOpen::VulkanMemoryAllocator
    glm::glm
    meshoptimizer
    nlohmann_json::nlohmann_json
)

if(RA2R_HAS_KTX)
    target_include_directories(ra2r PRIVATE "${KTX_ROOT}/include")
    target_link_libraries(ra2r PRIVATE "${KTX_ROOT}/lib/ktx.lib")
    target_compile_definitions(ra2r PRIVATE RA2R_HAS_KTX=1)
    add_custom_command(TARGET ra2r POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${KTX_ROOT}/bin/ktx.dll"
            "$<TARGET_FILE_DIR:ra2r>/ktx.dll"
    )
endif()

if(MSVC)
    target_compile_options(ra2r PRIVATE /W3 /MP /bigobj /wd4244 /wd4267 /wd4996)
endif()

# Copy default scenes next to executable for convenience
add_custom_command(TARGET ra2r POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/scenes"
        "$<TARGET_FILE_DIR:ra2r>/scenes"
)
