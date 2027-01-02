# Engine overview

What Lunex is, where each feature lives, how finished it is, and what a game may use. Start here when you do not know which part of the engine a task touches.

Checked against commit `aea176a` (2026-12-22).

Lunex is a C++20 game engine with an editor (ImGui), a standalone runtime and C++ scripting. It draws with Vulkan or OpenGL, chosen at start. Windows is the main platform; on Linux the engine and the runtime build and run, the editor does not.

## Which document to open

| Question | Document |
|---|---|
| How do the modules fit, what runs when, who owns what | [Architecture](ARCHITECTURE.md) |
| What can a script, a blueprint or a plugin call | [API reference](API_REFERENCE.md) |
| Entities, components, systems, scene files | [ECS guide](ECS_GUIDE.md) |
| Renderers, shaders, passes, RHI | [Rendering guide](RENDERING_GUIDE.md) |
| Projects, importing, asset files, node graphs, export | [Asset pipeline](ASSET_PIPELINE.md) |
| Panels, tools, undo, play mode | [Editor workflow](EDITOR_WORKFLOW.md) |
| Building, tests, command lines | [Build and test](BUILD_AND_TEST.md) |
| What is missing, broken or untested | [Known limitations](KNOWN_LIMITATIONS.md) |
| What to improve next and why, with measurements from the first game (in Spanish) | [Engine report](ENGINE_REPORT.md) |

## Making a game or changing the engine

**A game is a client.** It is a project folder with assets, C++ scripts, blueprints and plugins. It uses:

- the editor;
- the script API: the headers of `Lunex-ScriptCore/src` that the [API reference](API_REFERENCE.md) lists as public;
- `Lunex-Runtime`, through exporting or `--project`.

Everything in `Lunex/src`, `Lunex-Editor/src` and `Lunex-Runtime/src` is internal: a script cannot include it, and a game must not depend on it. When a game needs something the script API does not offer, that is an engine gap: report it, or add a service to the API as a separate engine change.

## Status words

- **Done**: implemented, and used by the editor, the runtime or a test.
- **Partial**: works, with the missing part named.
- **Experimental**: off by default, or marked so in the code.
- **Planned**: only declared or mentioned.

"Done" does not mean covered by an automated test: only the suites listed in [Build and test](BUILD_AND_TEST.md) are.

## Features

### Core and tools

| Feature | Status | Where |
|---|---|---|
| Entities, components, systems, prefabs, undo snapshots | Done | `Lunex/src/Scene`, `Lunex/src/Asset/Prefab.h` |
| Scene files (YAML) | Done | `Lunex/src/Scene/SceneSerializer.h` |
| Binary scene files | Planned: the functions are empty | `SceneSerializer::SerializeRuntime` |
| Save games | Done | `Lunex/src/Scene/SaveGame.h` |
| Window options and the player's saved options | Done | `Lunex/src/Scripting/Runtime/GameWindow.h`, `Lunex/src/Scripting/Runtime/GameOptions.h` |
| Job system | Done | `Lunex/src/Core/JobSystem/JobSystem.h` |
| CPU and GPU profiler | Done | `Lunex/src/Core/FrameProfiler.h` |
| Projects, settings, build profiles, game export | Done; exports only for the system the editor runs on | `Lunex/src/Project` |
| Git integration | Partial: Windows only | `Lunex/src/Project/GitRepository.h` |
| Plugins | Done | `Lunex/src/Plugins/PluginManager.h` |
| Runtime console and statistics | Done: Development builds only | `Lunex-Runtime/src/DevTools.h` |

### Scripting and gameplay

