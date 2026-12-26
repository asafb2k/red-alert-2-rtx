# Legal Notice & Third-Party Attributions

## Clean-Room Fan Project Notice

**Red Alert 2: RTX** is an unofficial, non-commercial, open-source remake project built from scratch as an independent technical and artistic homage to *Command & Conquer: Red Alert 2 (2000)*.

- *Command & Conquer*, *Red Alert*, and *Red Alert 2* are registered trademarks of Electronic Arts Inc.
- This project is **not** affiliated with, endorsed by, sponsored by, or approved by Electronic Arts Inc.
- **Zero copyrighted EA / Westwood assets are distributed in this repository.** No `.mix`, `.vxl`, `.hva`, `.shp`, `.pal`, `.aud`, `.bag`, `.bik`, `.exe`, or original `.ini` files are included or accepted in contributions.
- All engine code, shaders, procedural modeling scripts, documentation, and preview renders in this repository are original works or permissively licensed third-party open-source dependencies listed below.

## Third-Party Open-Source Dependencies

The native C++20 / Vulkan 1.3 engine (`engine/`) fetches the following open-source libraries at build time via CMake `FetchContent`:

| Library | License | Purpose |
| --- | --- | --- |
| [GLFW](https://github.com/glfw/glfw) | zlib/libpng | Cross-platform windowing & input |
| [Volk](https://github.com/zeux/volk) | MIT | Vulkan meta-loader |
| [VulkanMemoryAllocator (VMA)](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | MIT | GPU memory allocation |
| [GLM](https://github.com/g-truc/glm) | MIT | 3D mathematics |
| [tinygltf](https://github.com/syoyo/tinygltf) | MIT | glTF 2.0 / GLB asset loading |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | MIT | Vertex cache & index optimization |
| [nlohmann/json](https://github.com/nlohmann/json) | MIT | Scene & rules JSON parsing |
| [miniaudio](https://github.com/mackron/miniaudio) | MIT-0 / Public Domain | Cross-platform audio playback |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT | Developer & HUD overlay UI |

## Open-Licensed Art & Typography Resources

External PBR surface studies and stencil fonts referenced by the local asset pipeline strictly use open licenses:
- Surface material references: **CC0 1.0 Public Domain** (Poly Haven, ambientCG)
- Stencil typography: **Apache License 2.0** (Roboto) and **SIL Open Font License 1.1** (Karla, Barlow, JetBrains Mono)
