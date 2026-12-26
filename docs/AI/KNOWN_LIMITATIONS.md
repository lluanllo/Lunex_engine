# Known limitations

What does not work, is missing, or has never been tried. Read it before claiming that something works, before designing around a feature, and when a behaviour looks like a bug.

Checked against commit `aea176a` (2026-12-22). Every entry was confirmed in the source unless it says otherwise. Remove an entry in the same change that fixes it.

## Traps that cost the most time

| Trap | Where | What to do |
|---|---|---|
| A parent with a non-uniform scale shears a turned child, and a body, a gizmo or a reparented entity can only keep position, angles and scale: those lose the shear | `Scene::GetWorldPose`, `Scene::SetWorldTransform` in `Lunex/src/Scene/Scene.cpp` | Scale the mesh, not the entity others hang from |
| Destroying a parent leaves its children alive, with the ID of a parent that is gone: their local transform becomes their world one | `Scene::DestroyEntity` | Destroy or reparent the children first. The editor (`Lunex-Editor/src/Editor/Entities/EntityOperations.cpp`) and the blueprint node Destroy Entity (`Lunex/src/Scene/Systems/BlueprintSystem.cpp`) do; `net.Despawn` of an entity without a Network Object does not (`Lunex/src/Network/NetSession.cpp`) |
| The C++ scripts of an entity created during play start at the **next script update**, not when it is created | `ScriptingEngine::StartPending` in `Lunex/src/Scripting/ScriptingEngine.cpp` | Do not expect their `Start` to have run right after `net.Spawn`, `scene.Duplicate` or `scene.Instantiate`. Each one loads its own copy of the DLL |
| `OnDetach` of the layers does not run at exit | `LayerStack::~LayerStack` in `Lunex/src/Core/LayerStack.cpp` | Clean up in destructors |
| A header a script includes rebuilds it only when it is found next to the file that includes it or in the `Scripts` folder, with `#include "..."` | `NewestSourceTime` in `Lunex/src/Scripting/ScriptDependencies.cpp` | Include game headers by a path relative to one of the two |
| Scene systems with the same priority run in no guaranteed order | `std::sort` in `Scene::InitializeSystems` | Give a system that depends on another a different priority |

## Reproducible defects

| Defect | How to see it | Cause |
|---|---|---|
| **Saving a project without `Assets/Scenes/SampleScene.lunex` creates it again and makes it the start scene** | Delete or rename that scene, choose another start scene, save the project | `ProjectManager::CreateDefaultScene` in `Lunex/src/Project/ProjectManager.cpp`, called on every save |
| Values given to a node material of one entity (`material.SetParameter`, graph overrides) are not in the saved scene | Save and open it again | the `MaterialComponent` serializer in `Lunex/src/Scene/Serialization/RenderComponentSerializers.cpp` writes six flat values only |
| Save Project As copies no assets | The new folder has empty standard folders and a sample scene | `ProjectController::SaveAs` in `Lunex-Editor/src/Editor/Project/ProjectController.cpp` |
| A scene without a sky is lit differently by each API: an object the light barely reaches is much darker in Vulkan (run 2026-12-22) | Run a new project with `--vulkan` and with `--opengl` | not investigated; the ambient light without an environment differs |
| A chain of an armature whose bones stretch can shear between two stretched, bent bones | Stretch two bones in a row with the rig solver and look at the skin between them | a pose keeps position, rotation and scale per bone (`Lunex/src/Animation/Rig/IKSolver.cpp`), which cannot hold a shear |
| Cloth, particles and other systems that run before 360 see what goes with a bone where it was the frame before; a dynamic body with a Bone Attachment fights with it | Hang a cloth from a hand | `BoneAttachmentSystem` runs after the clip and the ragdoll (`Lunex/src/Scene/Systems/BoneAttachmentSystem.h`). Use a kinematic body or none |
| Materials with cut-out transparency (alpha mask) cast the shadow of the whole triangle under OpenGL | A leaf or fence texture in the sun; Vulkan and the path tracer are right | the shadow pass does not look at the material (`Lunex-Editor/assets/shaders/opengl/shadow/depth.glsl`) |

