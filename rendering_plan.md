# Rendering Plan

How Null renders, and what's left to make it look right. **Decisions** is the design as built, each with its reason; **Phase 7** is the next work, in six stages; **Later** lists what good visuals still need after it, most visible first.

Git keeps what this file no longer holds: done phases' tasks (`git show 32ada07:rendering_plan.md` for Phases 1–5, `git show a7913db:rendering_plan.md` for Phase 6), and the longer notes it had before it was trimmed (`git show 0df6acb:rendering_plan.md`).

## How to Work Through It

- One stage per session and per commit, in order. Read **Decisions** and **Pitfalls** first, then the stage.
- A stage gives its goal, the constraints it must keep, how to tell it's done, and known traps, not the design. Propose the design in a few lines and get it approved before building it; after, record what was chosen and why in **Decisions**.
- A stage is done when its **Done when** list holds, and:
  1. CLAUDE.md's **Verifying** checks pass.
  2. An interactive run (`./build/debug/bin/null_engine`) survives a few window resizes and exits cleanly.
  3. Before / after screenshots of BasicApp show the stage's change and nothing else.
  4. Its **Status** says done. After a phase's last stage, its README item is ticked, the decisions it settled move to **Decisions**, what new code could trip on moves to **Pitfalls**, and its tasks are deleted.

## Decisions

