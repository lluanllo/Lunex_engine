# Architecture

Module boundaries, start-up and frame flow, ownership and threading. Read it before a change that crosses modules, moves an API or touches start-up and shutdown.

Checked against commit `aea176a` (2026-12-22).

## Layers

```
Lunex-Editor (exe)      Lunex-Runtime (exe)      Lunex-Tests, Lunex-MasterServer (exe, do not link the engine)
        \                    /
         Lunex (static library)
              |
         Lunex-ScriptCore (static library, C ABI)   <--  script and plugin DLLs, compiled at run time
              |
         vendor/ (GLFW, ImGui, EnTT, Bullet3, Box2D, assimp, Recast, ENet, miniaudio...)
```

Rules that hold today, and that a change should keep:

- The engine never includes the editor. An include scan of `Lunex/src` finds no editor header.
- The runtime does not link the editor. Editor-only code goes in `Lunex-Editor`.
- Scripts and plugins do not link the engine and do not see its headers. They call a table of functions (`Lunex-ScriptCore/src/LunexScriptingAPI.h`). See [API reference](API_REFERENCE.md).
- Vulkan calls exist only in `Lunex/src/RHI/Vulkan` and `Lunex/src/Renderer/Vulkan`.
- OpenGL calls are **not** confined to `Lunex/src/RHI/OpenGL`: the OpenGL renderer (`Lunex/src/Renderer/Deferred`, `Lunex/src/Renderer/PostProcess`, `Lunex/src/Renderer/Shadows/ShadowSystem.cpp`...) also calls `gl*` directly.
- `Lunex-Tests` compiles chosen engine files against a stub of the core (`Lunex-Tests/stub`), so those files must stay free of GPU, window and scene code: see the project's file list in `premake5.lua`.

## Engine modules (`Lunex/src`)

| Folder | Responsibility | Depends mostly on |
|---|---|---|
| `Core`, `Events`, `Log`, `Input`, `Platform` | application, window, layers, jobs, UUIDs, crash handler, portable OS helpers (`Lunex/src/Core/Platform.h`) | GLFW, spdlog |
| `RHI` | graphics API selection, interfaces, OpenGL implementation, Vulkan context, DLSS and Streamline | Core |
| `Renderer` | both raster renderers, path tracer, shaders, textures, text, benchmarks | RHI, Scene, Assets, Resources |
| `Resources` | meshes, models, skeletal animation data, material instances | Renderer |
| `Assets` | asset base, registry, loader; material, mesh and animation assets; material graph compiler | Graph, Renderer |
| `Asset` | prefabs only (`Lunex/src/Asset/Prefab.h`) | Scene |
| `Graph` | the node graph document and maths shared by every node editor | nothing in the engine but Project |
| `Geometry` | geometry nodes: data, evaluation, nodes | Graph |
| `Animation` | animation graphs, rigs, IK, NLA, shape keys, skin weights | Resources, Graph |
| `Scene` | ECS, components, systems, serialization, cameras, lights, world | almost everything |
| `Physics` | Bullet world, queries, layers, ragdoll helpers (Box2D lives in `PhysicsSystem2D`) | Bullet3 |
| `Scripting` | script build and loading, bindings, blueprints, game settings | Scene and most systems |
| `Plugins` | loading of project plugins | Scripting |
| `AI`, `Navigation`, `Gameplay`, `Cinematics`, `Interface`, `Network`, `Audio`, `Terrain` | one feature each; their scene systems are in `Lunex/src/Scene/Systems` | Scene |
| `Project` | project files, settings, git, build profiles, exporter | Assets, Scripting |

`Core` and `Scene` depend on each other's neighbours: the include graph has cycles (`Renderer` and `Scene`, `Assets` and `Renderer`, `Scene` and `Scripting`). Everything is one static library, so nothing enforces the boundaries. Do not add new cycles; for the real callers of a symbol use `graphify affected "<symbol>"`.

## Start-up

1. `main` in `Lunex/src/Core/EntryPoint.h`: crash handler, log, `CreateApplication`, `Application::Run`, then the application is destroyed before the static destructors, and the log last.
2. The executable defines `CreateApplication`:
   - editor: `Lunex-Editor/src/Editor/LunexEditorApp.cpp`, which pushes `EditorLayer`;
   - runtime: `Lunex-Runtime/src/RuntimeApp.cpp`. `GameBoot::Prepare` finds and unpacks the game **before** the window opens; then it pushes `RuntimeLayer`.
3. The `Application` constructor (`Lunex/src/Core/Application.cpp`): `KeepFullSpeedInBackground` (Windows 11 moves a program whose window is behind others to slow cores), graphics API (`RHI::ResolveStartupAPI`), window, `RHI::Initialize` (Vulkan falls back to OpenGL), `Renderer::Init`, `AssetManager::Initialize`, `MaterialRegistry`, ImGui layer.
4. The layer starts the job system, the input manager and the settings sections (`InitEngineServices` in `EditorLayer` and in `RuntimeLayer`). **The job system does not exist before that**, so code that runs in the `Application` constructor cannot use it.