The ones without a date were found by reading the code.

## Declared but not implemented

- Binary scenes: `SceneSerializer::SerializeRuntime` and `SceneSerializer::DeserializeRuntime` do nothing.
- Save games (`.lusave`) have a `Version` that nothing checks: one saved before scene format 3 puts children of turned or scaled parents in the wrong place.
- `ISceneSystem::OnLateUpdate` is never called. `OnFixedUpdate` is called only by `PhysicsSystem2D` on itself.
- The pause mode is a flag of the scene: `Scene::GetMode` never returns `Paused`.
- OpenGL RHI (`Lunex/src/RHI/OpenGL`): `CopyTexture`, `CopyBufferToTexture`, `CopyTextureToBuffer`, `CreatePipeline`, `CreateFence` and shaders created from stages are empty or return null.
- RHI under Vulkan: only textures are native. Everything else inherits the OpenGL classes, whose GL calls do nothing (`Lunex/src/RHI/Vulkan/VulkanDevice.h`). New Vulkan code does not go through the RHI.
- `SkyboxRenderer::RenderSolidColor` is empty.
- Text in the physics debug drawer (`Lunex/src/Physics/Debug/PhysicsDebugDrawer.cpp`).

## Missing features

- **Shadows under Vulkan.** The filter, bias and tint of the scene's shadow settings only affect OpenGL (the settings page hides them), and glass casts no shadow at all in the raster renderer (`CastsOpaqueShadow` in `Lunex/src/Renderer/Vulkan/SceneRenderer/Gather/DrawGatherer.cpp`).
- **Sky under OpenGL.** The sky made with World nodes, the volumes and the volumetric clouds are drawn only by Vulkan. Of a Day Night Sky, OpenGL shows an average color and the light of its sun and moon.
- **Day Night Sky.** One per scene, seen from the ground: the air does not change with the height of the camera, and far objects get no haze from it (use the World Volume). The inputs of the node, and those of Volumetric Clouds, are values: a node plugged into one is ignored. The path tracer starts again every time the light of the sky is baked, so with the time running its image stays noisy without a denoiser. No eclipses, no planets, the stars are not the real constellations.
- **Volumetric clouds.** One layer. Not in reflections, light probes or the ambient light. The path tracer shows them but its surfaces get no shadow from them. No lightning, no painted weather map. The sky behind them (`Mat.SkyTexture`) is a gradient, not a physical atmosphere.
- **Depth far away.** The depth buffer is not reversed: with a near plane of 0.05, surfaces some kilometers away are tens of meters off, and effects that read their position (cloud shadow) show lines. Raise the near plane in scenes seen from high up.
- **Scale.** Vulkan raster draws equal meshes with equal materials in one call (blended surfaces and the editor's overlays, one by one); OpenGL still makes one call per mesh and shadow cascade. Automatic levels of detail for the camera on Vulkan only (OpenGL has just the one for shadows, `Lunex/src/Renderer/Shadows/ShadowLod.h`); they are built in the background at every start and dynamic meshes have none. Static meshes from 4096 triangles on are drawn by [triangle groups](RENDERING_GUIDE.md) (Vulkan raster): all of a mesh is in video memory (nothing is streamed; about 24 bytes of groups per triangle on top of it), triangles smaller than a pixel go through the hardware like the rest, and reading a `.glb` of millions of triangles still takes seconds. Occlusion culling only for them. An exported game does not carry `Cache/Geometry`: it builds the groups again the first time, in the background. The raster fog lives in a grid of the view (8-pixel columns, 64 slices at High): halos and beams thinner than a cell come out softer than in the path tracer. `LoadScene` without `PreloadScene` before it reads the scene in one frame, with nothing drawn meanwhile; with it, what is left for the change is in [Changing scenes](ECS_GUIDE.md#changing-scenes).
- **Rendering.** No decals. No render graph, no MSAA under Vulkan. The OpenGL renderer has no TAA, FXAA, DLSS, probes, volumes, depth of field or ambient occlusion pass. The path tracer needs Vulkan and ray tracing hardware. The cost of its World Volume in real time grows with the density (thin fog a sixth more; dense fog, up to three times at 4 samples per pixel); any volume while a still image accumulates sends every path through the general shader, several times slower. In real time the light that bounces inside the smoke of a local volume is approximated: pale and dark smoke are 10 to 20 % darker than the converged image, and thick smoke that glows a third. Where more than 16 punctual lights reach the same place it looks at 16 of them per estimate (12 fixed, 4 at random): more noise there; a crowd of moving lights remakes its lists every frame (0.3 ms of CPU with 120 lights, 8 ms with 1000 within 50 m). See the feature table in the [Rendering guide](RENDERING_GUIDE.md).
- **Lunex upscaler** (Vulkan raster). While the camera moves, lines thinner than a drawn pixel break up in the Performance modes, and the edge of fast characters is softer than with DLSS. Shader: `Lunex-Editor/assets/shaders/vulkan/raster/post/upscale_temporal.frag`.
- **Particles made with nodes**. Trails, attractors and vortices need Vulkan; on OpenGL the CPU moves the rest. A graph with Scene Time sends its whole program again every frame it runs (not measured). Attractors and vortices of an emitter that is instanced act at the first instance only. While editing, an effect that ends starts again by itself. Not tested: Play and Stop from scripts and blueprints on a node effect, "Play On Start" off, and an exported game.
- **Gas domains.** Vulkan only: OpenGL draws nothing. The gas shades the sun but not the lamps, and has no fog in front; the path tracer draws it over its image, without its light bouncing. Its fire lights the scene as one point light. No waves of pressure: an explosion pushes no rigid body. A mesh that moves and is not a cube, sphere or cylinder is voxelized again in a worker each time (its wall comes a few frames late), and one that changes its shape (soft body, cloth, shape keys) pushes nothing. Two domains do not exchange gas. A view shows 8 at once.  Not tested: an exported game, AMD and Intel cards.
- **GPU particles** (`ParticleSystemComponent`, Simulation = GPU). Sprites and models, on Vulkan (path traced views show neither the models nor the light of the particles); on OpenGL the CPU moves 4000 at most without collisions with the scene, swirls, light, soft edges or texture sheets. Measured at 1080p on an RTX 4070 Laptop (medians of two runs, all else equal): the shadow of 0.04 ms, collisions with rays and the light of particles under 0.02 ms each. Models cost what their triangles do, once in the image and once in each cascade of the sun: 1500 pieces of a mesh of 11 thousand triangles 7.9 ms, 20 thousand of them 80 ms. All the models of an emitter share one level of detail, chosen by the distance to it: use small meshes for debris. Without ray tracing hardware, or with the light probes off, they collide only with what the camera sees. One light value per sprite, no fog over them, no motion vectors (TAA and DLSS may smear the fast ones). The smoke shadow is that of the sun only, not of lamps. Models: 65536 in a view, all with the same material and the level of detail of the nearest place of the emitter; they do not collide with each other, have no selection outline nor wireframe, and the path traced view and the light probes do not see them. Emitters are sorted whole, not particle by particle between them. Not in the path tracer's light or reflections: drawn over its image.
- **Curves and routes.** The points of a Curve are edited as numbers in the inspector (no dragging in the viewport, no snap to the ground). Only a `Move To` of a behavior tree holds a Route by itself: scripts that move the entity and cinematics need `route.Pause`. A Nav Agent follows the curve on the navigation mesh, so it goes around what is on it and leaves the curve there; a Character Controller without one walks straight at it and stays behind what blocks it. A stop's animation on an animator without a graph replaces the clip until the wait ends (and is not put back after being interrupted). The place on the route is not saved in saved games.
- **Destruction.** Measured on an i9-13900H: a wall of 500 pieces costs 0.6 to 1.1 ms in each physics step while it is hit and holed; all of its pieces loose at once, up to 8 ms for some 3 seconds, then 1.2 ms once the heap sleeps (something that rolls on it keeps it awake). One level of pieces (a piece does not break again), 500 in one object. Cut at the start, not around the hit. Skinned meshes break in their rest pose. What stands on another breakable object keeps standing when that one falls. The gas no longer goes around an object once it broke. Its state is neither saved in saved games nor sent over the network.
- **Soft bodies.** On the CPU. Measured on an i9-13900H, one ball per physics step: 117 cells 0.3 ms, 408 cells 0.8 ms, 1136 cells 2.1 ms; the sandbox scene `SoftBodies` (11 of them, a cloth and a character) some 3.7 ms. Those that touch each other are solved together on one worker. Their skin is points, so something sharper than the distance between two of them can go in; they do not fold over themselves without going through. A very light one under something hundreds of times heavier gives way more than it should: raise Substeps. Foam (Keeps Volume 0) still widens a little: below a Poisson ratio of 0.35 it would stay crushed. A thin object gets a single cell across at a low Detail and bends coarsely. Their shape is not sent over the network, and constraints cannot be tied to them (use Attached). Not tried: saved games.
- **Water.** Simulated on the CPU: on an i9-13900H a physics step costs 0.5 ms for a river of 4096 cells and 1.7 for one of 16,384 (lakes 0.1 and 1.2 ms); one takes 40,000 cells at most and larger water gets larger cells. It is a surface with one height per place: it does not break over itself, fall off an edge as a sheet, fill a room or run where there is no lake, river or jet. Jets fly free: they do not follow a curve. Two waters do not feed each other; a river only fades over the lake it ends in. Under water the view changes all at once, not at the line of the surface. No caustics of its own, and in path traced views it is drawn over the image, without its light. 16 in a view. Its waves are neither saved in saved games nor sent over the network. There are no sources, obstacles or fields for it in geometry nodes.
- **Force fields.** 16 act on particles and 8 on each gas domain; the rest are ignored there. Walls shelter bodies, cloth and soft bodies (one ray to the middle of each), not particles nor smoke. A body is pushed as the box around it, so a plate and a grid of the same size feel the same wind. Jets of water, characters and 2D physics do not feel them. A vortex holds what it turns, so that it goes round instead of being thrown out: that is not how real air works. Measured on an i9-13900H and an RTX 4070 Laptop: 400 bodies in a wind, under 0.1 ms of CPU; 200,000 particles, 0.34 ms of GPU with one field and 0.46 with eight.
- **Snow and sand.** One height per place: no caves, no snow under a table that is in it, and what is buried is covered but does not float up. Loose grains are only the dust that flies. How much each preset holds was adjusted by eye, not taken from measurements of soil. Cells are 6 cm unless changed (2 at least), so a foot print is two cells wide and five long; over a million of them (`LooseField::kMaxCells`: 61 x 61 m at 6 cm) they grow. Agents walk on the hard ground under it. The wind does not carry it. Soft bodies and cloth rest on its surface without sinking. Neither saved in saved games nor sent over the network. Measured on an i9-13900H and an RTX 4070 Laptop, 1920x1080, three runs of 200 frames: 40 x 40 m with 20 characters and 30 boxes on it, 8.9 ms of GPU against 4.9 without it (2 ms of them shadows) and 1.5 ms of CPU for drawing against 0.7; the simulation, 0.01 to 0.2 ms in a field of 8 x 6 m with five boxes, and 5.4 ms if a field of 512 x 512 cells were all moving at once; at rest it costs nothing.
- **Joints.** A rope is a limit of distance: nothing is drawn in the game. The two ends of a rope are the anchor and the origin of the other object.

- **Shaders of the user.** A lighting shader does not reach water, gas, particles or fog, nor the path tracer (which does show surfaces and effects). Eight effects at most, 48 values and 4 images for each file; no `#include`, no compute, no geometry moved by a surface. Blended surfaces have no outline and cast no shadow under Vulkan (use `shader surface cutout;`). Colours are used as they are written. An outline follows the resolution before upscaling: with an upscaler it looks a little jagged.
- **2D physics.** No collision layers, queries or contact events for scripts.
- **Networking.** No client prediction with input replay, and no relay when both routers use symmetric NAT.
- **Scripts.** A script reloaded while the editor plays runs `Start` again and keeps only its public variables and those of `KeepVar`: a script whose `Start` changes the scene begins again unless it asks `IsReloading()`. The runtime does not reload. No generic access to the fields of any component: only what each API covers. There is no C# (the README says there is).
- **Editor.** The unsaved-changes question and the autosave cover the scene only, not the documents of the asset editors. References between pasted entities follow the copies only for generated (long) IDs.
- **Export.** Only for the system the editor runs on.
- **Assets.** A material file changed outside the editor is not reloaded (`MaterialRegistry::Update` has no caller). Images `.exr`, `.ktx`, `.ktx2` are not decoded. `AssetRegistry`, `AssetManager` and `AssetLoader` are initialized but nothing loads through them. Textures and prefabs are not part of the unified asset system (`Lunex/src/Core/Lunex.h` says "coming soon"); they have their own code.
- **Linked prefabs.** Nested prefabs are not followed: a prefab made from an entity holding linked copies stores plain entities, and a linked copy placed under another one is left alone by it. An entity moved out of its copy counts as deleted from it. Applying only one change keeps sequences whole (a list is one value). There is no prefab editor: a file is changed through "Apply" or by making it again. Undo after "Apply" restores the scene, not the file, so the copies follow the file again at the next save. A change made to a file on disk appears in the open scene at the next save or load. Runtime spawns are unlinked. Prefabs older than format 3 are placed unlinked until saved again. An entity of the user that hung from one the prefab removed keeps its local transform under the new parent. A save that records new changes adds an undo entry.
- **What a floor or a wall is made of** (steps, and `Surface` of a raycast) is known for each triangle only with a Mesh Collider that uses the mesh of its entity and the materials of its submeshes (`FootstepSystem::SurfaceAt`). With a box or a hull it is one per object, the first of its materials that says one. Overlaps (`OverlapSphere`...) do not say it for each triangle either.
- **Instrumentation.** `LNX_PROFILE_SCOPE` and its relatives are compiled out (`LNX_PROFILE` is 0 in `Lunex/src/Debug/Instrumentor.h`). Use `ProfileScope` and `FrameProfiler`.

## Platforms

| | Windows | Linux |
|---|---|---|
| Engine and runtime | Done | Done: tried only in CI, with software OpenGL |
| Editor | Done | Not ported |
| Vulkan | Done | builds, never run |
| Crash dumps | Done | none |
| Git integration | Done | "not supported on this system" |
| AAC, WMA, Opus and other formats decoded by Media Foundation | Done | not decoded |
| DLSS, frame generation, Wwise | optional | disabled |

macOS, 32-bit, iOS and Android stop with an error at compile time (`Lunex/src/Core/PlatformDetection.h`).

## Never verified

- Two machines playing over a real network; NAT punch-through on real routers.
- A physical gamepad.
- Wwise: its code has never been compiled here.
- A real Linux desktop with a GPU.
- How the audio sounds: tests measure voices and clocks.
- Automated tests cover animation maths, inverse kinematics, interface layout, the network protocol, collider offsets, capsule casts and the pairs of hit boxes only. Rendering, the rest of the physics, the ECS, serialization, assets, blueprints and the editor have none in the repository.

## Outdated documents

They are kept in the repository folder but describe the engine of 2025, or things that never existed. Do not use them as evidence.

| Document | Wrong about |
|---|---|
| `README.md` | C# scripting through Mono, OpenGL only |
| `RENDER_ARCHITECTURE_SUMMARY.md`, `MIGRATION_COMPLETE_REPORT.md` | a render graph and an RHI that Vulkan implements |
| `BUILD_INSTRUCTIONS.md`, `COMPILATION_*.md`, `*_FIXES_*.md` | a migration with a "bridge mode" that is gone |
| `Lunex/docs/HOW_TO_ENABLE_RHI_BRIDGE.md`, `Lunex/docs/RENDERER3D_MIGRATION.md` | the same bridge |
| `Lunex/docs/ANIMATION_SYSTEM_MANUAL.md` | animation before graphs, rigs and actions |
| `Lunex-Editor/assets/shaders/README.md` | says OpenGL shaders use "#type" markers; the code defines `VERTEX`, `FRAGMENT` or `COMPUTE` |
