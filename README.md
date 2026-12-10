# Null Engine

Null is a physically based real-time rendering engine, built on Vulkan 1.4 and C++20.

<p align="center">
  <a href="https://github.com/nadernour/null/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/nadernour/null/ci.yml?branch=main&label=CI&logo=github&style=flat-square" alt="CI Status"></a>
  <a href="https://en.cppreference.com/w/cpp/20"><img src="https://img.shields.io/badge/C%2B%2B-20-blue.svg?logo=cplusplus&logoColor=white&style=flat-square" alt="C++ Standard"></a>
  <a href="https://www.vulkan.org/"><img src="https://img.shields.io/badge/Vulkan-1.4-red.svg?logo=vulkan&logoColor=white&style=flat-square" alt="Vulkan Version"></a>
  <a href="https://shader-slang.com/"><img src="https://img.shields.io/badge/Shader%20Language-Slang-orange?style=flat-square" alt="Slang Shaders"></a>
  <a href="https://ninja-build.org/"><img src="https://img.shields.io/badge/Build%20System-Ninja-yellow?style=flat-square" alt="Ninja Generator"></a>
  <a href="CMakePresets.json"><img src="https://img.shields.io/badge/CMake-Presets-green?logo=cmake&style=flat-square" alt="CMake Presets"></a>
  <img src="https://img.shields.io/badge/Platform-Windows%20%7C%20Linux-lightgrey?style=flat-square" alt="Platforms">
</p>

---

## ✅ What Works Today