| Feature | Status | Where |
|---|---|---|
| C++ scripts, compiled by the editor | Done; changes load at the next Play | `Lunex/src/Scripting/ScriptBuild.h` |
| C# / Mono scripting | Does not exist (`vendor/mono` is left over) | |
| Blueprints (visual scripting) | Done | `Lunex/src/Scripting/Blueprint/Blueprint.h` |
| Input actions, gamepads | Done | `Lunex/src/Input` |
| Collision events, interaction, gameplay tags | Done | `Lunex/src/Gameplay` |
| Behavior trees and blackboards | Done | `Lunex/src/AI/BehaviorTree.h` |
| Navigation mesh, crowd agents, links, obstacles, perception | Done | `Lunex/src/Navigation/NavMesh.h`, `Lunex/src/Scene/Systems/NavigationSystem.h`, `Lunex/src/Scene/Systems/PerceptionSystem.h` |
| Cinematic sequences | Done | `Lunex/src/Cinematics/Sequence.h` |
| Game interface (canvas, widgets, layout, tweens, localization) | Done | `Lunex/src/Interface`, `Lunex/src/Scene/Systems/UISystem.h` |
| Multiplayer (server authority, compact states with priorities, animator and property replication, lag compensation, events, lobby, LAN and master server search, NAT punch-through) | Partial: no client prediction with input replay, no relay | `Lunex/src/Network/NetSession.h` |

### Physics

| Feature | Status | Where |
|---|---|---|
| 3D rigid bodies, colliders, joints, layers, queries (Bullet) | Done | `Lunex/src/Physics`, `Lunex/src/Scene/Systems/PhysicsSystem3D.h` |
| Character controller (kinematic capsule) | Done | `Lunex/src/Scene/Systems/CharacterSystem3D.h` |
| Cloth, ragdolls | Done | `Lunex/src/Scene/Systems/ClothSystem.h`, `Lunex/src/Scene/Systems/RagdollSystem.h` |
| Destruction: Voronoi pieces, links that break by force, wear and weight | Done on Bullet; one level of pieces, 500 at most in one object | `Lunex/src/Scene/Systems/DestructionSystem.h`, `Lunex/src/Physics/Destruction/PieceGraph.h`, `Lunex/src/Geometry/Operations/MeshFracture.h` |
| Soft bodies: volume, dents, inflation, tied to rigid bodies and bones | Done (CPU, XPBD); no tearing, 4096 cells at most in one | `Lunex/src/Scene/Systems/SoftBodySystem.h`, `Lunex/src/Physics/SoftBody/SoftBodySolver.h`, `Lunex/src/Physics/SoftBody/SoftLattice.h` |
| Ropes and cables: hang, swing, hold, break, cut | Done (CPU); two of them do not touch each other, no knots | `Lunex/src/Scene/Systems/CableSystem.h`, `Lunex/src/Physics/Cable/CableRope.h` |
| Large meshes by triangle groups, at the detail that can be told | Done on Vulkan raster for static meshes, automatic from 4096 triangles on; whole levels elsewhere | `Lunex/src/Renderer/Lod/MeshClusters.h`, `Lunex/src/Renderer/Vulkan/SceneRenderer/Geometry/ClusterCulling.h` |
| Water: lakes, rivers and spills along a curve, jets, floating bodies, swimming characters | Done on the CPU, drawn on both APIs; one height per place (no waves that break), 40,000 cells at most in one | `Lunex/src/Scene/Systems/WaterSystem.h`, `Lunex/src/Physics/Water/WaterField.h`, `Lunex/src/Renderer/Water/WaterSurface.h` |
| Snow, sand, ash, mud: prints, heaps, craters, snowfall | Done on the CPU, drawn by every renderer as a mesh; one height per place (no caves, no loose grains but the dust), 61 x 61 m at 6 cm in one | `Lunex/src/Scene/Systems/LooseGroundSystem.h`, `Lunex/src/Physics/Loose/LooseField.h` |
| Decals: any material painted over the surfaces, placed by hand or left by the game | Done on Vulkan (raster and path tracer); not on OpenGL | `Lunex/src/Renderer/Decals/DecalList.h`, `Lunex/src/Scene/Systems/DecalSystem.h`, `Lunex-Editor/src/Viewport/DecalTool.h` |
| Shaders of the user (`.lushader`): light, effects over the image, surfaces | Done on both raster APIs; the path tracer has surfaces and effects, with its own light | `Lunex/src/Renderer/Style/ShaderCode.h`, `ShaderFiles.h`, `StyleFrame.h`, `Lunex-Editor/src/Editor/Code/CodeWorkspace.h` |
| Nature: plants, trees, flowers, rocks, cliffs, crystals from a recipe | Done on both raster APIs and the path tracer, with photographs of bark, rock and leaves. Wind: both rasters, not the path tracer nor OpenGL shadows. Voxel foliage in the three. Hair with physics and a comb | `Lunex/src/Nature/`, `Lunex-Editor/src/Panels/Nature/NaturePanel.h` |
| 2D physics (Box2D) | Partial: no layers, queries or contact events for scripts | `Lunex/src/Scene/Systems/PhysicsSystem2D.h` |