## Frame

`Application::Run`, all on the main thread:

1. `AssetManager::Update` and `AudioEngine::Update`.
2. Vulkan only: `VulkanContext::BeginFrame` (acquires the image and opens the command buffer), so layers can record.
3. `OnUpdate` of every layer. The editor's `SceneSession` or the runtime's `GameSession` updates the scene: systems by priority, the render system last. See [ECS guide](ECS_GUIDE.md).
4. ImGui: `OnImGuiRender` of every layer. The interface of the game (UI components) is drawn here, over the image, by `UISystem::Render`.
5. `Window::OnUpdate`: events and present.

While the window is minimized, steps 2 to 4 are skipped, so the scene does not advance.

Changing scene, loading a slot and quitting are requests that take effect between frames: `GameSession::ProcessRequests` in the runtime, `SceneSession` in the editor.

## Shutdown

`Application::~Application` closes, in this order, the network session, the plugins, the audio, frame generation, the material registry, the asset manager, the renderer and the job system. Then its members go: the layers and the window.

At exit, `Application::~Application` calls `OnDetach` of the layers first, the last one first, while the engine is whole (`EditorLayer::OnDetach` saves what the tools keep; `RuntimeLayer::OnDetach` stops the scene, so scripts get their `OnDestroy`). `ImGuiLayer::OnDetach` does not run, because the panels still hold textures of its. The layers are deleted at the very end, when the renderer and the workers have already stopped: do not save or free GPU resources in the destructor of a layer.

## Ownership

- `Ref<T>` is `std::shared_ptr`, `Scope<T>` is `std::unique_ptr` (`Lunex/src/Core/Core.h`). Assets, meshes, textures and scenes are `Ref`; systems and pipelines are `Scope` or `std::unique_ptr`.
- A `Scene` owns its registry and its systems. Play runs on a copy (`Scene::Copy`): the edited scene is not touched.
- Many services are process-wide singletons: `VulkanContext`, `VulkanSceneRenderer`, `VulkanPathTracer`, `ShadowSystem`, `LightSystem`, `MaterialRegistry`, `AssetRegistry`, `AssetDatabase`, `InputManager`, `World`, `NetSession`, `AudioEngine`. They are shared by every scene.
- `World` (sky and volume) is one of them: the sky belongs to the process, not to a `Scene` object. Opening or previewing another scene changes it (`Lunex/src/Scene/World/World.h`).
- GPU objects under Vulkan are released with a delay: see [Rendering guide](RENDERING_GUIDE.md).

## Threads

- `JobSystem` (`Lunex/src/Core/JobSystem/JobSystem.h`): `Schedule`, `ParallelFor`, `Wait`, `WaitForAllJobs`. Used by physics transform sync, cloth, geometry nodes, script builds, texture loading and OpenGL draw collection.
- Own threads: audio decoding (`std::async`), path tracer material pipelines (`MaterialPipelineCompiler`), image capture, asset packing, git.
- The scene, the registry and the graphics API are used from the main thread only. A job reads a snapshot and the main thread applies the result: `GeometryEvaluationJob` is the pattern to copy.

## Extension points

| To add | Where | Guide |
|---|---|---|
| a component or a system | `Lunex/src/Scene` | [ECS guide](ECS_GUIDE.md) |
| a script service, a blueprint node | `Lunex-ScriptCore/src`, `Lunex/src/Scripting` | [API reference](API_REFERENCE.md) |
| a render engine | `IRenderPipeline` and `RenderPipelineRegistry` (`Lunex/src/Renderer/Pipeline/RenderPipeline.h`) | [Rendering guide](RENDERING_GUIDE.md) |
| a pass, a shader, a material node | `Lunex/src/Renderer`, `Lunex/src/Assets/Materials` | [Rendering guide](RENDERING_GUIDE.md), [Asset pipeline](ASSET_PIPELINE.md) |
| an asset type | `Lunex/src/Assets` | [Asset pipeline](ASSET_PIPELINE.md) |
| a setting saved with the project | `Lunex/src/Project/Settings` | [Asset pipeline](ASSET_PIPELINE.md) |
| a panel, a command, an undo tracker | `Lunex-Editor/src` | [Editor workflow](EDITOR_WORKFLOW.md) |
| something only one project needs | a plugin in the project, not the engine | [API reference](API_REFERENCE.md) |

Systems and pipelines are registered in code; there is no run-time registration of scene systems from outside the engine.

## Error handling

- Log with `LNX_LOG_TRACE`, `LNX_LOG_INFO`, `LNX_LOG_WARN` and `LNX_LOG_ERROR` (`Lunex/src/Log/Log.h`). Functions report failure with a `bool` or an empty `Ref`, often with an error text; exceptions are caught at the YAML boundary.
- `LNX_CORE_ASSERT` and `LNX_ASSERT` (`Lunex/src/Core/Core.h`) run in the Debug configuration only: they log the condition, file and line and break into the debugger (a crash without one). Release and Dist compile them out, condition included: check what can really happen with real code. The message is a string literal.