### Frame
- **Ownership:** `Application` holds the `Window`, the `Renderer`, and the `Registry`. `Renderer` owns everything on the GPU: the instance, the device, `FrameManager`, `ResourceManager`, `ImGuiManager`, the classes that draw, and the render targets. *Why:* the app never has to keep two GPU objects in agreement (such as the formats pipelines and targets share), and apps built on the engine don't repeat the setup.
- **No render graph:** `Renderer` alone orders the passes (a pass is one `vkCmdBeginRendering` scope), records every barrier, opens every pass, and hands the classes that draw their per-frame resources; those classes only draw. `Image` builds its barriers from the state it tracks, and barriers recorded together go out in one `vk_utils::pipelineBarrier`. *Why:* the frame is a fixed sequence, and one pass can hold several classes' draws (the tonemap and the UI). Revisit if the frame becomes data-driven (user-defined pipelines), post passes pile up, or profiling calls for async compute.
- **No command encoder:** classes that draw record their binds, push constants (through `gpu::pushConstants`), and draws straight into the command buffer. *Why:* multi-draw indirect keeps a view to a few binds, and an encoder's record of what's bound goes stale whenever ImGui binds its own state. Revisit if recording moves onto several threads.
- **Per-frame uploads:** each frame in flight has an `UploadAllocator`: 16 MB host-visible blocks filled in order, a new one when one is full (an upload larger than a block gets its own), all reused once that frame's fence signals. *Why:* nothing has to predict a frame's upload size; a prediction that came out short would overflow in Shipping, where asserts are compiled out.
- **Formats:** scene color `R16G16B16A16_SFLOAT`, for which color attachment, blending, and sampling are mandatory. Depth `D32_SFLOAT` from `Device::findDepthFormat()`, depth-only: nothing uses stencil, and a depth-only image can be sampled through its one view. Swapchain `B8G8R8A8_UNORM`, with the tonemap shader applying the sRGB encode, which a push-constant flag skips if the surface only offers `_SRGB`. *Why UNORM:* ImGui's colors are sRGB values meant to be written as-is; an `_SRGB` swapchain encodes them twice.
- **Anti-aliasing:** MSAA, 4 samples by default (`Renderer::Config::msaaSamples`; 1 turns it off, and a count the device lacks falls back to the next lower one). The scene pass draws into a multisampled color and depth, and a resolve pass (`msaa_resolve.slang`) averages each pixel's samples into the single-sample scene color that the tonemap reads. Each sample is weighted by 1 / (1 + luminance), which equals tonemapping the samples, averaging, and undoing the tonemap (Karis 2013, "Tone mapping"); views without the tone curve average plainly. The mask pipeline turns alpha into coverage (alpha to coverage), with the alpha sharpened into a ramp one pixel wide around the cutoff; without MSAA it uses the plain alpha test, since at 1 sample the driver decides how alpha becomes coverage. *Why:* MSAA is the standard anti-aliasing for forward renderers, and each frame depends only on its own scene, unlike temporal AA. A plain average lets one bright sample outweigh the rest, so edges against bright light stay jagged. 4 samples at 1080p take 66 MB of color and 33 MB of depth per view, which is why the count is a setting. An entity-ID target can't be averaged, so it would resolve with sample zero.
- **Bindless:** one descriptor set, bound once per frame. Binding 0 holds 19 immutable samplers: one per filter × U wrap × V wrap (glTF wraps each axis separately), then the shadow sampler, which compares depths and is packed with the atlas as a texture's sampler is. Binding 1 holds every sampled image, and binding 2 holds 16 storage images, which compute shaders write: whoever records the writes registers a view per mip level and releases its slot once the GPU is done. Sampled render targets (the scene color, the multisampled scene color, the shadow atlas) take a slot each, rewritten on resize only while the device is idle. Every pipeline, graphics and compute, shares one layout: that set plus a 128-byte push-constant range for the vertex, fragment, and compute stages. *Why:* one mechanism for every texture, and the set stays bound across passes. Push descriptors would give a compute pass its output without a slot, but they'd need an extension on Vulkan 1.3 and a second set in the shared layout. `shaders/modules/bindless.slang` declares each binding once per type its slots are read as (`SamplerComparisonState`, `TextureCube`, `Texture2DMS`), and mark each overlapping declaration `[allow("parameterBindingsOverlap")]`, which Slang requires on every one of them to accept the overlap without warning 39001. A binding of its own per type would need its own slot allocator and size, for nothing the shader can't declare.
- **Shader build:** `tools/shaders.cmake` states every layout the C++ side depends on: column-major matrices, as `Mat4` stores them, and scalar layout for pointer data and push constants, as the C++ structs pack (the device enables `scalarBlockLayout`). Each shader names its language version (`#language slang 2026`). Code that several shaders share lives in Slang modules in `shaders/modules/` (`bindless`, `gpu`, `common`), which shaders import and the build doesn't compile on its own. The types both languages use are written once, in `shaders/shared/gpu_types.h`; an `#ifdef __cplusplus` at its top sets up what differs (`GPU_PUBLIC`, `GpuPtr<T>`, the math types). C++ gets it through `src/renderer/gpu_types.h`, which adds the C++-only helpers, and shaders through the `gpu` module. It also holds the bindless set's binding numbers, which `ResourceManager` passes to `BindlessManager` so that `rhi/` includes nothing from the layer above, and the functions that pack and unpack a texture with its sampler. `slangc` writes the files each shader uses to a depfile, so editing a module or `shared/gpu_types.h` rebuilds exactly the shaders that use it. *Why:* Slang's docs call `slangc`'s column-major default legacy and liable to change, don't describe the layout pointers get by default, and move `latest` to each new release; stated, they hold across compiler upgrades. Each was checked to leave the SPIR-V unchanged apart from type names. Modules are Slang's way to share code (its modules chapter): each loads once, with no include guards, and no preprocessor state crosses between files. One header for the types means a field or a `DebugView` entry can't differ between the two languages, and it needs no code generator; NVIDIA's Slang samples (`shaders/shaderio.h`) and Wicked Engine (`shaders/ShaderInterop.h`) share theirs the same way.
- **Names:** `Renderer` runs the frame, classes that draw into a pass are named for what they draw (`SceneRenderer`), and `FrameManager` owns the swapchain and the frames in flight. A draw whose shader does all the work and that owns nothing but its pipeline (the MSAA resolve, the tonemap) is a `FullscreenDraw`, with its shader and push constants. *Why:* such draws differ only in data, so engines commonly draw each one through a shared fullscreen-pass helper; an effect gets its own class once it owns resources, as bloom's mip chain would.