### Animation

| Feature | Status | Where |
|---|---|---|
| Skeletal clips, blending, animation graphs, state machines, blend spaces, montages, root motion | Done | `Lunex/src/Animation/Graph/AnimGraph.h` |
| Rigs: constraints, IK, drivers, armatures, metarigs, retargeting | Done | `Lunex/src/Animation/Rig`, `Lunex/src/Animation/Retarget` |
| F-curves, NLA, shape keys, weight painting | Done | `Lunex/src/Animation/Curves`, `Lunex/src/Animation/Nla`, `Lunex/src/Animation/Shape`, `Lunex/src/Animation/Skin` |

### Rendering

| Feature | Status | Where |
|---|---|---|
| Vulkan raster renderer (deferred) | Done: the complete one | `Lunex/src/Renderer/Vulkan/VulkanSceneRenderer.h` |
| OpenGL raster renderer (deferred) | Partial: no TAA, FXAA, DLSS, probes, volumes, depth of field or ambient occlusion pass | `Lunex/src/Renderer/Deferred/DeferredRenderer.h` |
| Hardware path tracer | Done: Vulkan and a GPU with ray tracing only | `Lunex/src/Renderer/Vulkan/VulkanPathTracer.h` |
| DLSS, ray reconstruction, frame generation | Done when built with the NVIDIA SDKs; frame generation in games only | `Lunex/src/Renderer/Upscaling/UpscalerSupport.h`, `Lunex/src/RHI/Vulkan/Streamline/FrameGeneration.h` |
| Path tracer light sample reuse (ReSTIR) | Experimental: off by default | `Lunex/src/Renderer/Pipeline/PathTracerConfig.h` (`ReuseDirect`) |
| Backend-neutral RHI | Partial: OpenGL implements it; Vulkan only for textures | `Lunex/src/RHI` |
| Render graph / frame graph | Does not exist: passes are called in a fixed order | |
| Particles, terrain, text, sprites | Done | `Lunex/src/Scene/Systems`, `Lunex/src/Terrain`, `Lunex/src/Renderer/Text` |

### Assets

| Feature | Status | Where |
|---|---|---|
| Model import through assimp, material import | Done | `Lunex/src/Assets/Mesh/MeshImporter.h` |
| Material node graphs | Done | `Lunex/src/Assets/Materials/MaterialGraph.h` |
| World (sky) node graph | Done | `Lunex/src/Scene/World/World.h` |
| Geometry nodes, evaluated at run time | Done | `Lunex/src/Geometry` |
| Audio: 3D sources, buses, reverb zones, occlusion, dynamic music, sounds made by the engine for fire and water | Done | `Lunex/src/Audio/AudioEngine.h`, `Lunex/src/Audio/SynthSounds.h`, `Lunex/src/Audio/AudioMusic.h` |
| Wwise | Unverified: compiled only with the Wwise SDK, which is not installed on the development machine | `Lunex/src/Audio/AudioWwise.cpp` |

## Terms

| Term | Meaning |
|---|---|
| Scene | the entities and systems being edited or played; one `.lunex` file |
| Project | a folder with `project.lunex` and `Assets/`; note that both files use the extension `.lunex` |
| Raster / path tracer | the two render engines of a project (`ProjectConfig::RenderEngine`) |
| Service | a table of functions scripts reach by name (`Lunex-ScriptCore/src/LunexServices.h`) |
| Blueprint | a visual script attached to an entity |
| Volume | fog or smoke; "Nav Mesh Volume" is the region of a navigation mesh |
| Development / Shipping | build configurations of an exported **game**; Debug, Release and Dist are those of the **engine** |
