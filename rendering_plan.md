# Rendering Plan

How Null renders, and what's left to make it look right. **Decisions** is the design as built, each with its reason; **Phase 7** is the next work, in three stages; **Later** lists what good visuals still need after it, most visible first.

Git keeps what this file no longer holds: done phases' tasks (`git show 32ada07:rendering_plan.md` for Phases 1–5, `git show a7913db:rendering_plan.md` for Phase 6), and the longer notes it had before it was trimmed (`git show 0df6acb:rendering_plan.md`).

## How to Work Through It

- One stage per session and per commit, in order. Read **Decisions** and **Pitfalls** first, then the stage.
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
- **Bindless:** one descriptor set, bound once per frame. Binding 0 holds 18 immutable samplers (filter × U wrap × V wrap, since glTF wraps each axis separately), binding 1 every sampled image, and binding 2 the shadow comparison sampler. Sampled render targets (the scene color, the multisampled scene color, the shadow atlas) take a slot each, rewritten on resize only while the device is idle. Every graphics pipeline shares one layout: that set plus a 128-byte push-constant range for vertex and fragment. *Why:* one mechanism for every texture, and the set stays bound across passes.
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
- **Environment BRDF:** a 64 × 64 table built on the CPU at startup (ported from a reference implementation credited in `env_brdf.cpp`, with the light loop's GGX and height-correlated Smith). The ambient follows Fdez-Agüera 2019's Listing 2: the first bounce (`FssEss`) takes the light along R, and the later bounces (`FmsEms`) and the diffuse, which gets what the specular leaves, take the light around N. The light loop keeps one bounce, as the Sample Viewer's does. *Why:* without the later bounces, white rough metal comes out up to 1.7 stops too dark, and a table built from the code can't fall out of step with it.

## Pitfalls

What done phases learned that new code can trip on. Pitfalls tied to existing code are in that code's comments.
- **Layouts:** Slang reads buffer pointers with scalar layout, so C++ structs match as they are. Push constants use std430: keep them to 64-bit addresses and 32-bit scalars, never `float3`. To check a layout, run `tools/downloads/slang/bin/slangc <file> -target spirv-asm` and read the `OpMemberDecorate ... Offset` lines.
- **No null pointers in shaders:** comparing a Slang pointer with null needs `shaderInt64`, which the engine doesn't enable. Mark what's absent with a count or an index, as `lightCount` and `shadowLight` do.
- **`NonUniformResourceIndex`** on every descriptor index that can differ within one draw: one instanced draw mixes materials, and without it the result is undefined on some GPUs.
- **Shader files:** `tools/shaders.cmake` compiles each `.slang` file in `shaders/` on its own and rebuilds it only when that file changes, so each shader declares the bindless set itself. A shared module would need excluding from that compile and adding to every shader's `DEPENDS`.
- **Fullscreen triangles:** the usual `uv = float2((id << 1) & 2, id & 2)` winds clockwise in Vulkan, which pipelines treat as a back face, so a fullscreen pass sets cull mode none. It still sets a front face: Vulkan requires every dynamic state before a draw.
- **Sampling a render target:** bindless slots are written with layout `SHADER_READ_ONLY_OPTIMAL`, so transition an image to it before a pass samples it.
- **Exposure is applied once,** where a color pass writes the HDR target: nits × exposure, clamped to 64,000 (fp16 tops out at 65,504). The tonemap never applies it.
- **Culling a shadow view:** skip its near plane. Depth clamp is what lets casters in front of a cascade cast, and a near-plane test would drop them again.
- **Pipelines in the scene pass** take its sample count, which Vulkan requires to match the attachments: build them in `SceneRenderer`, which gets it, as the sky's will be. The shadow atlas stays single-sample.
- **The scene depth is multisampled,** and nothing resolves it, so no pass can sample it as it is. A pass that needs it, such as screen-space ambient occlusion, needs a depth resolve first.
- **Binding 1 read as `Texture2DMS`:** `msaa_resolve.slang` declares the bindless images multisampled and reads only the multisampled scene color's slot through them. Reading a slot through the other declaration is undefined.

## Phase 7: Image-Based Lighting

An HDR environment map is drawn as the sky and lights the scene; without one, the hemisphere stays. Three stages, in the order LearnOpenGL's IBL chapters build it: the map and the sky, then the diffuse, then the specular. Each of the last two replaces one of the ambient's two lookups.

### 7a: The Sky
**Status:** not started

**Goal:** An HDR environment map loads, is baked into a cube map, and is drawn behind the scene. The lighting doesn't change yet.

**Tasks:**
1. **HDR import:** `image_importer::importHdrFromFile` loads Radiance `.hdr` files with `stbi_loadf` and converts them to half-float RGBA `ImageData` with `math::floatToHalf`; Vulkan requires linear filtering of neither `R32G32B32A32_SFLOAT` nor `R16G16B16_SFLOAT`.
2. **Orientation:** the map's middle column faces +X (forward), the column a quarter of the way in from the left faces +Y, and the top row +Z. For a direction d, u = 0.5 − atan2(d.y, d.x) / 2π and v = acos(d.z) / π, with v = 0 the top row. That's the usual equirectangular mapping for a Z-up world, so maps authored in Z-up content tools face the same way here.
3. **Cube images:** `Image::Config` gains array layers and cube support (`CUBE_COMPATIBLE`, a `CUBE` view), plus 2D views of one face and mip to render into. A cube view takes a binding-1 slot like a 2D view (both are `SAMPLED_IMAGE` descriptors, so one slot allocator serves both), and `scene.slang` declares `TextureCube gCubeTextures[]` on binding 1 next to `gTextures`, with Slang's overlap warning (39001) off for that one declaration (`#pragma warning(push)` / `(pop)`). Reading a slot through the other declaration is undefined.
4. **Bake** (precompute at load): `Renderer` bakes a map the way staged uploads run. It uploads the map as a texture, flushes the uploads, then records one pass per face in a one-time command. Each pass draws a fullscreen triangle that samples the map along each texel's direction (the Vulkan spec's cube-face table) into a 512² `R16G16B16A16_SFLOAT` cube, through a `FullscreenDraw`. *Why:* every pass stays in `Renderer`, outside the frame.
5. **Environment:** `EnvironmentComponent` gains the baked map and `intensity` (nits per unit of the map). They reach the shader the way the shadows do: `SceneRenderer` uploads a `gpu::Environment` each frame, and `GlobalUniforms` gains its address and the cube's index, which is `kNoEnvironmentMap` (`~0U`) for the hemisphere.
6. **Sky:** `SceneRenderer::recordView` draws it in color views that have a map, after the last masked batch and before the first blended one, with a `Sky` pipeline built up front with the others:
   - `vertSky` and `fragSky` in `scene.slang`, which has the bindless declarations and `GlobalUniforms`;
   - a fullscreen triangle at depth 0 (reverse-Z's far plane) with `DepthMode::ReadOnly`, so it shades only pixels nothing covers;
   - the direction from the inverse view-projection (`GlobalUniforms` gains `invViewProj`): the pixel's ray through two depths, so an orthographic camera sees one direction everywhere;
   - color = map × intensity × exposure, clamped as `shade()` clamps.

   *Why there:* opaque and masked draws fill depth first, so the sky shades only what's left; blended draws don't write depth, so drawn after them, the sky would paint over glass.
7. **Asset:** BasicApp's sky is a sunless CC0 HDRI from Poly Haven (1k or 2k `.hdr`), in its own folder in `content/downloads/`, added as the README's **Content Downloads** says.

**Done when:**
- The sky shows behind the scene without seams at cube edges, with the map's middle upright and straight ahead of BasicApp's starting camera.
- Glass seen against the sky still shows over it.
- Everything else looks as it did before.

**Tests:**
- image, "Equirectangular Pixels Map To Engine Directions": the middle of the middle row faces +X, a quarter of the way in from the left +Y, three quarters −Y, the top row +Z, and the bottom row −Z; direction → pixel → direction comes back.
- renderer, "Frames Render With An Environment Map": a map baked from a generated 64 × 32 two-color image, so the test needs no asset. `runForFrames(3)` under validation covers the bake, the cube views, and the sky; then BasicApp's environment goes back.

**Pitfalls:**
- Equirectangular latitude is measured from +Z (engine up), not +Y as most sample code assumes, and longitude from +X.
- HDRIs come in arbitrary units. Set `intensity` against the directional light: a sunny sky is a few thousand nits, and BasicApp's indoor exposure suits a few hundred.

### 7b: Diffuse Light From the Map
**Status:** not started

**Goal:** Diffuse light comes from the map, through its spherical harmonics: nine numbers per color (SH9) that hold how light varies over the sphere, smoothly enough for diffuse light.

**Tasks:**
1. **SH9:** computed on the CPU from the map's half-float pixels (read back with a `math::halfToFloat` ported from the same gist as `floatToHalf`), weighted by solid angle, and stored as irradiance / π, which is what `hemisphere(N)` returns, so a map of one radiance L gives L at every normal. They reach the shader in `gpu::Environment`. Port the projection and the evaluation from Sloan's "Stupid Spherical Harmonics (SH) Tricks" (2008).
2. **Shading:** with a map, SH(N) × intensity replaces `hemisphere(N)`, the light around N that the later bounces and the diffuse take. `hemisphere(R)` stays until 7c.

**Done when:**
- Diffuse lighting takes on the map's colors.
- A map of the hemisphere's two colors lights the scene's diffuse as the hemisphere does.

**Tests** (CPU):
- "A Constant Environment's SH Gives It Back At Every Normal": a 64 × 32 map of one radiance L evaluates to L within 0.5% at the six axis normals and four diagonals.
- "A Two-Color Sky's SH Matches The Hemisphere": the sky's radiance above the horizon and the ground's below evaluate to `hemisphere(N)` within 1%. A two-color sky's diffuse light changes only linearly with N.z, which the first two SH bands hold exactly, and the step at the horizon puts nothing in the third band, so nine coefficients reproduce it without ringing.

**Pitfalls:**
- Nine coefficients can't hold a small, bright source: around a sun in the map they ring, with dark or tinted blotches on the side facing away from it, even negative light. Use sunless maps; **Later** has the fix.
- The Sample Viewer lights its diffuse from a filtered cube, not SH9. For sunless maps the two agree to about 1% on average (Ramamoorthi & Hanrahan, 2001), so compare the diffuse loosely.

### 7c: Reflections From the Map
**Status:** not started

**Goal:** Surfaces reflect the map, blurred by their roughness.

**Tasks:**
1. **Mips:** the environment cube gets a full mip chain, built with `vkCmdBlitImage`; linear blits of `R16G16B16A16_SFLOAT` are mandatory. `Image` tracks one layout for the whole image, so the cube stays in `GENERAL` while its mips are blitted, with a barrier between blits.
2. **Prefiltered cube:** 256² with 6 mips, mip m holding roughness m / 5, baked as in 7a with one pass per face and mip. It uses GGX importance sampling that reads the environment's mips by sample density (filtered importance sampling, which avoids bright speckles). Port it from the reference's `source/shaders/ibl_filtering.frag` in KhronosGroup/glTF-Sample-Renderer (Apache 2.0), keeping its names.
3. **Shading:** with a map, the prefiltered cube sampled along R at mip `roughness * 5`, × intensity, replaces `hemisphere(R)`.

**Done when:**
- The helmet's metal reflects the environment, and rough surfaces show a blurred reflection.
- **Furnace with a sky:** with a map of one color and the sun off, a white cube, metal or not and at any roughness, vanishes into the sky. That shows the sky and the lighting share units and exposure.

**Tests:** "Frames Render With An Environment Map" (7a) now also covers the mips and the prefilter passes.

**Pitfalls:**
- The Sample Viewer lights both specular parts along R (`getIBLGGXFresnel` returns their sum), while here `FmsEms` takes the light around N, so rough surfaces can differ from it slightly; compare them loosely.
- Don't port its roughness-dependent Fresnel (`k_S` in `getIBLGGXFresnel`): the table's A and B already integrate Fresnel over the lobe, so it would count it twice. Smooth non-metals at grazing angles look a little dimmer here than in the Sample Viewer, and that's expected.
- Prefiltering is the costly bake: many samples for every texel of every face and mip. Mip 0 is roughness 0, a copy that needs one sample. BasicApp is also the test host, so CI bakes its map at startup on lavapipe (Mesa's CPU renderer); time it there.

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
