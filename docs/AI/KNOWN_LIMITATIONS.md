# Known limitations

What does not work, is missing, or has never been tried. Read it before claiming that something works, before designing around a feature, and when a behaviour looks like a bug.

Checked against commit `aea176a` (2026-12-22). Every entry was confirmed in the source unless it says otherwise. Remove an entry in the same change that fixes it.

## Traps that cost the most time

| Trap | Where | What to do |
|---|---|---|
| A parent with a non-uniform scale shears a turned child, and a body, a gizmo or a reparented entity can only keep position, angles and scale: those lose the shear | `Scene::GetWorldPose`, `Scene::SetWorldTransform` in `Lunex/src/Scene/Scene.cpp` | Scale the mesh, not the entity others hang from |
| **`LNX_CORE_ASSERT` and `LNX_ASSERT` never run**, Debug included: `Lunex/src/Core/Core.h` tests `LNX_DEBUG`, `premake5.lua` defines `LN_DEBUG` | `Lunex/src/Core/Core.h` | Validate with real code; an assert in the source is only a comment |
| Destroying a parent leaves its children alive, with the ID of a parent that is gone: their local transform becomes their world one | `Scene::DestroyEntity` | Destroy or reparent the children first. The editor (`Lunex-Editor/src/Editor/Entities/EntityOperations.cpp`) and the blueprint node Destroy Entity (`Lunex/src/Scene/Systems/BlueprintSystem.cpp`) do; `net.Despawn` of an entity without a Network Object does not (`Lunex/src/Network/NetSession.cpp`) |
| The C++ scripts of an entity created during play start at the **next script update**, not when it is created | `ScriptingEngine::StartPending` in `Lunex/src/Scripting/ScriptingEngine.cpp` | Do not expect their `Start` to have run right after `net.Spawn`, `scene.Duplicate` or `scene.Instantiate`. Each one loads its own copy of the DLL |
| Finding an entity by its ID walks every entity, and `GetParent` and `GetChildren` do it per relative | `Scene::GetEntityByUUID` in `Lunex/src/Scene/Scene.cpp` | Do not call it per entity and frame in big scenes |
| `OnDetach` of the layers does not run at exit | `LayerStack::~LayerStack` in `Lunex/src/Core/LayerStack.cpp` | Clean up in destructors |
| **Editing a header of the game does not rebuild the scripts that include it**: only the script, a plugin's own sources and the engine's API headers are compared | `ScriptBuild::NeedsCompile` in `Lunex/src/Scripting/ScriptBuild.cpp` | Save the `.cpp` files too, or delete their DLLs |
| Scene systems with the same priority run in no guaranteed order | `std::sort` in `Scene::InitializeSystems` | Give a system that depends on another a different priority |

## Reproducible defects

| Defect | How to see it | Cause |
|---|---|---|
| **Saving a project without `Assets/Scenes/SampleScene.lunex` creates it again and makes it the start scene** | Delete or rename that scene, choose another start scene, save the project | `ProjectManager::CreateDefaultScene` in `Lunex/src/Project/ProjectManager.cpp`, called on every save |
| A material duplicated or pasted in the Content Browser keeps the ID of the original: scenes mix them up | Duplicate a material, use both in a scene, open it again | `Duplicate` and `PasteInto` in `Lunex-Editor/src/Panels/ContentBrowser/AssetFileOperations.cpp` copy the file; scenes look a material up by ID first |
| Values given to a node material of one entity (`material.SetParameter`, graph overrides) are not in the saved scene | Save and open it again | the `MaterialComponent` serializer in `Lunex/src/Scene/Serialization/RenderComponentSerializers.cpp` writes six flat values only |
| The Timeline panel cannot be opened again once closed with its X | Close it: it comes back at the next start | `TimelinePanel::SetOpen` has no caller |
| Save Project As copies no assets | The new folder has empty standard folders and a sample scene | `ProjectController::SaveAs` in `Lunex-Editor/src/Editor/Project/ProjectController.cpp` |
| "Ctrl+Alt+S", shown for Save Scene As, does nothing | Press it | menu text in `MenuBarPanel.cpp` without an action |
| A scene without a sky is lit differently by each API: an object the light barely reaches is much darker in Vulkan (run 2026-12-22) | Run a new project with `--vulkan` and with `--opengl` | not investigated; the ambient light without an environment differs |
| A chain of an armature whose bones stretch can shear between two stretched, bent bones | Stretch two bones in a row with the rig solver and look at the skin between them | a pose keeps position, rotation and scale per bone (`Lunex/src/Animation/Rig/IKSolver.cpp`), which cannot hold a shear |
| Materials with cut-out transparency (alpha mask) cast the shadow of the whole triangle under Vulkan | A leaf or fence texture in the sun | the shadow pass has only a vertex shader (`Lunex-Editor/assets/shaders/vulkan/raster/shadow/depth.vert`) |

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

- **Shadows under Vulkan.** The shadow settings of the scene and their global switch only affect OpenGL (nothing in `Lunex/src/Renderer/Vulkan` reads `ShadowSystem`), and glass casts no shadow at all in the raster renderer (`CastsOpaqueShadow` in `Lunex/src/Renderer/Vulkan/SceneRenderer/Gather/DrawGatherer.cpp`).
- **Sky under OpenGL.** The sky made with World nodes and the volumes are drawn only by Vulkan.
- **Scale.** One draw call per mesh and shadow cascade: no instancing, no level of detail for the camera (only an automatic one for shadows, `Lunex/src/Renderer/Shadows/ShadowLod.h`), no occlusion culling. The fog and the sun shadow map have fixed quality. Scenes load in one frame, with nothing drawn meanwhile.
- **Rendering.** No decals. No render graph, no MSAA under Vulkan. The OpenGL renderer has no TAA, FXAA, DLSS, probes, volumes, depth of field or ambient occlusion pass. The path tracer needs Vulkan and ray tracing hardware. The cost of its World Volume in real time grows with the density (thin fog a sixth more; dense fog, up to three times at 4 samples per pixel); a local volume (`VolumeCount > 0`), and a World Volume while a still image accumulates, send every path through the general shader, several times slower (the log says so once in real time). Where more than 16 punctual lights reach the same place it looks at 16 of them per estimate (12 fixed, 4 at random): more noise there; a crowd of moving lights remakes its lists every frame (0.3 ms of CPU with 120 lights, 8 ms with 1000 within 50 m). See the feature table in the [Rendering guide](RENDERING_GUIDE.md).
- **2D physics.** No collision layers, queries or contact events for scripts.
- **Networking.** No client prediction with input replay, and no relay when both routers use symmetric NAT.
- **Scripts.** A changed script loads at the next Play, not while the game runs. No generic access to the fields of any component: only what each API covers. There is no C# (the README says there is).
- **Editor.** No question about unsaved changes (new, open, exit). Delete in the Content Browser is immediate and permanent. No control to choose the start scene of the project. No clipboard for entities.
- **Export.** Only for the system the editor runs on.
- **Assets.** A material file changed outside the editor is not reloaded (`MaterialRegistry::Update` has no caller). Images `.exr`, `.ktx`, `.ktx2` are not decoded. `AssetRegistry`, `AssetManager` and `AssetLoader` are initialized but nothing loads through them. Textures and prefabs are not part of the unified asset system (`Lunex/src/Core/Lunex.h` says "coming soon"); they have their own code.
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
