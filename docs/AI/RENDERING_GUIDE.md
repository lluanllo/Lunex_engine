# Rendering guide

The two graphics APIs, the two render engines, the order of the passes and how to change them. Read it before touching `Lunex/src/Renderer`, `Lunex/src/RHI` or `Lunex-Editor/assets/shaders`.

Checked against commit `aea176a` (2026-12-22). Read in the source; only what says so was run.

## The map

| | OpenGL 4.6 | Vulkan 1.3 |
|---|---|---|
| Lunex Raster | `SceneRenderSystem` + `DeferredRenderer` + `PostProcessRenderer` | `VulkanSceneRenderer` |
| Lunex Path Tracer | not available | `VulkanPathTracer`, presented by `VulkanSceneRenderer` |
| Shaders | `assets/shaders/opengl` | `assets/shaders/vulkan/raster`, `assets/shaders/vulkan/pathtracer` |
| Renderer2D, `Renderer3D` | draw directly | Renderer2D batches go to `VulkanSceneRenderer::Submit2D`; `Renderer3D` draws nothing |

**The two raster renderers share no passes and no shaders.** A rendering feature is one change per backend.

- API: `--vulkan` / `--opengl` on the command line, else the saved preference (`GraphicsAPI.txt`, `RHI::GetPreferredAPI`), else OpenGL (`RHI::ResolveStartupAPI` in `Lunex/src/RHI/RHI.cpp`). A Vulkan start failure falls back to OpenGL. Changing API restarts the program.
- Engine: `ProjectConfig::RenderEngine` (`"Rasterizer"` / `"PathTracer"`) applied through `RenderPipelineRegistry` (`Lunex/src/Renderer/Pipeline/RenderPipeline.h`). `GetActive()` returns the rasterizer when the requested one is not available (no Vulkan, no ray tracing hardware).
- While the path tracer compiles its pipelines, the rasterizer draws (`VulkanPathTracer::Prepare`).
- Game developers choose in Settings > Render, or `Lunex.Settings` path `Render.Engine` (`Lunex/src/Scripting/Runtime/GameSettings.cpp`), or a build profile. Everything below is engine internals.
- OpenGL has two paths: deferred (scene views) and forward (`Renderer3D`, used while `DeferredRenderer::SetEnabled(false)`: camera preview and material preview).

## The RHI

- `Lunex/src/RHI/OpenGL` implements it (some functions are empty: see [Known limitations](KNOWN_LIMITATIONS.md)).
- `VulkanRHIDevice` (`Lunex/src/RHI/Vulkan/VulkanDevice.h`) **derives from the OpenGL device** and natively creates only `CreateTexture2D` (plus device name, capabilities, memory, `WaitIdle`).
- Under Vulkan, `LoadOpenGLStubs` turns every `gl*` call into a no-op, so OpenGL code "succeeds" and draws nothing. Buffers, vertex arrays and `Shader` objects are such OpenGL objects.
- OpenGL renderer code calls `gl*` directly as well as the RHI.
- New Vulkan code uses `RHI::Vk::VulkanContext`, `VulkanTexture2D`, the scene renderer's `GpuBuffer` / `PipelineBuilder` / `ShaderModules`, not `RHI*` interfaces.

## Frame order

### OpenGL raster

Scene update (`SceneRenderSystem::RenderScene` or `RenderSceneRuntime`), then the caller (`Lunex-Editor/src/Editor/Viewport/Rendering/ViewportRenderPasses.cpp` `AfterSceneUpdate`; `RuntimeLayer::FinishOpenGLFrame`).

1. `Renderer3D::UpdateLights`, `Renderer3D::UpdateShadows` (`ShadowSystem`).
2. G-buffer: `DeferredRenderer::BeginScene`, `BeginGeometryPass`, `SubmitMesh`, `EndGeometryPass`, `EndScene`. Forward materials (glass, blended, Shader to RGB) are queued.
3. `DeferredRenderer::ExecuteLightingPass` (`opengl/deferred/lighting.glsl`).
4. `SceneRenderSystem::RenderPostLighting` / `RenderPostLightingRuntime`: skybox, `DeferredRenderer::RenderForwardPass`, sprites, circles, text, billboard particles.
5. `DeferredRenderer::ExecutePostProcessing` -> `PostProcessRenderer::Execute`: SSGI, god rays, SSR, motion blur, bloom + lens flare, composite (tone map, gamma, vignette, chromatic aberration). The G-buffer keeps world positions in 32 bits (`GBuffer.cpp`): half floats moved the shadows by half a meter 700 m from the origin. Rays of SSGI and SSR compare against the depth buffer (`ViewZ`), which is cheaper to read.
6. Editor only: wireframe, `RenderPostLightingOverlays` (grid, billboards, gizmos), selection outline (`OutlineRenderer`).

### Vulkan raster

`VulkanSceneRenderer::Render` (`Lunex/src/Renderer/Vulkan/VulkanSceneRenderer.cpp`). Passes are in `SceneRenderer/Passes`, declared in `ScenePasses.h`.

Gather (`GatherLights`, `DrawGatherer::GatherMeshes` / `GatherMeshParticles`, `GatherVolumes`, `Sort`), sun fit and local shadow plan, draw lists (`BuildDrawLists`), upload (`UploadFrame`), bake the local volumes that changed (`LocalVolumes::IsBaked`: moved, other values, particles, or noise that drifted a quarter of a voxel), then:

