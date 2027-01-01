# Source Engine
[![GitHub Actions Status](https://github.com/nillerusr/source-engine/actions/workflows/build.yml/badge.svg)](https://github.com/nillerusr/source-engine/actions/workflows/build.yml) [![GitHub Actions Status](https://github.com/nillerusr/source-engine/actions/workflows/tests.yml/badge.svg)](https://github.com/nillerusr/source-engine/actions/workflows/tests.yml)
 Discord: [![Discord Server](https://img.shields.io/discord/672055862608658432.svg)](https://discord.gg/hZRB7WMgGw)
 

Information from [wikipedia](https://wikipedia.org/wiki/Source_(game_engine)):

Source is a 3D game engine developed by Valve.
It debuted as the successor to GoldSrc with Half-Life: Source in June 2004,
followed by Counter-Strike: Source and Half-Life 2 later that year.
Source does not have a concise version numbering scheme; instead, it was released in incremental versions

Source code is based on TF2 2018 leak. Don't use it for commercial purposes.

This project is using waf buildsystem. If you have waf-related questions look https://waf.io/book

# Features:
- Android, OSX, FreeBSD, Windows, Linux( glibc, musl ) support
- Arm support( except windows )
- 64bit support
- Modern toolchains support
- Fixed many undefined behaviours
- Touch support( even on windows/linux/osx )
- VTF 7.5 support
- PBR support
- bsp v19-v21 support( bsp v21 support is partial, portal 2 and csgo maps works fine )
- mdl v46-49 support
- Removed useless/unnecessary dependencies
- Achivement system working without steam
- Fixed many bugs
- Serverbrowser works without steam

# Current tasks
- Rewrite materialsystem for OpenGL render
- dxvk 3.1.1 (native) support
- Elbrus port
- Bink audio support( for video_bink )

# How to Build?
- [Building instructions(EN)](https://github.com/nillerusr/source-engine/wiki/Source-Engine-(EN))
- [Building instructions(RU)](https://github.com/nillerusr/source-engine/wiki/Source-Engine-(RU))

# Support me
BTC: `bc1qnjq92jj9uqjtafcx2zvnwd48q89hgtd6w8a6na`

ETH: `0x5d0D561146Ed758D266E59B56e85Af0b03ABAF46`

XMR: `48iXvX61MU24m5VGc77rXQYKmoww3dZh6hn7mEwDaLVTfGhyBKq2teoPpeBq6xvqj4itsGh6EzNTzBty6ZDDevApCFNpsJ`


Some commands and features have been added.

---

# Android ARM64 DXVK & Modern Graphics Fork Highlights

This fork adds native **Android ARM64 CMake** support (`./build_cmake.sh`) with **DXVK-Native (Vulkan D3D9)**, **SDL3**, **VPhysics-Box3D**, **Lua plugins**, and a complete modern SM3.0 graphics & mobile UX stack configurable in-game via **Options → Video → Enhancements (`画质增强...`)**:

### Graphics Enhancements
- **2-Cascade Real-Time Sun Shadows (`r_sunshadow_enable`, `r_sunshadow_cascades`)**: Parses map `light_environment` automatically, adapts brightness/tint for day/dusk/night maps, fades smoothly indoors, and uses complementary procedural disc/ring cookies for high-detail near + wide far coverage (4 depth shadow slots).
- **SM3.0 PBR + Auto-PBR (`mat_autopbr_enable`, `mat_autopbr_gen_normals`, `mat_autopbr_parallax`)**: Embedded SM3.0 PBR shaders with automatic surface-classified MRAO, procedural Sobel normal maps, and optional Parallax Occlusion Mapping (POM) for stock Half-Life 2 materials.
- **3-Pass Custom SM3.0 PostFX Pipeline (`r_postfx_modern`)**: Compiled natively via `vkd3d-compiler` and embedded as Valve VCS v6 bytecode, backed by `D3DFMT_A8R8G8B8` real linear scene depth:
  - **Pass 0 — Screen-Space Reflections (`r_postfx_ssr`)**: Depth-reconstructed bilateral normals + world-up floor/wet-surface detection + jittered raymarch.
  - **Pass 1 — SSAO + Atmospheric Scattering + Sun Shafts + ACES (`r_postfx_ssao`, `r_postfx_atmo`, `r_postfx_godrays`, `r_postfx_aces`)**: Symmetric-pair horizon SSAO, Rayleigh/Mie aerial perspective, sun-linked god rays, and ACES Filmic tonemapping.
  - **Pass 2 — FXAA 3.11 + CAS + Modern Threshold HDR Bloom (`r_postfx_fxaa`, `r_postfx_cas`, `r_postfx_bloom`)**: Edge anti-aliasing, Contrast-Adaptive Sharpening, and soft-knee bright-pass bloom.
- **Dynamic Lights & Soft Shadows (`r_dlight_enhance`)**: Weapon-colored muzzle flash point lights, enhanced explosion/Combine ball/fire dynamic lights, and softened PCF flashlight/sun shadow filtering.

### Mobile UX & Tools
- **One-Click Graphics Presets**: `Off` / `Low` / `Balanced` / `Ultra` inside **Options → Video → Enhancements**.
- **Performance HUD (`cl_perf_hud 1`)**: Live color-coded FPS, frame time (`ms`), and active graphics pipeline tags (`CSM2 PBR SSAO SSR ATMO BLOOM FXAA`).
- **Android Gyroscope Aim Assist (`gyro_enable 1`, `gyro_sensitivity`)**: Native SDL3 gyroscope support with deadzone and axis inversion options.
- **Incremental Android ARM64 Build**:
  ```bash
  ./build_cmake.sh
  # Or targeted fast rebuild:
  TARGETS="shaderapidx9 client GameUI" bash build_cmake.sh
  ```
