# RA2R — Native C++20 / Vulkan 1.3 Hardware Ray-Tracing Engine

Native Vulkan 1.3 + `VK_KHR_ray_query` + `VK_KHR_acceleration_structure` engine (`ra2r.exe`) for the **Red Alert 2 2026 AAA 4K Remake**.

## Architecture

- **Vulkan 1.3 + Hardware RT (`src/render/VulkanContext.cpp`, `AccelStruct.cpp`)**
  - Enables `VK_KHR_acceleration_structure`, `VK_KHR_deferred_host_operations`, `VK_KHR_ray_query`, `VK_KHR_spirv_1_4`, `VK_KHR_shader_float_controls`, Buffer Device Address, Bindless Descriptor Indexing (up to 4096 textures), Dynamic Rendering, and Synchronization2.
  - Builds **compacted hardware BLAS** per triangle mesh (`VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR`) and rebuilds the **hardware TLAS** every frame from live articulated node transforms (`HULL`, `TURRET`, `BARREL`, etc.).
- **High-Poly Asset & 4K PBR Texture Loader (`src/scene/AssetLoader.cpp`, `TextureManager.cpp`)**
  - Loads `.glb`/`.gltf` models (100k–500k+ triangles) optimized via `meshoptimizer`.
  - Preserves node hierarchy and loads companion 4K PBR texture sets (`_alb`, `_nrm`, `_orm`, `_ems`, `_hcm`) in `.ktx2`, `.dds`, or `.png`.
- **4-Pass 4K Deferred + Hardware RT Pipeline (`src/render/Renderer.cpp`, `shaders/`)**
  1. **G-Buffer + Water + 3D VFX Raster**: Albedo (+ hue-safe `_hcm` team color), World Normal, ORM, Emissive HDR, Motion Vectors, Depth, Water Wave Normals, and depth-tested 3D VFX (Tesla lightning arcs, Prism beams, volumetric fire/smoke).
  2. **Hardware RT Lighting (`rt_lighting.comp`)**: Real `rayQueryEXT` soft sun shadows, RTAO, GGX rough-aware specular reflections (bindless vertex/index/material hit shading), 1-bounce RTGI, shadowed dynamic emissive lights, and Fresnel RT water reflections + depth refraction + shoreline foam.
  3. **Temporal Accumulation + 3× Edge-Aware À-Trous Denoiser** (`denoise_temporal.comp`, `denoise_atrous.comp`).
  4. **Volumetric Sky/Atmosphere, 5-Mip Karis HDR Bloom, AgX Filmic Tonemapping, Model-Masked CAS Sharpening & `RTX OFF ◀ | ▶ RTX ON` Split-Screen Comparator** (`composite.comp`).

## Build (MSVC x64 + Ninja, all outputs on D:)

```powershell
cmd /c "`"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat`" && cmake -S D:\Coding_projects\red-alert-2-rtx\engine -B D:\RA2-Graphics\build\engine -G Ninja -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_BASE_DIR=D:/RA2-Graphics/cache/fetchcontent && cmake --build D:\RA2-Graphics\build\engine"
```

## CLI Capture & Benchmark

```powershell
D:\RA2-Graphics\build\engine\ra2r.exe --scene D:\Coding_projects\red-alert-2-rtx\engine\scenes\self_test_showcase.json --width 3840 --height 2160 --frames 32 --out D:\RA2-Graphics\build\engine\captures --benchmark --validate
```

## Interactive Controls

- `WASD`: Pan RTS camera | `Right/Middle Drag`: Orbit | `Scroll`: Zoom | `Q/E`: Rotate yaw
- `R`: Toggle Hardware RTX ON/OFF | `V`: Toggle `RTX OFF ◀ | ▶ RTX ON` Split-Screen Wipe (`[` / `]` to slide)
- `1–4`: Time-of-Day lighting presets (Midday, Golden Dusk, Overcast Storm, Moonlit Night)
- `Space`: Pause animation | `F12`: Save 4K PNG screenshot