| # | Call | File |
|---|---|---|
| 1 | `CloudShadows`, `SmokeShadows` (gas and particles, below), `GpuParticles::PlaceMeshes`, `SunShadow`, `LocalShadows` | `ParticlePass.cpp` (`SmokeShadows`), `ShadowPasses.cpp` |
| 2 | `TracedLight::Update` (probes, caustics) | `Lighting/TracedLight.cpp` |
| 3 | `GBuffer`, then `Decals` (below) | `DeferredPasses.cpp`, `DecalPass.cpp` |
| 4 | `AmbientOcclusion` | `ScreenSpacePasses.cpp` |
| 5 | `Lighting` (+ sky) | `DeferredPasses.cpp` |
| 6 | `ScreenSpaceGI` (skipped when probes light the view), `Reflections` (screen and traced, below), `Water`, `Liquids`, then `Volume` and `Gas` (below) | `ScreenSpacePasses.cpp`, `Lighting/TracedReflections.cpp`, `GasPass.cpp` (`Water`, `Liquids`, `Gas`), `VolumePass.cpp` |
| 7 | `Transparent` (glass, blended, scene 2D), then `Particles` (GPU emitters, below) | `TransparentPass.cpp`, `ParticlePass.cpp` |
| 8 | `TemporalAA`, `Upscale` (DLSS or the engine's own) | `TemporalAAPass.cpp`, `UpscalePass.cpp` |
| 9 | `GodRays`, `DepthOfField`, `MotionBlur`, `Bloom` (+ flare), `EyeMeter::Count` (below) | `GodRaysPass.cpp`, `LensPasses.cpp`, `MotionBlurPass.cpp`, `Frame/EyeMeter.cpp` |
| 10 | `SelectionMask`, `Composite` (tone map, FXAA, wireframe, weight paint, grid, overlay 2D, outline) | `CompositePass.cpp` |

After `Upscale`, the view targets are at output size (`ViewTargets::SwapToOutput`).

**Decals** (`DecalComponent`, and the marks of `DecalSystem::Spawn`). `DecalList::Gather` (`Renderer/Decals`, no graphics API in it) lists what a view shows, in the order it is painted. A decal is a box from -0.5 to 0.5 that looks down its Y axis; its material is any classic or node material, whose alpha says where there is paint.

- Raster: `Passes::Decals` draws the far faces of each box over the G-buffer, before occlusion and light. `lib/decal.glsl` takes the place of `mesh.vert` for the material (`DECAL` in `mesh.frag`, `graph_begin.glsl`, `graph_end.glsl`). Two draws for each one, because roughness, metallic and occlusion live in alpha: the first leaves its share free, the second adds. `Channels` (color 1, relief 2, surface 4) are color masks (`ScenePipelines::GetDecal`).
- Path tracer: `material/decals.glsl`, the last thing every closest hit does, so split paths, cache, caustics and guides read a painted surface. The boxes are in the scene's structure with a mask of their own (`MASK_DECAL`, `AccelerationStructures::UnitBox`), found with a ray of no length; each is a `GPUInstance` of no mesh after all the others (`AddDecals` in `InstanceStage.cpp`), and its material a callable (`STAGE_CALL` with `DECAL`; a node graph gets a group of its own the first time a decal has it). Eight over one point at most. In real time a diffuse bounce only looks at decals larger than a third of the length of the ray, and the next bounces at none; a still image looks at all.
- Measured at 1920x1080 on an RTX 4070 Laptop, two runs each. Raster, whole frame: none 4.49 ms, 400 bullet holes 4.97, 15 varied ones 4.97, two that fill the picture 5.6. Path tracer with the camera moving: none 5.4 ms of tracing, 15 varied ones 5.6, 400 holes 5.4; a still image that gathers samples pays more for each (11.2 and 17.3).

**Eye adaptation** (`EnableEyeAdaptation`, off by default; raster and path traced views, not the previews). `EyeMeter` (`SceneRenderer/Frame/EyeMeter.cpp`) counts the HDR image into a histogram of stops (`raster/post/eye_histogram.comp`) and reads it back when the frame slot comes round again; `EyeAdaptation` (`Renderer/PostProcess/EyeAdaptation.h`, no graphics API, tested) turns it into what multiplies `Exposure` in `Composite`. It measures the image before the exposure, so it does not feed on itself. A view that changes scene is seen adapted from its first measured frame; a camera cut is not, it takes the configured time. The path tracer's firefly limit and the bloom threshold keep using the fixed `Exposure`. OpenGL does the same with `EyePass` (`Renderer/PostProcess/EyePass.h`), a histogram per framebuffer; there a change of scene takes the configured time.

**Colour grading** (`WhiteTemperature`, `WhiteTint`, `Contrast`, `Saturation`, and a tint and a level for shadows, midtones and highlights). `ColorGrade::Of` (`Renderer/PostProcess/ColorGrade.h`) works it out once per view and `assets/shaders/shared/color_grade.glsl` applies it in both composites, to the exposed linear image, before the tone mapping. With everything at its default the shader returns at once.

**Post process zones.** `PostProcessZoneComponent` has only the settings it changes. `LookFrom(scene, eye)` (`Renderer/PostProcess/SceneLook.h`) mixes the zones the camera is in over those of the project, by priority, and each renderer stores the result with `PostProcessRenderer::SetView` before a view. **Renderers read `PostProcessRenderer::ForView()`; panels, files and scripts read and write `GetConfig()`.** Which settings a zone can have, and how they mix, is the table of `PostProcessZones::Fields` (tested without a GPU). Not the previews, nor the OpenGL forward path.

**Vertices on the graphics card (Vulkan).** `Vertex` (84 bytes) is packed into `GpuVertex` (52 bytes, `Lunex/src/Renderer/Vulkan/GpuVertex.h`) when `GpuMeshCache` uploads a mesh: normal in 16 bits per part, tangents in 10, color in half floats. The raster reads it as vertex attributes; the path tracer and other shaders that take vertices from the buffer include `assets/shaders/vulkan/shared/vertex.glsl` (`NormalOf`, `UnpackTangent`, `ColorOf`). A change in one of the two needs the other, and `PipelineBuilder`. OpenGL keeps `Vertex`. A copy lives as long as its `Mesh`: `GpuMeshCache::EvictGone` frees those whose mesh no longer exists in the frame that uploads another one, and `VulkanPathTracer::ForgetMeshes` their ray structures (what is not drawn for 600 frames goes too). `Mesh::SetStrands` (hair) keeps the long thin triangles as they are for the rays.

**Levels of detail (Vulkan raster).** A static mesh uploaded for the first time gets a job (`JobSystem::ScheduleIdle`: one at a time, behind every file being read) that simplifies a copy of it with meshoptimizer (`Renderer/Lod/MeshLods.cpp`: up to four levels, about 1/2 to 1/16 of the triangles, indices into the mesh's own vertices, open borders locked so submeshes do not tear; meshes under 200 triangles get none). `GpuMeshCache::UploadLods` uploads a few finished ones per frame; the full mesh is drawn meanwhile. `DrawGatherer` picks the coarsest level whose error covers at most `1 / Quality.Detail` pixels of the raster image (before upscaling), from the nearest point of the bounding sphere. Shadow casters take the coarse triangles of `ShadowLod` first, else a level that moves the surface at most half a texel. Dynamic meshes and the editor overlays use the full mesh; the levels are not stored on disk.

**Triangle groups (Vulkan raster).** A static mesh of 4096 triangles or more (`RenderOptions::ClusterMinTriangles`; `Renderer/Lod/MeshClusters.h`, over `vendor/meshoptimizer/clusterlod.h`) gets, instead of whole levels, groups of up to 128 triangles in a hierarchy where every step joins some and halves them. Each knows its own error and that of what replaces it (`DrawsCluster`): drawing those whose error fits and whose replacement's does not gives one closed surface, finer near and coarser far within the same mesh. They index the mesh's own vertices. `GpuMeshCache` builds them in the same job as the levels and keeps in `<project>/Cache/Geometry/<hash>.lcl` those that took over 0.25 s.

- `SceneRenderer/Geometry/ClusterCulling`: `Plan` (CPU) leaves the runs of 64 groups that a view may need; `Cull` (`geometry/cluster_cull.comp`) writes one indirect command for each group that is in view, at its level, and not hidden in the depth pyramid of the last frame; after the G-buffer's first go the pyramid is made again and `CullAgain` tests what was hidden, for the second go. So nothing that comes into view is missing for a frame. Shadow cascades and tiles have their own jobs, without occlusion, at an error of `RenderOptions::ShadowError` texels.
- `DrawItem::Clusters` marks what goes this way: opaque and masked materials. Skinned, dynamic, blended, crowds and previews keep the levels above, and so does what does not fit in `kMostCommands`.
- Needs `VulkanContext::HasIndirectClusters`; without it, or with `LUNEX_NO_CLUSTERS=1`, large meshes go back to whole levels (`LodsOfClusters`).
- Measured (RTX 4070 Laptop, i9-13900H, 1920x1080, medians of 120 frames, 144 rocks that add up to about 300 million triangles): 160 ms of GPU without levels, 23.2 with whole levels, 8.6 with groups (2.8 million triangles drawn); CPU 1.35 and 1.3 ms. The same field with rocks of 14 thousand triangles (2 million in all): 6.3 ms.

**Voxel foliage.**

- Problem: leaves are loose pieces. A simplifier can only delete them, so crowns empty from afar. A mesh with `Mesh::SetFoliage` (`Nature/Grown.cpp` sets it on the leaves and stems of a plant) gets, beyond its near triangles, bricks of 4x4x4 voxels (`Renderer/Lod/MeshVoxels.{h,cpp}`, `BuildVoxelClusters`): triangles, a middle level, then levels of voxels of doubling size, in the same hierarchy as the groups, at most `kClusterBricks` = 128 bricks each.
- A voxel holds how much of it is covered, its normal and what its material needs. Its error is `kError` = 0.7 of its size, so with one pixel allowed voxels are about 0.7 to 1.4 pixels of the internal image. `Foliage::Fine` makes them smaller: 1.6 for wood under leaves. Bare wood (no leaves on it or on its branches) has no voxels: its twigs would be rows of dots. Strands of hair (`Nature::Surface::Thin`) have no voxels, only their own levels.
- Each brick is drawn as the rectangle that covers it: every pixel follows its ray to the first voxel it meets and writes that depth (`voxel/voxel.vert`, `voxel/voxel.glsl`, `lib/voxel_inputs.glsl`).
- Same culling as the groups (`ClusterCulling::AddJobs`). Shadows of foliage use `RenderOptions::FoliageShadowError` (4 texels), all others `ShadowError` (1.5). Shaders: `assets/shaders/vulkan/raster/voxel/` and `lib/voxel_inputs.glsl`. The material graph of the leaf runs on voxels too. The cache is in the same `.lcl` files (now `4LCL`; older ones are made again): 2 GB at most, those not used for the longest go first (`TrimMeshClusters`).
- Switches: Settings > Render > Virtual Geometry (`RenderOptions`, saved in the project, also read by exported games). They act at once. Without the groups or the voxels the mesh goes back to its whole levels. The same section has presets, live counts and the size of `Cache/Geometry`.

| `RenderOptions` | Default | What |
|---|---|---|
| `VirtualGeometry`, `VoxelFoliage` | on | triangle groups; voxels of plants |
| `ClusterError` | 1 (0.25-8) | pixels of error of the groups on the camera, times 1 / `Quality.Detail` |
| `VoxelError` | 1 (0.5-4) | the same for foliage meshes (wood and voxels alike: one hierarchy takes one error) |
| `ShadowError`, `FoliageShadowError` | 1.5, 4 (0.5-16) | texels of error in shadow maps |
| `ClusterOcclusion` | on | the depth pyramid test and the second go |
| `ClusterMinTriangles` | 4096 (512-1000000) | from how many triangles a mesh gets groups; a change makes `GpuMeshCache` upload every mesh again |
| `TracedWind`, `TracedWindBudget` | on, 3 (0-20) | path tracer: plants move with the wind (not while editing); millions of triangles bent per frame, the nearest plants that fit. The light and the reflections that the rasterizer traces see them still |
- Path tracer and OpenGL: a level of voxels is drawn whole, as one loose triangle per voxel (`LevelsOfVoxels`, `VoxelTriangles`; area 3 times the square of its size, with its normal, UV and color), so no shader knows of voxels. Path tracer: `GpuMeshCache::RayLevel` makes them, 400,000 triangles a frame at most after the first level, and `DrawGatherer::AddTraced` takes them when they are fewer than those of the level it had (6 times as many for leaves cut out of an image, whose far levels lose them). OpenGL: `Mesh::VoxelLevelFor`, levels numbered from `kMaxMeshLods` on. Both read the clusters of the same `.lcl` cache (`Renderer/Lod/ClusterCache`).
- Limits: only in the Vulkan raster each part of a plant has its own level. Only plants of the Nature tool (imported meshes have no such option). Alpha dissolve is ignored on voxels.
- Measured (RTX 4070 Laptop, i9-13900H, 1920x1080 with DLSS, medians of 200 frames, forest of 400 plants), without -> with voxels: GPU 31.7 -> 21.9 ms from near and 8.8 -> 7.1 ms from far; sun shadow 19.5 -> 9.9 and 3.3 -> 1.1; triangles 17.5 -> 3.5 million and 2.9 -> 0.8 million. CPU goes up: 3.1 -> 4.6 and 2.75 -> 3.6 ms. With finer voxels for wood and the sun shadow below (2027-01-02, three runs of 200 frames): 16.6 to 17.4 and 5.9 to 6.5 ms; the same without that shadow culling 23.9 and 7.6.
- Viewport of the editor, the same forest from near, middle and far (one look at each, frames per second), before -> after the voxels: path tracer 31/71/83 -> 35/94/94, OpenGL 32/58/81 -> 43/65/93.

**What throws a sun shadow (Vulkan raster).** A cascade is a box around a slice of the view, and most of what is in the box shadows nothing that is seen. `ReachOfShadows` (`Renderer/Shadows/ShadowReach.h`, tested) gives the planes of that slice drawn out towards the sun, with the margin of the filter; `SunShadowFit::Touches` and the cluster culling leave out what is not inside. Forest above, from near: sun shadow 10.5 -> 3.9 ms, and the picture is the same (none of 8040 blocks of 16 pixels changes by 5%). So the sun's map is only right for points that the camera can see: **a pass that reads it elsewhere has to turn the planes off** (`ReachPlanes` = 0), as `VulkanSceneRenderer` does when there is gas, whose cells keep their light, or lit particles, that take the light of their center. Orthographic views do without them, and so do skinned meshes, whose bounds are of the bind pose (`DrawItem::BoundsAtRest`).

**Wind on plants.** `PlantWind` (`assets/shaders/shared/nature_wind.glsl`) moves vertices in the G-buffer, shadow and voxel vertex shaders of the Vulkan raster and in the OpenGL raster. `NatureSystem` sets `MeshComponent::Wind`: a light breeze, changed by the force fields that act on plants, times `NatureComponent::Wind`. The vertex color says how much it moves: red how far it leans, green its phase, blue the trembling of a leaf. It is not in the path tracer, nor in the OpenGL shadows.

**Levels for the rays.** Every object is traced at the whole level its view would draw (`PathTraceItem::Lod`, `LevelStructure` in `PathTracer/Stages/InstanceStage.cpp`): a bottom level structure for each level in use, over the same vertices, so the shaders know nothing of it. While the wanted one waits for its turn to be built (`kSwitchTriangles` in a frame), the nearest one that is there is used. What glows, cut-outs with an opacity micromap and dynamic meshes are traced whole. Skinned meshes have one structure each, built again when their level changes: finer at once, coarser after 20 frames (`ChangeLevel` in `Stages/SkinningStage.cpp`).

**Poses of what is far.** A skinned mesh that looks small, or is out of the picture, is posed and refitted every 2, 3 or 4 frames (`FramesPerPose`, option `PathTracer.SlowFarPoses`). Its transform still moves every frame. Each entity has its own turn, so the cost is spread. Measured with 50 characters near the camera, path traced at 1080p with DLSS Balanced on an RTX 4070 Laptop: 2.11 to 1.71 ms (one run each).

**Groups of triangles for the rays:** not done. The groups themselves are not used (NVIDIA extension for structures of clusters): the same field of 300 million triangles costs 17.3 ms whole, 15.7 with levels and 12.7 with the rocks of 14 thousand, so the hardware already goes through whole meshes well; its structures take 200 MB for 9 million different triangles. Groups would be built every frame to win part of 3 ms; they become worth it when the mesh is streamed from disk.

**Instancing.** `BuildDrawLists` (`Passes/DrawBatches.cpp`) makes one `GPUInstance` (model, entity, bone offset, last frame's model and pose) per draw (set 0 binding 20) and draw lists of indices into them (binding 21). `mesh.vert` and `shadow/depth.vert` read `Inst[DrawIds[gl_InstanceIndex]]` and pass `vInstance` to the fragment stage; a material reads its object through it (`LNX_MODEL`, `LNX_OBJECT_ID`), not through the push constants. Opaque draws with the same pipeline, skinning, texture set, material, graph params, mesh (`GPUMesh::Key`) and level of detail are one call, as are the casters of a cascade or tile with the same skinning, mesh and level; transparent draws stay one call each, back to front. `DrawGatherer` shares materials and graph params by content, or nothing would batch: the graphs' clock is read once per view (`m_Time`) for the same reason. An asset without instance overrides is bound once per frame. Last frame's matrices come from `TransformHistory` (`Renderer/TransformHistory.h`), shared with the path tracer's instances. The lists of `SceneFrameData` and `DrawLists` keep their memory between frames (`SceneResources::Gathered`, `Lists`). The editor overlays (selection mask, wireframe, weights) still draw one object at a time from the push constants.

**Upscaling.** `ChooseRenderResolution` (`Frame/RenderResolution.cpp`) decides the size the scene is drawn at and who rebuilds the view's: `Upscaler::Dlss`, or `Upscaler::Temporal` (`post/upscale_temporal.frag`), which needs nothing of the card and also stands in for DLSS where it cannot run. `DlssQuality` is the mode of both. The temporal one adds up, along the motion, what each jittered frame saw of a pixel; its history (`ViewTargets::Upscale.History`) holds colors in 0..1 and, in alpha, how many samples they are worth and for how many frames the pixel has been still: only a pixel still for a while keeps colors that this frame does not show (bars thinner than a drawn pixel), so what a character uncovers leaves no trail. Transparent surfaces write no motion: they take that of what is behind them.

Textures are read with a bias of `log2(drawn width / view width)` (`F.Jitter.z`), for both upscalers: without it they would be as blurred as the small image. Use it in a new surface shader: `texture(t, uv, F.Jitter.z)`, or `LNX_TEXTURE(s, uv)` in the code of a material node.

**Day and night** (the World node `World.DaySky`, "Day Night Sky", into the Color of the Background; `Renderer/Sky/DaySky`, no graphics API, tested). Everything comes from the hour, the day of the year and the latitude (or, with Sun From = Sun Light, from where the directional light of the scene points):

1. `World::SolveDaySky` (every frame, from `ApplyIfChanged`) works out the sun, the moon and the stars and puts them in `WorldDaySky` (`Renderer/Sky/SkyState.h`). The scene's graph is never touched by the hour: a copy gets the hidden inputs `Sun` and `Moon`.
2. The light of the air (`material_graph/atmosphere.glsl`: Rayleigh, dust and ozone, light scattered more than once estimated) is baked like any other sky, without the sun disc nor the stars, and baked again when the sun has moved a little (0.1 to 0.3 degrees). It lights the scene and is in its reflections. The light tables of the baked image (`EnvironmentTexture::Analyze`) are worked out on a job: until they are ready the last sky stays.
3. `WorldDaySky::ApplyToSun` replaces the direction, color and strength of the scene's sun light (`LightGatherer`, `LightSystem`) without changing the entity. When the sun is down the same light is the moon.
4. `Passes::Stars` (`raster/lib/stars.glsl`, mode 5 of `scene/volume.frag`) draws the sun, the moon with its phase, the stars and the Milky Way over the pixels of the sky, before the clouds.

**Volumetric clouds** (the World node `World.Clouds`, "Volumetric Clouds", into the Clouds of the World Output; `World::EvaluateClouds`, `WorldClouds`; `Volumes/CloudLayer`, `raster/lib/clouds.glsl`, `raster/volume/cloud_*.comp`). A layer between two heights that curves away with the planet, seen from below, inside and above, in raster and path traced views:

1. `cloud_noise.comp`: tiling shape (128^3), fraying (64^3) and weather (512^2) noise, written once; the weather again when `Seed` changes.
2. The clouds are lit by the sun of the scene. With a day sky whose "Light the Scene" is off, by the sun of that sky, and then they put no shadow on the scene (`VolumeGatherer.cpp`).
3. `cloud_shadow.comp` (`Passes::CloudShadows`, before the sun shadow): optical depth toward the sun over 16 km around the camera, set 0 binding 22. `CloudShadow` in `lib/shading.glsl` applies it to that sun on surfaces, and `lib/air_light.glsl` to the fog.
4. `cloud_march.comp` (`Passes::Clouds`, before the volume pass): one ray of every 4 x 4 pixels, another one each frame. Long steps in clear air, short ones inside; light with an approximation of multiple scattering; cirrus as a sheet above. The light lost inside (`Absorption`, `Absorption Color`) darkens and tints the hearts and the bases, and `Variation` changes tone and thickness from one cloud to another.
5. `cloud_resolve.comp`: half resolution image from this frame's rays and the last ones, moved with the camera and the wind. `scene/volume.frag` (`ApplyClouds`) lays it over the image. A pixel whose past belongs to something nearer than the clouds does not take it: a model that crosses the sky leaves no trail.
6. `cloud_dome.comp` (`CloudLayer::UpdateDome`, main view, with the shadow): the clouds in every direction, an octahedral map with four slices, each more blurred (`shared/cloud_dome.glsl`), and what they add to the ambient light. One of every 16 directions is marched every other frame; the frames between blur one slice and add up the ambient light. `SkySeen` and `SkyIrradiance` (`raster/lib/shading.glsl`) and `envSeen` (`pathtracer/lib/common.glsl`) lay it over the sky: use them, not `Env`, for anything that reflects the sky or is lit by it. The tracer reads the shadow map too (`cloudShadow`).

**Painted map** (`Image`, `Map Size`, `Map X`, `Map Z` of the same node; `CloudMap` in `Lunex/src/Renderer/Sky/CloudWeather.h`). An image of the project over a square of the world: red says how much cloud and green how tall, 128 leaves what the settings say, and the first row is the north (-Z). At its border it fades into the weather of the settings. `World::LoadCloudMap` reads any image at 256 x 256 (a grey one says both things), `CloudLayer::EnsureMap` uploads it, and `lib/clouds.glsl` (`uPainted`) and `CloudWeather::Cover` on the CPU mix it the same way, so lightnings also strike where clouds were painted. No measurable cost on an RTX 4070 Laptop.

**Lightning** (`Lightning`, `Lightning Power`, `Thunder` of the same node; `Lunex/src/Renderer/Sky/Lightning.h`). A storm is a function of its clock and of the clouds: `Lightning::Plan` puts each strike where `CloudWeather::At` (the weather noise of `cloud_noise.comp`, the same bits on the CPU) finds clouds. `WorldLightning::Now()` gives the strike that shines or the one that comes next, so the march gathers what a light there does inside the clouds (second slice of the traced image) over the frames before it is seen, and the flicker does not go through the history: `ApplyClouds` multiplies it by the light of the moment (`F.Flash`). `raster/lib/bolt.glsl` draws the bolt in the same pass. While a strike gives more light than the sun of the scene, that light becomes the strike's, with its shadows (`GatherLightning` in `VolumeGatherer.cpp`), also path traced. `VolumeSystem` moves the clock in Play and Simulate and plays the thunder (`Thunder.synth` up to 2.5 km, `DistantThunder.synth` to 15 km) as late as it is far. While it shines it costs about 0.4 ms on the same GPU, and nothing measurable before.

Rays come from the axes of the camera (`CloudRay`), not from two points of `InvViewProj`: that subtraction loses the direction when the camera is kilometers from the origin. The steps follow `VolumeSteps` of the quality level. Cost on an RTX 4070 Laptop, the whole volume pass at 1600 x 900 in High: 0.6 ms with a clear noon to 1.15 ms with near clouds that fill the view; the shadow 0.07 ms, the dome about 0.5 ms when it was updated whole every frame (now its work is split over two).

**GPU particles** (`ParticleSystemComponent` with Simulation = GPU, `UsesGpu`; `SceneRenderer/Particles/GpuParticles`, `raster/particles`). Sprites and models:

1. `ParticleSystem::OnUpdate` only counts time and births (`Gpu.Seconds`, `Gpu.Born`); `GatherParticles` hands them to the first view that draws the emitter in a frame. An emitter nobody draws stands still.
2. Births go around a ring (`Renderer/Particles/ParticleRing.h`, no graphics API, tested), so the CPU knows the slots without reading anything back and only the ones that can hold a living particle are visited.
3. `simulate.comp` (once per frame): births, forces, swirls and collisions. When the light probes or the path tracer built the structures of the scene this frame (`VulkanPathTracer::GetTracedScene`, `shared/traced_scene.glsl`), its `TRACED` variant follows a ray along the way each particle makes, so it meets every surface. Without them it collides with the depth of that view: what is out of the image or behind the first surface does not stop anything.
4. `arrange.comp` (each view): keeps the particles on screen, lights them (`LightAt`, one value per particle) and counts them into 16384 depth bins of equal proportion. `prefix.comp` and `scatter.comp` turn the bins into the draw order. Additive emitters skip the sort.
5. One indirect draw per emitter, the farthest emitter first (emitters are not sorted into each other), at most `kMaxEmitters` per view. The depth is tested and read at the same time for the soft edges.

**Emitters made with nodes** (`Program` of the component, `Renderer/Particles/ParticleProgram.h`): births from a list of places, attractors and vortices, color and size along the life as 64 samples (binding 9, uploaded when the graph runs again), and trails (binding 10): each particle keeps a ring of its last positions, `trail.vert` makes a strip facing the camera out of them, drawn with a second indirect call. `ParticleSystem::ForEachEmitter` goes over both kinds; use it instead of a view of `ParticleSystemComponent`.

The sprites are drawn after the glass and the fog and write no motion vectors. Preview views do not draw them.

**Models** (Mode = Mesh): `DrawGatherer::GatherMeshParticles` adds one `DrawItem` per mesh with a `MeshCrowd`, a range of instances after those of the objects (65536 at most in a view). `PlaceMeshes` (`mesh.comp`) writes their matrices, and those of the last frame for the motion vectors, before the first shadow; from there on they are instances like any other: materials, shadows, picking. They show the particles as the last frame left them. A dead one is a matrix of zeros. Code that draws a `DrawItem` by its own `Model` has to skip those with `Crowd >= 0`.

**Smoke shadow** (`Volumes/SmokeShadowMap`; `CastShadow` of a gas domain or of a sprite emitter that is not additive): a map of 512x512 seen from the sun over the box of all the smoke, 60 m to each side at most. Each layer adds its optical depth, and that times its distance and the square of it; `SmokeShadow` (`shared/smoke_shadow.glsl`, raster and path tracer) makes the shadow at any depth out of the three. It is drawn before the lighting with the gas and the particles of the last frame.

**Lights of particles** (`LightIntensity`, `LightCount`): `TakeSample` copies some particles to the CPU; a frame or two later `GatherParticleLights` moves them on and adds them as lamps without shadow, 256 at most in a view.

Lit sprites are shaded as balls: `arrange.comp` keeps with the light of each particle the direction most of it comes from (`gAirFrom`, `raster/lib/air_light.glsl`), and `sprite.frag` brightens that side and the relief of the noise.

Cost, `particles` of the GPU timer, median of 120 frames in two runs, RTX 4070 Laptop, 1920x1080, all particles on screen and colliding with the depth:

| Particles | GPU |
|---|---|
| 200,000, no antialiasing (native resolution) | 0.60 ms (95 of 100 frames below 0.86) |
| the same, lit | 0.62 ms |
| 200,000, with the DLSS setting of the sandbox project | 0.49 ms |
| 1,000,000, same setting | 2.46 ms |
| about 20,000 with trails of 16 points, same setting | 0.18 ms |

These sprites are 4 to 7 cm at 11 m. Large ones that cover the screen in many layers (thick smoke near the camera) cost by the pixels they cover and were not measured.

**Meshes in pieces.** A broken object is one skinned mesh: `MeshComponent::Pieces` (`MeshPieces`) has the model, a matrix for each piece, the transform to use instead of the entity's and the bounds of all of them. Every renderer asks `DrawnMeshOf` (`Lunex/src/Scene/DrawnMesh.h`) for the model, transform and palette of an entity instead of reading `MeshModel` and the Animator. `MeshPieces::Version` lets the shadow caches keep pieces that lie still.

**Water** (`WaterComponent`; `Renderer/Water/WaterSurface.h`, `SceneRenderer/Water/WaterRenderer`, `DeferredRenderer::RenderWater`). `WaterSystem` leaves the vertices of each water (position, foam, flow, depth) and its look in a `WaterSurface`; both APIs draw that same data without a vertex buffer, with the same code: `assets/shaders/shared/water.glsl` (wind waves in the vertex, then ripples and foam carried by the flow, refraction, absorption by depth and reflection). Each API only supplies eight functions: `waterTraced`, `waterBehind`, `waterGround`, `waterProject`, `waterAway`, `waterNear`, `waterSun`, `waterLit`.

- It reads a copy of the colour and depth of the lit scene (`ViewTargets::SceneDepth`) and writes colour, depth and entity, so whatever comes after (volumes, gas, glass, particles, picking) meets its surface. Lakes go first, then rivers, whose ends fade over them, then jets and spills (closed tubes: `Grid.z` 1).
- With the eye under water, or so near its surface that the near plane crosses it (`WaterAroundEye`), a full screen pass (`INSIDE` in `water.frag`) tints what is seen under the line of the surface, and draws that line.
- **Reflections.** With `TracedReflections` on (main view, Vulkan, raster and path traced), `WaterRenderer` first draws the normals and the depth of the water at the size of those reflections (`REFLECTOR` in `water.frag`), `TracedReflections::Follow` sends one straight ray from each texel and `waterTraced` reads what they found: objects out of the image, fire, smoke, sky and clouds. Without them, or in OpenGL, `WaterReflect` looks for it in the image, over the probes and the sky. Extra cost of the pass, RTX 4070 Laptop, 1920x1080, medians of 200 frames: 0.36 to 0.45 ms in the raster (two runs), 0.7 to 0.9 ms over a path traced image (one run).
- `WaterCaustics` brightens what is under lakes and rivers where the sun comes in, with a pattern of moving lines: it is a look (noise), not the light that the waves really bend. The path tracer has caustics of its own.
- Cost of the pass, RTX 4070 Laptop, 1920x1080, two runs of 200 frames: 0.8 ms with a river in view, 1.15 ms with a lake that fills it, 1.1 ms under water. The simulation is CPU work (KNOWN_LIMITATIONS).

**Shaders of the user** (`.lushader`; `Renderer/Style/`). One GLSL file for both APIs. Its first statement says what it is: `shader lighting;`, `shader post;` (`post hdr`: before tone mapping), `shader surface;` (`surface cutout`: its Alpha is all or nothing, so it is drawn as a solid and has shadows). Values: `uniform float Steps : range(1, 8) = 3;  // help`, `: color` for colours and sRGB images; at most 48 values and 4 textures.

- `ShaderCode` reads the text (kind, values, errors with their line) and gives the GLSL with the names of the user prefixed. `ShaderFiles` keeps the files in use: it reads them again when they change and keeps the last version that compiled. `StyleSource` puts them in the shaders of each API at the marks of the lighting (`shared/style/lighting.glsl`). What a user can call is in `assets/shaders/shared/style/` (`tools.glsl`, `names.glsl`).
- `StyleOf(scene)` gives the renderers a `StyleFrame` with the values packed as `LnxValues[64]` (0 to 15 are of the engine: time, sizes, matrices). Vulkan: bindings 23 to 27 of set 0 and `Passes/StyleEffectPass.cpp`; OpenGL: UBO 12, samplers 20 to 23 and `PostProcess/StylePass.cpp`.
- Light: `light(s, l)` for each light, `ambient(s, around, reflected)`, `finish(s, color)`. It also lights blended materials and water. Two more say how a thing looks once it is lit: `water(w)` puts water together (its light, what is seen through it, what it mirrors, its foam), and `smoke(s)` gives the color and the opacity of gas domains and GPU particles. Under Vulkan the pipelines with the code of the user come from `ScenePipelines::GetStyled`, by part; `PassContext::Style` gives none over a path traced image. Under OpenGL, `StylePass::WaterShader`. Fog, clouds and the particles that the CPU moves keep the light of the engine.
- A surface is a node of a material (`Mat.ShaderFile`, `Codegen/Nodes/CustomNodes.cpp`), so it goes wherever a graph goes, path tracer included. `MaterialAsset::UpdateShaderFiles` makes again, each frame, the materials whose file changed.
- Cost, RTX 4070 Laptop, 1920x1080, three runs of 200 frames: lighting 0.77 ms with the light of the engine, 0.56 with Cartoon; effects 0.04 (Pixel Art, Old Screen), 0.12 (Outline), 0.16 (Comic Dots + Outline), 0.35 (Watercolour).

**Two normals in a shadow** (Vulkan raster). The shadow maps are read with the normal of the face, not with the smoothed one nor that of the relief: `scene/lighting.frag` works it out from the depth (`FaceNormalAt`), blended materials from `dFdx` (`SetFaceNormal`), and `Shade` takes it in `gFaceN`. Where the smoothed normal looks at the sun and the face does not, `FaceShadow` darkens it: the map has only stripes there.

**Relief of node materials.** Nothing in a material graph may use the derivatives of the card directly for a shape: they compare the pixels of a 2x2 block, and an edge comes out dotted. A graph with `UsesDerivatives` runs three times, at the pixel and one to each side, in every renderer (`material_graph/derivatives.glsl`; the raster ones wrap the code with `CompiledGraph::ScreenCode`). What does not feed a derivative is left out by the shader compiler: a wall of bricks that fills 1080p costs 0.003 ms more on an RTX 4070 Laptop.

**Shadows of materials with holes.** Vulkan: a caster whose material uses alpha without blending (`DrawGatherer::AddCasterWithHoles`) goes into the shadow maps with a pipeline that evaluates it (`ScenePipelines::GetGraphCut`, `CUT` in `material/graph_end.glsl`). It does not use the coarse shadow triangles. Its values are part of the key of the cached tiles of local lights. OpenGL: `ShadowSystem` binds the program of the material for them (`GraphRuntime::Mode::Shadow` and `PointShadow`, `opengl/shadow/cutout.glsl`), a draw each; a material that uses the time makes its shadow again each frame, and one that is blended casts none.

**Gas domains** (`GasDomainComponent`, `GasSourceComponent`; `SceneRenderer/Gas/GasSimulation`, `Gather/GasGatherer`, `raster/gas`): fire, smoke and explosions solved in a box of voxels and ray marched. Vulkan only.

- **Two grids over one box** (`Renderer/Gas/GasGrid.h`, tested). Velocity and pressure on the faces of `Cells`; the medium (temperature, fuel, smoke, fuel burnt per second; RGBA16F) in voxels of half their side. `Resolution` is that of the medium along the longest side, times `Quality::GasResolution`; 6 million voxels at most.
- **A step** (1/90 to 1/40 s, two per frame at most, in the first view of the frame; half as often out of the view, or when the domain looks small, `kSmall`; the small ones take turns): list of bricks of 8 voxels with gas; obstacles; curl; velocity (advection, buoyancy, confinement, turbulence, wind); sources; divergence, less where the gas burns (expansion); pressure by a multigrid V cycle that starts from the last one (`pressure.comp`; `faces.comp` says how open each face is at every level); medium by MacCormack with limits, then burning, cooling and fading.
- **Particles and gas.** A source with Shape = Particles feeds the gas along the way of each particle of its GPU emitter: `splat.comp` adds them up in a buffer of integers per cell and puts the bricks they are in on the list of work, `source.comp` reads it. The emitters of a node graph with `Particles Feed Gas` do the same without a source component. The other way around, `GasPull` of an emitter makes `simulate.comp` take the speed of the gas. The gas moves before the particles in a frame, so it reads those of the frame before.
- **Obstacles**: cubes, spheres and cylinders exactly, with their motion; skinned meshes as a cylinder; any other mesh, terrains too, as voxels made in a worker (`Renderer/Gas/GasSolids`), again when it moves. An entity with a Gas Source does not block, nor one with shape keys.
- **Light.** The gas gives off light by its temperature (Planck) as much as it stops it. `glow.comp` averages it in boxes, `light.comp` gathers fire, sun, sky and lamps per cell; both run after a step, or every 8 frames without one. The whole fire is read back as one point light of the scene two frames later (`GatherGasLights`).
- **In rays** (`pathtracer/lib/gas.glsl`, bindings 34 to 36; `GasSimulation::GetTraced`): the path tracer and the traced reflections of the raster march the same grids in mirrors, reflections, behind glass and in bounces, jumping empty bricks (40 points where it is sharp, 12 in blurred light). What the camera sees directly is still drawn by `raster/gas` over the image. The rays see the gas of the last frame, and moving gas keeps a still image from accumulating (`PathTraceInput::GasState`). A fire that is already a light of the scene is counted only by mirror-like rays (`gasFire`). Measured on an RTX 4070 Laptop at 1920x1080, two domains across the view, medians of 200 frames: path traced frame 9.9 ms against 8.8 without them in the rays; a scene without gas costs the same as before (8.6 ms).
- **When it costs nothing**: a domain without gas nor anything that feeds it is not gathered, and its memory goes away after 300 frames. A view takes the 8 nearest of the others.
- **Traps.** Expansion times Fuel is an exponent: over 5 the blast fills the box. A source keeps the time (Speed) of the domain it hangs from; the particles keep that of the scene. Each step takes about 63 descriptor sets: a new pass changes `kSetsPerStep`.
- Design taken from Niagara Fluids (particles that write to the grid), NVIDIA Flow (velocity coarser than density, fuel and burning), Houdini Pyro (order of the solver), GPU Gems 3 chapter 30 (MacCormack) and Dunn, GDC 2015 (bricks and indirect dispatch).
- **Graphs** (`.lusim`, `Lunex/src/Simulation`, tested): a domain with an `Asset` takes its settings, emitters, forces, shock waves and obstacles from a `Sim::Frame`, which `GasSystem` evaluates each frame. Shapes are short programs of signed distances (`Sim::ShapeOp`, 96 for each domain), run by `gas_shapes.glsl`. A panel view simulates when `VulkanRenderView::Simulates` is on.

**Liquids** (a `.lusim` whose graph ends in a Liquid node; `SceneRenderer/Liquid/LiquidSimulation`, `raster/liquid`): free water, honey or lava in a box. Vulkan only.

- **Method**: APIC (Jiang 2015) with pressure on the grid. Drops (64 bytes, 8 in a full cell) leave their speed on the faces (`splat.comp`, integers), `grid.comp` does forces, viscosity (12 implicit Jacobi steps), divergence with a correction of density, and 36 red-black rounds of pressure that start from the last ones; `move.comp` takes the speed back and moves them. One explicit MPM step would have to be some 14 times shorter for a meter of water.
- **Only where there is liquid**: pressure is dispatched over the box of the wet cells (`State.Lo`, `Hi`), and each wet cell keeps what is around it as bits in `Cell.y` (`kAround`; read it with `KindAt`, never raw). Drops alive are listed in `Live`, for drawing.
- **Picture**: distance of the drops as balls, thickness in half size, narrow range filter (Truong and Yuksel 2018), then `surface.frag`: refraction of the scene, absorption (`Clarity`), scattering, foam, reflections; `Crust Time` makes glowing liquids go dark in plates. Solids of the graph are ray marched (`solid.frag`). All inside the rectangle of its box. Over a path traced image too; its rays do not see it.
- **Bodies**: `push.comp` adds up the pressure over each solid, read back a few frames later; `GasSystem` gives it to the rigid bodies once, with a drag towards the speed of the liquid.
- **Traps.** The state buffer is laid out in `liquid_common.glsl` and by offsets in `LiquidSimulation.cpp` (`kDrawArgs`, `kWetArgs`, `kShadowArgs`). Only the sweep writes indirect arguments: another pass that does needs the indirect barrier.
- Cost, `water` of the GPU timer, one run, RTX 4070 Laptop, viewport of 960x418: Dam Break 3.1 ms and 0.8 ms more of sun shadow; Honey 3.0 to 3.9 ms.

Cost of gas, `gas` of the GPU timer, median of three runs, RTX 4070 Laptop, 1920x1080: explosion of 176 in a room with columns that fills the view, 5.3 ms (the whole frame 10.8); campfire of 144 near the camera, 2.3 ms; the sandbox scene FireAndExplosions (five domains at once), 6.7 to 11 ms by view, whole frame 12.2 to 16.4 (one run).

**Volume pass.** The World Volume is computed in a grid fitted to the view (`Volumes/FroxelFog`, `raster/lib/fog_grid.glsl`): columns of 8 pixels (wider above 1080 rows, never more than 135 rows) and slices that end at `distance * (i / slices)^2` along the ray. Four compute steps, `raster/volume/fog_*.comp`:

1. `fog_reach`: distance of the farthest surface of each column. Nothing is computed behind it, no light is taken from there, and the pixels read no column that ends in front of their slice (light would leak through walls).
2. `fog_light`: light toward the viewer per unit of scattering at a point of the cell that changes every frame (a cell and its six neighbours, which step 3 averages, take different sevenths of it). Lights near a cell are taken at a point of their own, by their 1 / distance^2 (`LightAt`, `raster/lib/air_light.glsl`): a phase or a shadow must be read at that same point.
3. `fog_history`: average with the last frame, reprojected and kept within what the cells around show now. The history point is the middle of the cell **in slices**, not in distance: otherwise it creeps along the view. Only views below `kPreviewFirstView` keep a history.
4. `fog_integrate`: light and transmittance from the viewer to the end of each slice, written over the samples of step 2.

`scene/volume.frag` lays it over the HDR image at full resolution (`ApplyFog`). The local volumes are **not** in the grid (their smoke is finer than its cells): with one in the scene, the pass marches them at half resolution as before and reads the grid for the fog in front, between and behind them. The compute steps read set 0, so its bindings 0, 1, 4, 5, 7, 8, 10, 18 and 19 are visible to compute; libraries shared with compute use `PIXEL_POS`, not `gl_FragCoord`.

The ambient light of the air (fog, local volumes, gas, lit particles) comes from the light probes at each point (`AirAmbient(p)`, `raster/lib/air_light.glsl`): the sky counts only where it gets in. Without probes, or out of their grid, it is the blurriest mip of the sky, indoors too: turn the probes on in a scene with fog and rooms.

### Path traced view

Same function; `WantsPathTracing` requires a viewport or camera preview view (ID < 2), post-processing on, and not wireframe-only.

1. `TraceView` -> `VulkanPathTracer::Render` runs, in this order (`PathTracer/Stages/TraceStages.h`): `ReadPreviousFrame`, `BeginTimestamps`, `StartPlan`, `SkinMeshes`, `GatherInstances`, `BuildLights`, `BuildStructures`, `PlanFrame`, `MakeFrameData`, `PlanCaustics`, `UploadFrame`, `WriteDescriptors`, `TracePaths`, `CopyFeedback`, `FilterImage`, `TraversalProbes`, `FinishFrame`.
2. `Passes::PresentTraced` writes HDR, entity IDs and depth in place of the G-buffer and lighting.
3. These raster passes still run: `Transparent` (**only the 2D batches**; glass is traced), `GodRays`, `DepthOfField` (only if the tracer did not resolve the lens), `MotionBlur` (camera motion only), `Bloom`, `SelectionMask`, `Composite` (FXAA included).
4. Skipped: shadow maps, AO, SSGI, SSR, volume pass, TAA, DLSS super resolution.

The depth that the 2D batches are tested against is written by `finishPixel` (`pathtracer/lib/path.glsl`): the first surface at the pixel center, without the surfaces with alpha that the path went through (they are nearer than the distance in the guide image). So a body whose material is transparent to camera rays does not hide the particles behind it. The entity written for picking is still the first surface of any kind. That depth has the traced resolution: with a low `DlssQuality` the edge of a particle behind an object shows steps.

The world volume is lit by `mediumLight` (`pathtracer/lib/medium.glsl`): one light, chosen by what it gives at that point among those near it (below); lights with shadows off light the air through whatever surrounds them, as they do surfaces.

**Punctual lights** (directional, point, spot; box lights are emissive meshes, in the light tree). With 16 lights or fewer every estimate looks at all of them. With more, `LightLists` (`PathTracer/Lights/LightLists.h`, called by `Stages::BuildLights`) lists the ones that can reach each part of the scene (one that moves is listed with some room, so the lists last until it leaves it), and `lightsNear` / `nearLight` (`pathtracer/lib/light_lists.glsl`, binding 29) give those of a point:

- The box that the lights reach is cut in 4 x 4 x 4 cells, again and again where more than 12 local lights overlap (cells of 1 m at least, 512 KB at most). It does not follow the camera: bounces and air use the same lists, and past the box only the directional lights count. It is made again only when a light moves, turns on or off, or its power passes a power of two.
- Directional lights are in every list, first. A list of more than 16 (`LIGHTS_LOOKED`) gives its first 12, the strongest in that cell, and 4 of the others, that stand for all of them (`share`): noise, not bias.
- The diffuse light of the visible surfaces is computed without shadows (`gUnshadowed`), and `rt/direct.rgen` multiplies it by the share of it that arrives. **Both must look at the same lights**: they take them with the number of the pixel in the frame (`gSetU`), not with the one of the sample. In a scene with lists, the lights with shadows off count in full and take none of its rays (4 at most). The product is exact only when the surface reflects each light in proportion to its cosine, which is what `direct.rgen` weighs them by: a coat, grazing light or a translucent surface lit from behind leave a small bias, with few lights as with many.

The raster's clusters (`LightClusters`) cover the view alone, so they cannot serve bounces. `ShaderToRGB` materials (`material/shader_to_rgb.glsl`) still go through every light of the scene.

**Split passes or general path.** `Stages::PlanFrame` decides it every frame (`FramePlan::Split`, `Air`). The split passes (`wavefront/*.comp`, `rt/split_path.rgen`, ...) are the fast ones; `rt/path.rgen` (`lib/trace_path.glsl` with everything in it) costs several times more.

| Frame | Paths |
|---|---|
| No volumes (real time or accumulating) | split |
| Real time (not accumulating) with a World Volume, local volumes or both | split, then `rt/air.rgen` for the air and the smoke in front of what is seen |
| Any volume, image that accumulates (`Progressive`, nothing moves, Lunex filter), or a camera lens with `Denoise` off | general |
| Debug views, no indirect ray tracing | general |

A real-time frame that ends in the general path (a lens without the denoiser in a scene with volumes) says so once in the log (`Path tracer: ... every path goes through the general ray generation shader`).

The air of the World Volume in the split passes, by segment of the path:

- **Camera to the first surface** (or the reach of the air, for the sky): `rt/air.rgen`, once per pixel and frame whatever the samples, after the reservoirs and the direct light (they write the images that it dims). Closed form transmittance, emission and one in-scattering sample (`airSegment`, the estimator of the general path). The transmittance goes to the albedo images, as the tint of glass does, so the filters work on light without fog.
- **From clean glass or a mirror to what is seen in it**: `rt/chain.rgen`, that leaves the light in its way record (`packLight`) for `wavefront/shade.comp`. The distance to the glass travels to `air.rgen` as a negative alpha of the diffuse albedo image (the depth of `finishPixel` skips glass, it is not that distance).
- **Bounces**: the pass that finds where a ray ends (`bounce.comp`, `shade.comp` with `SplitInline`, `hit.rgen`) decides whether the air takes the path before (`airCrossed`). If not, it only dims it; if it does, the path goes to the loop (`rt/split_path.rgen`), that takes the same decision with the same random numbers and scatters it. A record says that its air is counted with `Hit < HIT_UNKNOWN`. So the denser the air, the more paths in the loop (`next` in the benchmark) and the higher the cost.
- **Radiance cache** (`rt/cache.rgen`): its bounces cross the air too, with one scattering at most.

**Local volumes in the split passes.** `volumeSegment` (`lib/medium.glsl`) crosses them in 24 steps, with the light of two points of the smoke, in `air.rgen` for what the camera sees. A bounce that collides with one, or meets one that glows, goes to the loop as with the air. Shadow rays cross them in 8 steps each (`volumeMarch`, `lib/volumes.glsl`). The light that turns several times inside the smoke is an approximation, fitted to converged images: the general path follows it for real, so an image that accumulates changes a little when it stops. Measured with smoke at 0.8 to 2.5 of density against 600 samples per pixel: pale smoke 0.79 to 0.92 of its brightness, dark smoke 0.81 to 0.88, the ground around 1.00; thick smoke that glows gives 0.66 of its own light, and lights thin smoke beside it about half.

The light of a lamp on its way to a surface or to a point of the air is not dimmed by the air in any of the paths. Emissive air sends every bounce to the loop.

`VulkanPathTracer::TraceRasterLight` is a shorter run of the same stages that lights the **raster** view (main view only): light probes and caustic photons, and it leaves the scene ready for the reflections. Its condition (`WantsTracedLight`: view 0, `ProbeGI` or `TracedReflections`, ray tracing) also holds in a running game. The probes forget their light when the view shows another world (`Scene::GetWorld`, the same for the copy that Play makes).

**Traced reflections of the raster** (`TracedReflections` in `PostProcessConfig`, on by default; `Lighting/TracedReflections`, `raster/reflections/*.comp`, `pathtracer/rt/reflection.rgen`, records in `shared/reflection_rays.glsl`). After the lighting of the main view:

1. `rays.comp`: a ray for each 2 x 2 pixels (each pixel of the block in turn), or for each pixel (`TracedReflectionsFullSize`), in the lobe of its surface. None where the screen-space reflections, when `EnableSSR` is on, already found something sharp and sure.
2. `VulkanPathTracer::TraceRasterReflections` follows them with the sets and the pipeline of `TraceRasterLight` of the same frame, through clear glass and mirrors (5 surfaces at most), and lights what they find with the lights of the scene.
3. `shade.comp` adds the ambient light of the light probes there, or the sky with its clouds.
4. `temporal.comp` blends the last frames in, moved as the surface or as what is seen behind it, whichever fits better; `filter.comp` (twice) smooths by roughness; `apply.comp` puts the result in place of the ambient reflection of the lighting pass.

Surfaces rougher than `TracedReflectionRoughness` keep the reflection of the probes. Water, glass and particles do not use them. Cost at 1920 x 1080 on an RTX 4070 Laptop (medians, `ScreenSpace` pass): 2.0 to 2.8 ms in a room of metal balls, a mirror and a glossy floor, 6 to 8.5 ms with a ray per pixel; 2.3 ms in the town of TOLLWORKS; 1.0 to 1.4 ms with DLSS Quality.

## Features by backend

| Feature | OpenGL raster | Vulkan raster | Path tracer |
|---|---|---|---|
| Sun cascades, point / spot shadows | Done | Done | traced |
| Tinted shadows of glass | Done (`ShadowSystem`, `shadow/tint.glsl`) | no: glass casts no shadow | Done (`TintedShadows`) |
| Contact shadows | Done | Done | - |
| Ambient occlusion | material AO maps only | Done (screen space) | traced |
| Emissive meshes as lights | Done (`LightSystem::CollectEmissive`) | Done | Done |
| Image based sky light | Done | Done | Done |
| Node graph sky (World) | no: color or HDRI only | Done (`SkyBaker`) | Done |
| World volume, local volumes | no | Done | Done (participating media) |
| Light probes GI, caustics | no | Done with ray tracing hardware | own GI and caustics |
| SSR, SSGI | Done | Done | traced |
| Traced reflections | no | Done with ray tracing hardware (main view) | traced |
| Blended / transmissive materials | Done (forward pass) | Done | Done |
| Bloom, lens flare, vignette, chromatic aberration | Done | Done | Done (post passes) |
| Eye adaptation, colour grading, post process zones | Done | Done | Done |
| God rays | Done | Done | Done (post pass) |
| Motion blur | Done | Done | camera only |
| Depth of field | no | Done | Done |
| FXAA / TAA | no / no | Done / Done | FXAA; own temporal filter (`FilterTaa`) |
| DLSS | no | super resolution (optional SDK) | ray reconstruction (`Denoiser`) |
| Lunex upscaler (any card) | no | Done (`AntiAliasing` = 4, or 3 where DLSS cannot run) | no: `RenderScale` with its own filter |
| DLSS frame generation | no | Done, compiled games only (optional SDK) | Done, same |
| Skinning | Done | Done | Done (compute) |
| Wireframe, selection outline, grid | Done (editor) | Done | Done (post passes) |
| Sprites, circles, world text, billboard particles | Done | Done | Done (raster overlay) |
| Fire, smoke and explosions (gas domains) | no | Done | Done: drawn over the traced image, and crossed by its rays (mirrors, reflections, bounces, shadow of the sun) |
| Water (lakes, rivers, jets) | Done | Done | drawn over the traced image: not in its light |
| Liquids (`.lusim`) | no | Done | Done: drawn over the traced image; rays do not see them |
| Lighting shader of the user (`RenderStyleComponent`) | Done (no gas nor GPU particles there) | Done | no: it keeps its own light, also what is drawn over it |
| Effects of the user over the image | Done | Done | Done |
| Surface shaders of the user (Shader File node) | Done | Done | Done |
| Shadows with the holes of the material (alpha cut) | Done | Done | Done |
| GPU particles (sprites) | no (the CPU moves 4000 at most) | Done | Done (raster overlay) |
| Mesh particles | Done | Done | Done |
| Mesh levels of detail | shadows only (`ShadowLod`) | camera and shadows, automatic; within the mesh from 4096 triangles on | a whole level for each object |
| Occlusion culling | none | triangle groups only | - |
| GPU instancing | none (one draw per mesh) | equal mesh + material in one draw (cameras and shadows) | meshes share a BLAS |
| Decals | no | Done | Done |
| MSAA under Vulkan, render graph | none | none | none |

**Contact shadows and thin things.** Something is taken to be at most as deep as it is seen wide (`IsDeep` in `vulkan/raster/lib/contact_shadow.glsl`, `ContactIsDeep` in `opengl/lib/contact_shadow.glsl`), so leaves and grass blades cast no thick patches. Settings > Post Processing > Contact Shadows: "Strength", and "Thin Things Are Thin" off for how they were before (`ContactShadowThin` in `PostProcessRenderer.h`).

**2D scene geometry under Vulkan** (sprites, circles, `TextComponent`, billboard particles) is submitted by `SceneRenderSystem::RenderPostLightingRuntime`, which the host must call before `VulkanSceneRenderer::Render`: the editor does it in `ViewportRenderPasses.cpp`, the game in `RuntimeLayer::RenderVulkan`.

## Shaders

Layout: `Lunex-Editor/assets/shaders/README.md`. One error there: OpenGL files have **no `#type` markers**.

- `#include "file"` is relative to the including file; each file goes in once per load; a missing one becomes `#error` (`ShaderSource`, `Lunex/src/Renderer/Shaders/ShaderSource.h`). `ShaderSource::Load` caches text (`ClearCache` forgets it).
- **OpenGL**: one `.glsl` with both stages. The engine inserts `#define VERTEX` or `#define FRAGMENT` (`COMPUTE` for `Shader::CreateCompute`) after `#version`, compiles with shaderc to Vulkan 1.2 SPIR-V, converts back to GLSL with spirv-cross and links (`Lunex/src/RHI/OpenGL/OpenGLRHIShader.cpp`). So the code must be valid Vulkan-style GLSL: explicit `binding` and `location`. SPIR-V cache: `assets/cache/shader/rhi`, keyed by stage source.
- **Vulkan**: one file per stage (`.vert .frag .comp .rgen .rmiss`), shaderc to Vulkan 1.3 (`SceneRenderer/Resources/ShaderModules.cpp`, `PathTracer/Core/TraceShaders.cpp`). Variants are defines. Cache: `assets/cache/spirv`, keyed by expanded source, stage, defines (`SpirvCache.h`). An exported game takes the folder with it (`GameExporter.cpp`), so its players only wait for the driver if the project was path traced once in the editor.
- **Path tracer materials**: every node graph is a hit group compiled by `MaterialPipelineCompiler` on up to six low priority threads. The first time a graph is seen its translation to SPIR-V takes up to five seconds (the driver, tenths). The raster engine draws until the scene has its materials (`VulkanPathTracer::WantsMaterials`, at most two missing); one or two missing are drawn plain. TOLLWORKS' square, 25 graphs never compiled: 13 s (i9-13900H); already compiled: 0.1 s. The base library with invocation reordering (16 to 100 s the first time, or after a change of the shaders of `rt/` and `lib/`) is built on a thread of its own: neither the materials nor the picture wait for it.
- **Noise of the materials**: `lnx_hash33` (`material_graph/noise.glsl`) adds up its angle with `precise` and then takes the `sin()` of the card. Without `precise`, coordinates far from the origin gave another pattern in each stage and API. It is asked for dozens of times by every ray that finds a node material: a sine made of products cost 4 ms of a path traced frame of 22 ms. The patterns were compared at 760 m from the origin on one NVIDIA card (Vulkan raster, OpenGL, path tracer); another brand may draw others.
- Shaders compile at run time; errors go to the log. An exported game packs the shader folder and both caches.

### Add an OpenGL shader

1. `assets/shaders/opengl/<purpose>/x.glsl`: `#version 450 core`, `#ifdef VERTEX ... #endif`, `#ifdef FRAGMENT ... #endif` (model: `opengl/post/ssr.glsl`).
2. `Shader::Create("assets/shaders/opengl/<purpose>/x.glsl")`; parameters through `UniformBuffer::Create(size, binding)`.
3. Call it from the pass in `PostProcessRenderer::Execute` or `DeferredRenderer`. Models: `GodRaysPass.cpp`, `MotionBlurPass.cpp`.

### Add a Vulkan raster pass

1. Shader in `vulkan/raster/post/x.frag` (or the folder of its purpose).
2. `ScenePipelines`: a `VkPipeline` member, built in `ScenePipelines::Create` with `CompileModule(RasterShaderSource("post/x.frag"), ...)` and `CreatePipeline(PipelineDesc)`; `DestroyModule` afterwards.
3. Images it needs: `ViewTargets` (add an `Ensure...` like `EnsureBlur`).
4. `Passes::X(PassContext&)` in a file of `SceneRenderer/Passes`, declared in `ScenePasses.h`. Return early when the setting is off, `!view.PostProcess` or the pipeline is null. Leave images in the layout the next pass expects. `GodRaysPass.cpp` is a complete model (`PostSet`, `PushPost`, `DrawFullscreen`).
5. Call it from `VulkanSceneRenderer::Render`; decide what happens on traced views.
6. Timing: it falls in the group of the next `timer.Mark`. A new group needs `RasterPass`, its name in `GpuTimer.h` and `Statistics::kPassGroups`.
7. New source file: add it, then run premake.

### Add a path tracer shader or stage

1. Shader under `vulkan/pathtracer/<purpose>/`; include `lib/` files.
2. Compute: a member and a `compute("folder/x.comp", "pt_x.comp", Layout)` line in `TracerPipelines::CreatePipelines` (`PathTracer/Pipelines/TracerPipelines.cpp`). Ray generation and miss: the module list of `RayTracingLibraries.cpp` and the shader binding table. Material hit groups: `MaterialPipelineCompiler.cpp`.
3. A new resource: set 0 layout in `TracerPipelines.cpp`, its write in `Stages::WriteDescriptors`, its declaration in `lib/common.glsl`.
4. Record it from a function in `PathTracer/Stages`, with `ShaderBarrier` between writers and readers; declare it in `TraceStages.h`.
5. If it changes the image, make the accumulation reset (`Stages::LightingState`).

### Add a post-process setting

1. Field with its default in `PostProcessConfig` (`Lunex/src/Renderer/PostProcess/PostProcessRenderer.h`) **and** in `LNX_POST_PROCESS_FIELDS` below it. That alone saves it in the project and exposes it to scripts (`PostProcessPreferences.<Name>`), build profiles and benchmarks.
2. Widget: `Lunex-Editor/src/Panels/Settings/Pages/Render/` (shown for both engines) or `Pages/Raster/EffectsSections.cpp`.
3. Use it in both backends, from `PostProcessRenderer::ForView()`. To let a zone change it, add a line to `Build` in `Lunex/src/Renderer/PostProcess/PostProcessZones.cpp`: the inspector, scripts and blueprints follow. If the tracer should honour it, check the path traced branch too.

A path tracer setting goes in `PathTracerConfig` **and** `LNX_PATH_TRACER_FIELDS` (`Lunex/src/Renderer/Pipeline/PathTracerConfig.h`), UI in `Pages/PathTracerPage.cpp`.

## Material graphs on the GPU

`MaterialGraph::Compile` (`Lunex/src/Assets/Materials/MaterialGraphCompiler.cpp`, emitters in `Codegen/`) produces `CompiledGraph`: GLSL with `lnx_evaluate_graph()`, parameters, textures (at most `kMaxGraphTextures` = 12) and flags (`Forward`, `Blended`, `UsesAlpha`, `Transmissive`...). Node functions: `assets/shaders/material_graph/`. Changing a value only updates parameters; changing the topology changes `CodeHash`.

| Backend | How the code becomes a shader | While it compiles / if it fails |
|---|---|---|
| OpenGL | replaces `// @LNX_GRAPH_CODE@` in `opengl/deferred/geometry.glsl` or `opengl/forward/mesh.glsl` (`BuildShaderSource`); materials with the same code share the program | on the main thread, while the scene loads for the materials it has (`DeferredRenderer::PrepareMaterials`); on failure the source goes to `Cache/FailedMaterialShader.glsl`, opaque meshes use the classic shader, forward ones are not drawn |
| Vulkan raster | `material/graph_begin.glsl` + code + `graph_end.glsl`, define `FORWARD` (`ScenePipelines::GetGraph`) | on the main thread; on failure the classic pipeline |
| Path tracer | `pathtracer/material/graph_begin.glsl` + code + `hit_main.glsl` | worker thread (`MaterialPipelineCompiler`); the classic hit group until linked |

Previews and the sky use `preview_*` and `world_*` pairs in `vulkan/raster/material/`. A new global a graph reads must be declared in every one of these wrappers. Asset side: [Asset pipeline](ASSET_PIPELINE.md).

## Conventions

- **Depth**: GLM's OpenGL clip space, z in -1..1, in both APIs. Vulkan pipelines with `PipelineDesc::ClipControl` use the extension `VK_EXT_DEPTH_CLIP_CONTROL_EXTENSION_NAME`; shaders that rebuild positions receive the `ClipControl` flag. A GPU without the extension has no projection fix (Unverified what it shows).
- **Viewport**: positive height in Vulkan too (`SetViewport` in `PassContext.cpp`), so images are stored like OpenGL's: row 0 is the bottom.
- **Winding**: counter-clockwise front faces in OpenGL, declared `VK_FRONT_FACE_CLOCKWISE` in Vulkan. Meshes are drawn double sided by default in both; culling is used for blended glass (two draws, front then back faces culled).
- **Matrices**: glm, column-major, `proj * view * model * position`.
- **Colour**: lighting is linear in RGBA16F; tone mapping and gamma happen in the composite; color textures are loaded as sRGB formats (`TextureLibrary::Load(path, true)`), data textures are not.
- **Textures** are flipped vertically on load (`Texture2D::DecodeFromFile`).
- **OpenGL uniform bindings**: camera 0, transform 1, material 2, post-process control 6 (`DeferredRenderer::Init`).
- **Vulkan raster sets**: 0 frame data, lights, environment, shadows (`raster/lib/frame.glsl`); 1 material textures, or the G-buffer in the lighting pass; 2 graph parameters (dynamic offset).
- **Path tracer sets**: 0 per view and frame slot (`lib/common.glsl`); 1 bindless textures.
- **C++ and GLSL structs must match by hand**: `SceneRenderer/SceneGpuTypes.h` (`FrameUBO`, `GPULight`, `GPUMaterial`, `PushData`...) and `PathTracer/TraceGpuTypes.h` (`GPUFrame`, `GPUInstance`..., scalar layout). Change both sides in one commit; keep the `static_assert` sizes.

## GPU lifetime under Vulkan

`Lunex/src/RHI/Vulkan/VulkanContext.h`. `kFramesInFlight` = 2. All recording is on the main thread, between `BeginFrame` and `EndFrame`.

| Need | Use |
|---|---|
| destroy something a recorded frame may use | `DeferDelete` (thread safe). `VulkanTexture2D` and `GpuBuffer` already do it; raw pipelines, sets and views are your job |
| upload without waiting | `QueueUpload`: submitted before the next frame's commands |
| work whose result is needed now | `ImmediateSubmit`: stalls the CPU. Never call `QueueUpload` or `ImmediateSubmit` inside its lambda (same mutex) |
| destroy everything now | `WaitIdle` first |

Rules:

- **Video memory**: `VulkanContext::Allocate(requirements, properties, MemoryUse)`: say what it is for, the Stats panel and the `vm_*` columns of a path traced benchmark add it up (`GetVideoMemoryReport`). Empty blocks go back to the driver. Past the budget the card does not fail: it moves memory over the bus and a frame takes seconds, so look at `vm_*` before blaming a shader.
- **A `Texture2D` may change its image between frames** (`TextureStreaming::Update`, right after `BeginFrame`): take `GetRHITexture()` every frame, key what depends on the image by `GetSerial()` and what depends only on its contents by `GetContentSerial()`. Who draws a texture without `ToVulkan` or `GetRendererID` calls `NoteUse()`, or it counts as hidden.
- Write only descriptor sets and host buffers of the **current frame slot** (`GetFrameIndex`), or newly allocated ones. Never update a set a frame in flight uses; the bindless set 1 of the tracer is the exception (update-after-bind).
- `FrameResources::Pool` is reset at each `Render` of its view: do not render the same view ID twice in one frame. Previews take their own slots (`RenderPreview`, `kPreviewSlots` = 12 per frame).
- Cache sets by `VulkanTexture2D::GetSerial`, not by view handle: drivers reuse handles (`MaterialDescriptorCache::Get`).
- Image layouts are tracked when recorded: use `Transition`; after a manual barrier call `SetTrackedLayout`.

## Settings

| Struct | Project section | Also |
|---|---|---|
| `PostProcessConfig` (used by both APIs) | `PostProcessPreferences` | |
| `PathTracerConfig` inside it | `PostProcessPreferences.PathTracer` | versioned (`kVersion` = 2); a file without `Version` gets old defaults upgraded; `DebugView` is not restored |
| `RenderOptions` (with `VirtualGeometry`, `VoxelFoliage`), frustum culling (OpenGL) | `Rendering` | |
| `QualityConfig` (used by both APIs) | `Quality` | factors over the values of the others: see below |
| `ShadowConfig` (`ShadowSystem::GetConfig`) | saved in the **scene** file, `GlobalShadows` | `SceneSettingsSerializer.cpp`, versioned: without `Version` the old default distance (200) becomes 100 |

- Sections are registered in `Lunex/src/Project/Settings/EngineSettings.cpp` (`EngineSettings::RegisterSections`).
- Scripts and build profiles reach any option by path, `Section.Field` (`SettingsAccess`; see [API reference](API_REFERENCE.md)).
- `ShadowConfig` under Vulkan: the switch, `DirectionalResolution` (of a cascade), `CSMCascadeCount` (up to 4), `CSMSplitLambda`, `MaxShadowDistance` and `SpotResolution` (largest tile of a spot or of a side of a point light). The filter, bias, tint and `PointResolution` only affect OpenGL; the settings page hides them under Vulkan.

### Quality levels

`Lunex/src/Renderer/Quality.h`. `QualityConfig` multiplies what the scene and the project ask for; it turns nothing on or off, and 1 in every factor (High) draws the authored values. `Low`, `Medium`, `High` and `Ultra` fill the factors; other values are `Custom`.

| Factor | What it multiplies |
|---|---|
| `ShadowResolution`, `ShadowDistance` | shadow maps and the reach of the sun's (`Quality::Shadows`, both APIs) |
| `VolumeSteps` | slices of the raster fog grid (`FroxelFog::kSlices` = 64, Vulkan); the smoke of local volumes does not change |
| `LightProbes` | `ProbeRays` and `ProbeBudget` (Vulkan) |
| `EffectSamples` | `SSRMaxSteps`, `SSGIRays`, `MotionBlurSamples`, `GodRaysSamples` (both APIs); under 1, also how rough a surface can be to send traced reflections |
| `TracedResolution` | `RenderScale` and `MovingScale` of the path tracer. With ray reconstruction, `Quality::UpscaleMode` picks a mode of less resolution than `DlssQuality` when the factor asks for it, never one of more |
| `RasterResolution` | the mode of the raster upscaler (`AntiAliasing` 3 or 4), chosen the same way. Without an upscaler it does nothing |
| `GasResolution` | voxels along a side of the gas domains (Vulkan): 0.6 Low, 0.8 Medium, 1 High, 1.25 Ultra |
| `Detail` | the levels of detail of the meshes (Vulkan raster): the error allowed on screen is `1 / Detail` pixels (0.4 Low, 0.7 Medium, 1 High, 2 Ultra). 0 turns them and the triangle groups off, for the camera and the shadows |

- Editor: Settings > Render > Quality. Game: `settings.SetText("Quality.Level", "Low")` or the `options` service (saved for the player). Build profile: override `Quality.Level = Low`. Benchmark scripts: `Post: {QualityLevel: 0}` or a factor by name.
- A new cost knob takes a factor where it is read (`Quality::Scaled`), never by writing the authored value.
- A game that lets the player go back to the project's quality needs a project at one of the levels: `Custom` has no name to go back to.

## Measure and debug

- CPU: `ProfileScope` / `FrameProfiler` (`Lunex/src/Core/FrameProfiler.h`). Its GPU timers are OpenGL queries and must not nest.
- Vulkan GPU time per pass group: `VulkanSceneRenderer::Statistics::PassMs` (`PassName`); tracer: `VulkanPathTracer::GetStatistics`; OpenGL: `DeferredRenderer::GetStats`.
- Repeatable runs: `LUNEX_BENCHMARK`, `LUNEX_SOAK`. Validation: `LUNEX_VULKAN_VALIDATION=1`. Both in [Build and test](BUILD_AND_TEST.md).
- There are no automated rendering tests.

## Checklist for a rendering change

1. OpenGL deferred **and** forward (camera and material previews use forward).
2. Vulkan raster, with validation on; resize the viewport and switch scenes (lifetime bugs show there).
3. Path traced view: does the pass run, is it skipped on purpose, does accumulation reset?
4. Skinned meshes, a node graph material (opaque, alpha cut, glass), mesh particles.
5. Editor previews: camera preview, material preview, node previews, thumbnails; entity picking still works.
6. Runtime and exported game: the editor records things the runtime may not (2D scene geometry was missing from games for that reason).
7. Setting added: in the field macro, default off unless old projects should change.
8. Say which backends were run and which were only compiled.