- **Rendering**: Vulkan 1.3 / 1.4 with dynamic rendering and synchronization2. The scene renders into its own HDR target, which a tonemapper (Khronos PBR Neutral) writes to the window, with the UI drawn on top. Edges are smoothed with 4x MSAA, resolved with luminance weights so edges against bright light stay smooth too, and alpha-masked cutouts with alpha to coverage. The vertex shader fetches vertices and per-draw data through GPU pointers, and draws go out as multi-draw indirect. Materials are GPU data: one buffer of glTF metal-roughness materials, indexed per instance, whose base color, metallic-roughness, normal, occlusion, and emissive textures each keep their own sampler settings; debug views show each channel as the Khronos glTF Sample Viewer does. Normal maps use the file's tangents or MikkTSpace's, and materials can be alpha masked, alpha blended (drawn after the opaque ones, back to front), and double-sided. Surfaces are shaded with the glTF metal-roughness BRDF (GGX, Smith, Schlick) under directional, point, and spot lights in lux and candela, plus a sky / ground ambient that metals reflect, and the camera's aperture, shutter speed, and ISO set the exposure. An HDR environment map, baked into a cube at load, is drawn as the sky. A directional light casts cascaded shadows: four cascades in one atlas, snapped to whole texels so they don't shimmer as the camera moves, and filtered with 3 × 3 PCF; casters however far toward the light still cast (depth clamp), masked surfaces cast their cutouts, and blended ones cast none. All textures live in one bindless array with full mip chains (built on the CPU with an sRGB-correct box filter), every buffer and image comes from VMA, depth is reverse-Z, and every Vulkan object is named for RenderDoc and validation messages.
- **Assets**: glTF / GLB models, whose node trees become reusable prefabs with their materials and textures, and PNG / JPEG textures.
- **Scene & Input**: An ECS with parent / child transforms, perspective and orthographic cameras, lights, and a free-fly camera controller (WASD + QE, right-click to look) on typed keyboard and mouse input.
- **Tools**: A Dear ImGui overlay with frame stats, camera and exposure settings, lighting and shadow controls, debug views, and a simulation time scale (0-3x); it blocks 3D input while in use, and `H` toggles it. A logger with colored console output keeps one log file per run (the last 10).
- **Build & CI**: No Vulkan SDK needed: Vulkan headers, volk, and VMA are vendored, and CMake downloads the Slang compiler. Every push and pull request builds all three presets on Linux (GCC 14, Debian 13) and Windows (MSVC), and runs the tests on Linux on lavapipe (Mesa's software Vulkan) under Xvfb.

---

## 📌 Roadmap & Task Board

The sections below group work by area; their order is not fixed.

### Rendering
The steps are in order, each building on the one before; they bring physically based rendering to glTF materials. [rendering_plan.md](rendering_plan.md) has the decisions and the remaining steps' tasks.
- [x] **HDR Scene Target & Frame Orchestration**: The scene renders into its own HDR color and depth images instead of the swapchain, a tonemapper (Khronos PBR Neutral) writes the result to the window, and the UI draws on top in its own step afterwards. One place runs the whole frame: scene, tonemap, UI.
- [x] **Materials & glTF Textures**: Materials become GPU data, a material buffer indexed per instance, with the glTF metal-roughness fields (base color, metallic, roughness, normal, occlusion, and emissive, each with an optional texture). glTF materials and textures are imported instead of one shared default.
- [x] **Tangents, Normal Maps & Alpha**: Tangents from glTF or generated with MikkTSpace, normal mapping, alpha mask and blend, and double-sided materials.
- [x] **Lights, Exposure & PBR Shading**: Lights become ECS components (directional, point, and spot, in lux and candela) and replace the light fixed in the shader. The glTF metal-roughness BRDF (GGX, Smith, Schlick), camera exposure from aperture, shutter speed, and ISO, and a sky / ground ambient that metals reflect.
- [x] **Shadows**: The scene's draws are gathered once per frame and recorded per view, then cascaded shadow maps for the directional light; spot and point light shadows later.
- [x] **Environment BRDF Table**: The ambient's specular term reads a lookup table built at startup instead of a curve fit and adds back the light rough surfaces bounce between their microfacets, so rough metal reflects at the right brightness; the ambient's diffuse takes only what the specular leaves. Image-Based Lighting reuses all of it.
- [x] **Anti-Aliasing (MSAA)**: The scene draws with 4 samples per pixel (a setting), and a resolve pass averages them into the HDR target before the tonemap, weighting each by its brightness so a bright sample doesn't outweigh the rest. Masked materials turn their alpha into how many samples they cover (alpha to coverage), so cutout edges are smooth too.
- [ ] **Image-Based Lighting**: HDR environment maps light and reflect the scene (prefiltered specular, spherical-harmonics diffuse) and are drawn as the sky.

### Views & Ray Tracing
- [ ] **Render Views & Offscreen Targets**: Several cameras rendering offscreen at once, each into its own HDR scene target, headless mode (so CI's tests no longer need Xvfb), GPU → CPU readback, and an ImGui viewport panel.
- [ ] **Ray Tracing**: Acceleration structures for the scene's meshes, built and kept up to date as the scene changes, so shaders can trace rays with ray queries on GPUs that support them.
- [ ] **Ray-Traced Shadows**: Ray queries against Ray Tracing's acceleration structures shadow every light, with no shadow maps and no shadow pass per view. Cascaded shadow maps stay as the fallback for GPUs without ray tracing; the mode is chosen per run and logged, since the two render different images.

### Tools
- [ ] **Debug Draw**: Lines, coordinate frames, trajectories, and point clouds.
- [ ] **Picking & Gizmos**: Select entities and move them in the viewport.
- [ ] **Primitive Meshes**: Cylinder, sphere, and capsule next to the existing box.
- [ ] **In-App Log Panel**: Recent log lines in an ImGui window, filtered by level at runtime, for runs without a terminal.

### Engine & Performance
- [ ] **Windows Tests in CI**: Run the tests on Windows too, on Mesa's Windows build of lavapipe.
- [ ] **GPU Timeline & Deferred Destruction**: Free GPU resources only once the GPU is done with them, and stop uploads from stalling (one timeline semaphore on `Device` plus a deletion queue).
- [ ] **Reusable Geometry Pools**: Vertex and index pools that free and reuse space (VMA virtual blocks) and grow on demand, so meshes can be unloaded and large ones fit.
- [ ] **Resource Handles**: Meshes and materials (now `std::shared_ptr`) and textures (now bare bindless indices) are referred to by generational handles (like `Entity`), owned by whatever loaded them (a prefab, a world) and freed through the deferred-destruction queue, so components stay plain data. Lands with GPU Timeline & Deferred Destruction and Reusable Geometry Pools.
- [ ] **Scene Extraction**: Copy cameras and draw lists out of the ECS before rendering, so the renderer stops reading components directly and the scene can update at a different rate than it renders.
- [ ] **Core Library**: The engine as a library, with separate apps on top (viewer, headless runner, tests).
- [ ] **Compute Frustum & Occlusion Culling**: Cull on the GPU and build draw commands in compute shaders (Hi-Z depth pyramid from a compute downsampler, with per-mip views and barriers).
- [ ] **Texture Streaming**: Compressed (KTX) textures loaded in the background (staging ring buffer, reusable bindless slots).
- [ ] **GPU Profiling**: GPU timings per render pass, recorded where `Renderer` opens and closes each pass, which also get their RenderDoc labels there.
- [ ] **Push Descriptors for Utility Passes**: Simple post-processing and compute passes without descriptor pools.

---

## 📐 Engine Conventions

### Space & Time
* **Axes**: Right-handed, `+X` forward, `+Y` left, `+Z` up.
* **Rotations**: Roll (X), pitch (Y), yaw (Z), applied as `Rz * Ry * Rx`. Positive yaw turns left; positive pitch tips down.
* **Camera Space**: `+X` right, `+Y` down, `+Z` forward, matching Vulkan NDC.
* **Depth**: Reverse-Z, with the near plane at 1 and the far plane at 0, for precision at a distance.
* **Units**: Meters, seconds, and radians.
* **Time**: int64 nanoseconds (`Time::getTime`), turned into seconds only when read, so long runs don't drift.

### Code
* **Types**: A `class` has private state and `m`-prefixed members; a `struct` is plain public data with camelCase fields.
* **Parameters**: Prefixed `i` (in), `o` (out), or `io` (both), lambdas included.
* **Errors**: Asserts catch engine bugs only. Bad input (a glTF file, mesh, or texture Null can't use or fit) is rejected with a logged reason in every build; a texture the importer can't honor is replaced by white, with a warning. A failed Vulkan call logs what failed and aborts, Shipping included.
* **Third-Party Code**: Vendored in `third_party/`, with each library's source and version recorded.

---

## 🛠️ Building & Testing

### Requirements
* **OS**: Linux or Windows 10 / 11.
* **Compiler**: C++20 with `<format>` and time zones: GCC 14+ or MSVC 2022.
* **Build Tools**: CMake 3.24+ and Ninja.
* **Shader Compiler**: Nothing to install: the first configure downloads Slang into `tools/downloads/`, which every build folder shares.
* **Content Downloads**: The first configure also downloads the glTF test models into `content/downloads/`. To change one, edit its folder, run `cmake -P tools/upload.cmake content/downloads/<name>`, and put the SHA-256 it prints in its `ne_download` line in `tools/content.cmake`. Upload before switching commits: configure replaces the folder whenever that line's hash differs from the one it extracted.
* **Validation Layers** (optional, Debug builds): From the Vulkan SDK or a distro package such as `vulkan-validationlayers`; without them, Debug builds run unvalidated.
* **GPU**: A Vulkan 1.3 driver and loader (`libvulkan1` on Debian / Ubuntu) with dynamic rendering, synchronization2, buffer device address, descriptor indexing, multi-draw indirect, anisotropic filtering, and depth clamp. Mesa's lavapipe (software Vulkan) works too.

### Linux
```bash
# Configure preset (debug | development | shipping) - first time only
cmake --preset=debug

# Build & Run Unit Tests (Single Command)
cmake --build --preset debug && ./build/debug/bin/null_engine --run-tests
```

### Windows (PowerShell)
```powershell
# Build & Run Unit Tests (Single Command)
.\build.ps1 -Preset debug; .\build\debug\bin\null_engine.exe --run-tests
```

> **Packaged Builds**: Configure with `-DNE_PACKAGED_BUILD=ON` to copy assets alongside the output binary.

> **Verbose Logging**: Every allocation and subsystem step is always written to the run's log file (`logs/` next to the executable). Pass `--verbose` (or `-v`) to also show them on the console; it is set at startup for the whole run.