### Shading and units
- **Tonemap:** Khronos PBR Neutral, with no exposure inside it. *Why:* it keeps base colors faithful.
- **Exposure:** from the primary camera's aperture, shutter speed, and ISO (EV100), applied in the scene shader (pre-exposure). *Why:* real cameras expose this way, and exposing before the HDR target keeps fp16 from overflowing.
- **Units:** directional lights in lux, point and spot lights in candela, emissive and sky in nits (cd/m²). Emissive from formats that give it no unit (glTF) is multiplied by `kUnitlessEmissiveNits` (1000). *Why:* these are KHR_lights_punctual's units, and one constant tunes all unitless emissive.
- **Light direction:** a light shines along its entity's +X, the way a camera looks.
- **Ambient until IBL:** a sky / ground hemisphere, `hemisphere(dir)`, lights both the diffuse and the specular through the environment BRDF. *Why:* without a specular ambient, metals render black where only punctual lights reach them.
- **Debug views:** each channel view shows what the Khronos Sample Viewer's debug channel shows, without the tonemap curve; the Emissive view divides out `kUnitlessEmissiveNits`. *Why:* each view can be checked against the reference renderer.

### Materials and meshes
- **Materials:** a device-local buffer of `gpu::Material`, append-only, written at load; the per-instance `colorTint` covers runtime variation. *Why:* overwriting a slot that a frame in flight reads needs a barrier, and nothing edits materials at runtime yet.
- **Missing textures** read the white fallback (index 0), and a material flag turns normal mapping on. *Why:* white is neutral for every slot but normals, and it avoids a branch per texture.
- **Tangents:** glTF's `TANGENT`, or else MikkTSpace's, which the importer generates only for primitives whose material has a normal texture; the shader applies them as `mikktspace.h` prescribes. *Why:* glTF names MikkTSpace, and MikkTSpace bakers write normal maps that invert exactly this.
- **Missing normals:** the glTF importer generates flat normals and welds the corners that triangles on one flat face share. *Why:* glTF requires flat normals, and the weld keeps them from costing three vertices per triangle.
- **Alpha, sidedness, and mirroring:** one pipeline per alpha mode (opaque, mask, blend), all built up front, with the cull mode and front face as dynamic state set per batch. A transform with a negative determinant (a mirror) gets a clockwise front face, as glTF requires, and a per-instance flag flips its tangent's `w`. Draws sort opaque, then mask, then blend far to near; then single-sided before double-sided, then unmirrored before mirrored. *Why:* opaque draws fill depth first and keep early depth testing, blending happens in order, sidedness and winding don't multiply the pipelines, one mesh can draw both mirrored and not (a car's left and right doors) without a second index buffer, and nothing compiles mid-run.

### Lighting
- **Shadows:** the first shadow-casting directional light gets cascaded shadow maps: 4 cascades in one 4096² D32 atlas, snapped to whole texels, drawn with depth clamp, and read with 3 × 3 PCF. *Why:* an atlas needs no array images, and depth clamp keeps casters in front of a cascade's near plane casting.
- **Environment maps:** `EnvironmentBaker::bakeCubemap` (which `Renderer::createEnvironmentMap` calls) bakes a half-float equirectangular map into an `R16G16B16A16_SFLOAT` cube a quarter of the map's width on a side, once at load: one dispatch over the six faces in a one-time command, which writes the cube through a 2D-array view and solves the Vulkan spec's cube-face table for each texel's direction. The sky (`sky.slang`) is a fullscreen triangle at depth 0 in the scene pass, after the masked batches and before the blended ones, in the lit views only. The flat map's texture is freed once the bake is done, and its bindless slot goes to the cube. *Why:* the bakes run once at load, outside the frame, so they live in a class of their own (with the BRDF table's, and 7e's and 7f's to come) and keep `Renderer` to running the frame; they run in compute because a bake has no geometry, and compute writes every face of a mip in one dispatch, without attachments or a view per face; a face spans 90° of the map's 360°, so a quarter of the width keeps the map's detail at the horizon; and opaque and masked draws fill depth for the sky to test against, while blended ones don't write it, so a sky drawn after them would cover them.
- **Environment BRDF:** a 64 × 64 table that `EnvironmentBaker` builds on the CPU at startup (ported from a reference implementation credited in `env_brdf.cpp`, with the light loop's GGX and height-correlated Smith). The ambient follows Fdez-Agüera 2019's Listing 2: the first bounce (`FssEss`) takes the light along R, and the later bounces (`FmsEms`) and the diffuse, which gets what the specular leaves, take the light around N. The light loop keeps one bounce, as the Sample Viewer's does. *Why:* without the later bounces, white rough metal comes out up to 1.7 stops too dark, and a table built from the code can't fall out of step with it.

## Pitfalls

What done phases learned that new code can trip on. Pitfalls tied to existing code are in that code's comments.
- **Layouts:** pointer data and push constants take scalar layout and matrices column-major (**Shader build** in **Decisions**), so the structs in `shared/gpu_types.h` match as written, `float3` included. To check a layout, compile with `tools/shaders.cmake`'s flags and `-target spirv-asm`, and read the `OpMemberDecorate ... Offset` lines.
- **Shared types:** below its setup, `shared/gpu_types.h` must compile as both C++ and Slang. Write defaults as `Vec3 pos = Vec3(0.0f)`, since Slang rejects `Vec3 pos{0.0f}`, and mark each declaration `GPU_PUBLIC`. Its `static_assert`s check that the C++ math types pack as the shaders' do, which is enough for structs of those types, pointers and 32-bit scalars. Nothing catches two other cases: a `bool` is 1 byte in C++ and 4 in the shaders (use `uint32_t`), and a member after a nested struct that ends in padding, as `DrawInfo` does, sits at different offsets.
- **No null pointers in shaders:** comparing a Slang pointer with null needs `shaderInt64`, which the engine doesn't enable. Mark what's absent with a count or an index, as `lightCount` and `shadowLight` do.
- **`NonUniformResourceIndex`** on every descriptor index that can differ within one draw: one instanced draw mixes materials, and without it the result is undefined on some GPUs.
- **Shader modules:** a module starts with `#language slang 2026` and `module <name>;`, and marks what it exports `public`: since language 2025, declarations are internal by default, and in 2026 a struct's members follow the struct. Name it without underscores: `import a_b` looks for `a-b.slang`. `slangc` compiles only the entry points of the file it's given and drops a module's `[shader]` functions without a warning, so share a helper, as `fullscreenNdc()` is, and keep the entry point in the shader.
- **Fullscreen triangles:** `fullscreenNdc()`'s triangle winds clockwise in Vulkan, which pipelines treat as a back face, so a fullscreen pass sets cull mode none. It still sets a front face: Vulkan requires every dynamic state before a draw.
- **Sampling a render target:** bindless slots are written with layout `SHADER_READ_ONLY_OPTIMAL`, so transition an image to it before a pass samples it.
- **Exposure is applied once,** by `expose()` where a color pass writes the HDR target. The tonemap never applies it.
- **Culling a shadow view:** skip its near plane. Depth clamp is what lets casters in front of a cascade cast, and a near-plane test would drop them again.
- **Pipelines in the scene pass** take its sample count, which Vulkan requires to match the attachments: build them in `SceneRenderer`, which gets it, as the sky's will be. The shadow atlas stays single-sample.
- **The scene depth is multisampled,** and nothing resolves it, so no pass can sample it as it is. A pass that needs it, such as screen-space ambient occlusion, needs a depth resolve first.
- **Bindings read as several types** are all declared in `shaders/modules/bindless.slang`, which says how to read them. The overlap attribute is undocumented: if a Slang update drops it, warning 39001 comes back, and nothing else changes.

## Phase 7: Image-Based Lighting

An HDR environment map is drawn as the sky and lights the scene; without one, the hemisphere stays. Six stages: the map and the sky, the shaders and their build aligned with Slang's documentation, shared shader code for the stages after it, the bakes moved to compute shaders, then the diffuse, then the specular, in the order LearnOpenGL's IBL chapters build the IBL ones. Each of the last two replaces one of the ambient's two lookups. A stage names what must hold and what's known to go wrong; how to build it is the session's call.

### 7a: The Sky
**Status:** done

**Goal:** An HDR environment map (Radiance `.hdr`) loads and is drawn behind the scene. The lighting doesn't change yet.

**Constraints:**
- **Orientation:** the map's middle column faces +X (forward), the column a quarter of the way in from the left faces +Y, and the top row +Z: the usual equirectangular mapping for a Z-up world, so maps authored in Z-up tools face the same way here.
- **Units:** the environment's `mapIntensity` is nits per unit of the map, and the sky is exposed and clamped as `shade()` is.
- The sky covers only what opaque and masked draws leave, and glass still shows over it.
- **The bake** (anything computed once from the map at load) runs in `EnvironmentBaker`, which records its work and barriers in a one-time command. *Why:* it runs once at load, outside the frame, so it stays out of `Renderer`, which runs the frame.
- BasicApp's sky is a sunless CC0 HDRI from Poly Haven, added as the README's **Content Downloads** says.

**Done when:**
- The sky shows behind the scene without seams, with the map's middle upright and straight ahead of BasicApp's starting camera.
- Glass seen against the sky still shows over it.
- Everything else looks as it did before.
- Tests: frames render under validation with an environment map generated in the test, so it needs no asset. The orientation is checked by screenshot: until 7e, the mapping lives only in shaders.

**Pitfalls:**
- Equirectangular latitude is measured from +Z (engine up), not +Y as most sample code assumes, and longitude from +X.
- Vulkan requires linear filtering of neither `R32G32B32A32_SFLOAT` nor `R16G16B16_SFLOAT`; `R16G16B16A16_SFLOAT` (with `math::floatToHalf`) is safe.
- A cube view and a 2D view are both `SAMPLED_IMAGE` descriptors, so they can share binding 1's slots.
- Depth 0 is reverse-Z's far plane. An orthographic camera sees one direction everywhere, so a sky direction built from only the camera's position is wrong for it.
- HDRIs come in arbitrary units. Set `mapIntensity` against the directional light: a sunny sky is a few thousand nits, and BasicApp's indoor exposure suits a few hundred.

### 7b: Shader Documentation Alignment
**Status:** done

**Goal:** The shaders and `tools/shaders.cmake` rely only on what the Slang docs for the pinned compiler state, not on defaults those docs call legacy or don't describe, before 7c's modules copy their conventions. The docs ship with the compiler in `tools/downloads/slang/share/doc/slang/`. An audit against them (2026-12-11, Slang 2026.20) found the gaps under **Pitfalls**; the rest already follows them: push constants, entry-point names, `SV_VertexID` / `SV_InstanceID` (both subtract the draw's base, and every draw passes 0), `NonUniformResourceIndex`, and the 2026 language rules.

**Constraints:**
- The compiled shaders don't change: each one's `spirv-dis` output matches its earlier build, apart from type names.
- `[allow("parameterBindingsOverlap")]` stays. *Why:* the documented alternative, `__DynamicResource` with `asOpaqueDescriptor<T>()`, compiles to the same SPIR-V but appears only in an example (`user-guide/03-convenience-features.md`, "Custom Descriptor Fetch"), and the attribute fails only as a warning (**Pitfalls**).

**Done when:**
- The matrix and pointer layouts are set on the `slangc` command line, not left to its defaults.
- Each shader names its language version.
- `tools/shaders.cmake` passes no flag that is already the default, and its comments say what `slangc` does now.
- No shader warns.
- **Pitfalls**' Layouts entry describes the layouts as the flags set them.

**Pitfalls:**
- `slangc` defaults to column-major matrices "for legacy reasons", and the default "may change in the future" (`user-guide/a1-01-matrix-layout.md`). `Mat4` stores columns, so a flipped default transposes every transform. `-matrix-layout-column-major` keeps the SPIR-V byte-identical.
- Data read through pointers takes Slang's "natural" layout, which the user guide doesn't describe; it matches `gpu_types.h` only as observed. `-fvk-use-scalar-layout` sets the documented scalar layout for pointers (`user-guide/a2-01-spirv-target-specific.md`) at the same offsets. It also turns push constants from std430 to scalar, which renames their block types and moves no member.
- `#language slang latest` moves to each newer version Slang releases; `user-guide/11-language-version.md` advises naming one (`2026`). The shaders also compile cleanly as `next` (202c).
- `-emit-spirv-directly` is the default. The profile comment's "later features still warn 41012" is stale: `sm_5_1` is what keeps `scene.slang`'s fragment entry points from warning 41012.

### 7c: Shared Shader Code
**Status:** done

**Goal:** Code that several shaders repeat (the bindless declarations, the fullscreen triangle, the `gpu_types.h` mirrors) lives in Slang modules they import, before the stages after it add more shaders.

**Constraints:**
- Editing a module rebuilds every shader that imports it.
- Modules aren't compiled as shaders of their own.

**Done when:**
- Each shared declaration is written once.
- The shaders pass `spirv-val`, and frames look as they did before.

### 7d: Compute Bakes
**Status:** done

**Goal:** `EnvironmentBaker`'s cube bake runs as a compute shader instead of six `FullscreenDraw` passes, so 7e's and 7f's bakes, which write cubes and their mip chains, are written once, in compute. The sky doesn't change.

**Constraints:**
- The engine gains compute pipelines and storage images that work with the bindless layout, as graphics pipelines do; how (a storage-image binding, push descriptors) is the session's call.
- The baker still records its work and barriers in a one-time command at load, and its outputs (a cube and its packed index) stay as they are, so nothing outside it changes. *Why:* engines commonly bake IBL in compute: a bake has no geometry, and compute writes any face and mip without attachments, a view per face, or graphics pipeline state.

**Done when:**
- The sky looks as it did after 7a, in a before/after screenshot.
- Cubes no longer carry per-face views or color-attachment usage, unless something else still needs them.
- The Decisions (Environment maps, and the `FullscreenDraw`s that Names lists) describe the compute bake.
- Tests: the environment-map tests still pass under validation.

**Pitfalls:**
- Write a cube through a 2D-array view of its six layers (one view per mip), indexed by face; each texel's direction still comes from the Vulkan spec's cube-face table.
- Storage writes need the `GENERAL` layout, and a compute-to-fragment barrier before the sky samples the cube.
- Declare the storage image's format in Slang (`[format("rgba16f")]`), so writes don't need `shaderStorageImageWriteWithoutFormat`.
- A dispatch rounds the face size up to whole workgroups, so threads past the edge must not write.

### 7e: Diffuse Light From the Map
**Status:** not started

**Goal:** With a map, the diffuse ambient (the light around N, which the later bounces and the diffuse take) comes from the map instead of `hemisphere(N)`.

**Constraints:**
- It returns what `hemisphere(N)` returns (irradiance / π, × `mapIntensity`), so a map of one radiance L gives L at every normal.

**Done when:**
- Diffuse lighting takes on the map's colors.
- A map of the hemisphere's two colors lights the diffuse as the hemisphere does.
- Tests: a constant map gives back its radiance at the axis and diagonal normals; a two-color sky matches `hemisphere(N)`; equirectangular pixels map to 7a's orientation and back, through the C++ mapping the projection uses.

**Pitfalls:**
- The usual choices are nine spherical-harmonic coefficients per color (SH9, Sloan 2008, "Stupid Spherical Harmonics (SH) Tricks") or a filtered irradiance cube, which the Sample Viewer uses. For sunless maps they agree to about 1% on average (Ramamoorthi & Hanrahan 2001), so compare against it loosely.
- SH9 can't hold a small, bright source: around a sun it rings, with dark or tinted blotches, even negative light, on the far side. Use sunless maps; **Later** has the fix.

### 7f: Reflections From the Map
**Status:** not started

**Goal:** With a map, surfaces reflect it, blurred by their roughness, in place of `hemisphere(R)`.

**Done when:**
- The helmet's metal reflects the environment, and rough surfaces show a blurred reflection.
- **Furnace with a sky:** with a map of one color and the sun off, a white cube, metal or not and at any roughness, vanishes into the sky. That shows the sky and the lighting share units and exposure.
- The environment-map render test covers whatever the reflections add.

**References:** the Sample Viewer's prefiltering, `source/shaders/ibl_filtering.frag` in KhronosGroup/glTF-Sample-Renderer (Apache 2.0), uses GGX importance sampling that reads the environment's mips by sample density (filtered importance sampling), which avoids bright speckles.

**Pitfalls:**
- `bakeCubemap`'s last barrier makes the cube visible to fragment shaders only, so prefiltering it in compute needs the compute stage there too.
- `Image` tracks one layout for the whole image, so writing one mip while reading another needs care. Linear blits of `R16G16B16A16_SFLOAT` are mandatory.
- The Sample Viewer lights both specular parts along R (`getIBLGGXFresnel` returns their sum), while here `FmsEms` takes the light around N, so rough surfaces can differ from it slightly.
- Don't port its roughness-dependent Fresnel (`k_S` in `getIBLGGXFresnel`): the table's A and B already integrate Fresnel over the lobe, so it would count it twice. Smooth non-metals at grazing angles look a little dimmer here than in the Sample Viewer, and that's expected.
- Prefiltering is costly: many samples for every texel. BasicApp is also the test host, so CI bakes its map at startup on lavapipe; time it there.

## Later

What good visuals still need after Phase 7, most visible first.
1. **Ambient occlusion:** once the sky lights the scene, only a material's occlusion texture blocks it, so objects look like they float. Screen-space GTAO is the usual raster answer; ray-traced occlusion can come with Ray-Traced Shadows. Either darkens only the ambient.
2. **Suns in HDRIs:** most outdoor HDRIs hold a sun, which rings in SH9 and lights the scene twice next to the directional light. Move it into the directional light (find its brightest disc, set the light's direction and lux from it, and clamp it out of the map), so it also casts the cascaded shadows, and window the SH (Sloan 2008).
3. **Shadow edges:** blend neighboring cascades over a band at each split, so the softness doesn't jump where they meet, and weight the PCF taps with Castaño's tent filter.
4. **Specular anti-aliasing:** MSAA shades once per pixel, so it leaves aliasing inside surfaces. Widen roughness where normals vary within a pixel (Tokuyoshi & Kaplanyan 2019, "Improved Geometric Specular Antialiasing"), so shiny normal-mapped surfaces don't sparkle.
5. **Spot and point light shadows**, until Ray-Traced Shadows covers every light.
6. **Auto exposure:** metering the scene as real cameras do, in changing light.
7. **Double-sided glass:** a closed, double-sided blended mesh draws its back and front faces in index order, so it can blend out of order; draw its back faces first.
8. **More glTF:** `TEXCOORD_1`, `KHR_texture_transform`, embedded (`data:`) images, the `KHR_materials_*` extensions, and `KHR_lights_punctual`, whose lights shine along glTF −Z, which the axis change makes engine −X: the importer turns them half a turn about their up axis.

## References
- **Khronos glTF Sample Viewer** (github.khronos.org/glTF-Sample-Viewer-Release): the reference renderer, with a PBR Neutral tonemapper option. Its rendering code, to port from, is in github.com/KhronosGroup/glTF-Sample-Renderer.
- **Test models:** `content/downloads/test_assets/README.md` lists the Khronos test models and what each checks. To check one, load it in place of the helmet in a local change to `BasicApp`, and don't commit that.
