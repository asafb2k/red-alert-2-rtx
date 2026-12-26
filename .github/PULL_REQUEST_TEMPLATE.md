## Summary
<!-- Describe what this PR changes and why. Link any related Issue (e.g. Closes #12). -->

## Area of Contribution
- [ ] Engine / Vulkan 1.3 Hardware RT Rendering (`engine/src/render/`, `engine/shaders/`)
- [ ] Gameplay / RTS Simulation / AI / UI / Audio (`engine/src/sim/`, `engine/src/ui/`, `engine/src/audio/`)
- [ ] Cross-Platform Build / CI (`engine/CMakeLists.txt`, `.github/`)
- [ ] 3D Asset Scripts / Kits / QA Tools (`tools/`, `bible/`, `production/`)
- [ ] Documentation / Maps / Other

## Verification
<!-- Paste build/test commands run, Vulkan --validate results, GPU & FPS metrics, or QA outputs. -->
- [ ] Built cleanly (`Release` x64) or verified Python scripts locally
- [ ] Verified `0` Vulkan validation errors (`ra2r.exe --validate`) *(if touching engine/shaders)*
- [ ] Attached screenshots/captures if visual changes were made *(honestly labeled: In-Engine Real-Time Vulkan RT vs. Offline Cycles render)*

## Clean-Room IP & Repo Hygiene Attestation (Required)
- [ ] I confirm this PR contains **ZERO** EA / Westwood / Steam original game files (`.mix`, `.vxl`, `.shp`, `.pal`, `.ini`, `.aud`, `.bik`, sprites, or extracted data).
- [ ] All code, shaders, scripts, textures, and fonts are my original work or verified CC0 / MIT / Apache-2.0 / BSD / SIL OFL with explicit provenance.
- [ ] No heavy binary files (`.blend`, `.glb`, `.mp4`, `.wav`, 4K raw bakes) are committed to Git.

---
> **Maintainer Review Notice:** All Pull Requests are reviewed and approved exclusively by **@asafb2k**. Your PR will automatically trigger a maintainer notification — thank you for contributing!
