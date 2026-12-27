<div align="center">

<img src="docs/images/hero.jpg" alt="Karnstadt at dusk, from TOLLWORKS, path traced in Lunex" width="100%">

# Lunex Engine

**A C++20 game engine with its own editor, a Vulkan renderer and a real-time path tracer,
where snow, water, fire, cloth and whole walls are part of the physics.**

[![License: MIT](https://img.shields.io/badge/license-MIT-3b82f6.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg?logo=cplusplus&logoColor=white)](https://en.cppreference.com/w/cpp/20)
[![Vulkan 1.3](https://img.shields.io/badge/Vulkan-1.3-A41E22.svg?logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Visual Studio 2022 | 2026](https://img.shields.io/badge/Visual%20Studio-2022%20%7C%202026-5C2D91.svg)](https://visualstudio.microsoft.com/)

[See it](#see-it) · [What it has](#what-it-has) · [Build it](#build-it) · [Your first script](#your-first-script) · [Documentation](#documentation)

</div>

---

Lunex began as a degree project and grew into an engine that a finished game runs on. You sculpt the ground, wire materials, animation and logic with nodes or C++, press Play in the same window, and export a game that starts on its own.

Everything in the pictures below was rendered by Lunex on a laptop with an RTX 4070.

## See it

### TOLLWORKS, the first game made with Lunex

A round-based first-person shooter in a town that hangs around a bell tower: hordes that work as a group, a boss with its own arena, wall running, upgrades and cinematics. It uses only what the engine offers to any project.

<table>
<tr>
<td width="50%"><img src="docs/images/game-square.jpg" alt="The town of Karnstadt"></td>
<td width="50%"><img src="docs/images/game-fight.jpg" alt="A fight in the streets"></td>
</tr>
</table>

### The editor

<img src="docs/images/editor.jpg" alt="The Lunex editor" width="100%">

<table>
<tr>
<td width="50%"><img src="docs/images/editor-sculpt.jpg" alt="Sculpting a terrain"><br><sub><b>Sculpting</b>: 20 brushes, layers, masks, symmetry, erosion</sub></td>
<td width="50%"><img src="docs/images/editor-multiplayer.jpg" alt="Two players from the editor"><br><sub><b>Multiplayer</b>: press Play with several players and see what each object costs</sub></td>
</tr>
</table>

### The world moves

<table>
<tr>
<td width="50%"><img src="docs/images/snow.jpg" alt="Tracks in the snow"><br><sub><b>Snow, sand and mud</b> that pack, slide, pile up and break into clumps</sub></td>
<td width="50%"><img src="docs/images/fire.jpg" alt="Fire and explosions"><br><sub><b>Fire, smoke and explosions</b> simulated in voxels, lit and casting light</sub></td>
</tr>
<tr>
<td width="50%"><img src="docs/images/destruction.jpg" alt="A wall that breaks"><br><sub><b>Destruction</b> by force, wear and weight</sub></td>
<td width="50%"><img src="docs/images/water.jpg" alt="Water"><br><sub><b>Water</b>: lakes, rivers and jets that carry what floats</sub></td>
</tr>
<tr>
<td width="50%"><img src="docs/images/clouds.jpg" alt="Volumetric clouds at sunset"><br><sub><b>Volumetric clouds</b> and a sky with its day, its night and its stars</sub></td>
<td width="50%"><img src="docs/images/styles.jpg" alt="A cartoon look"><br><sub><b>Your own look</b>: replace the lighting of the engine with a shader</sub></td>
</tr>
</table>

## What it has

**Rendering**
- Deferred Vulkan renderer: soft shadows, ambient occlusion, light probes, reflections, volumetric fog, depth of field, motion blur, eye adaptation, TAA.
- Hardware path tracer that games can be played with, and NVIDIA DLSS, Ray Reconstruction and Frame Generation when their SDKs are there.
- Large meshes drawn by groups of triangles, each at the detail that can be told apart, and automatic levels of detail for the rest.
- Volumetric clouds, day and night, water, GPU particles, text.
- `.lushader` files: your lighting, your effects over the image, your surfaces. Written in Visual Studio, on screen when you save.
- An OpenGL 4.6 renderer for machines without Vulkan, with fewer effects.

**Physics**
- Rigid bodies, joints, characters, ragdolls and cloth.
- Soft bodies with volume, dents and inflation.
- Fractured objects held by links that break under force, wear or weight.
- Snow, sand, ash and mud; lakes, rivers and jets; wind, vortices, magnets and other force fields.
- Terrains that change while you play: craters, holes, mounds.
- In Simulate you can pick anything up with the mouse and drop it.

**Animation**
- Animation graphs, state machines, blend spaces, montages, root motion.
- Rigs with constraints, IK and drivers, metarigs, retargeting, shape keys, weight painting, F-curves and an NLA editor.

**Gameplay**
- C++ scripts compiled by the editor, with breakpoints in Visual Studio.
- Blueprints, behavior trees, navigation, perception, routes along curves that give way when the player interacts.
- Cinematic sequences, an interface system with layouts and animation, localization, saved games.
- Multiplayer with an authoritative server: compact states by priority, replicated animation, destruction, sky and properties, lag compensation, lobbies, LAN and a master server.

**Tools**
- Node editors for materials, the sky, geometry, particles, animation and logic, all with the same handling.
- Sounds made with nodes: variations, layers by distance or by a value of the game, sequences, all heard while you wire them.
- Roads, fences, pipes and rails that follow a curve you draw, laid on the terrain.
- Terrain sculpting, curves, prefabs, and plugins as projects of their own.
- A launcher with templates and Git, and a test driver that plays the editor by itself.
- Build Profiles export a game with its assets packed and prepared.

What is partial or missing is written down too, in [Known limitations](docs/AI/KNOWN_LIMITATIONS.md).

## Build it

**You need** Windows 10 or 11 and a GPU with Vulkan 1.3; for the path tracer, one with hardware ray tracing. The setup installs the rest when it is missing: Python, Git, Visual Studio with C++, CMake and the Vulkan SDK.

```bat
git clone --recursive https://github.com/lluanllo/Lunex_engine.git
cd Lunex_engine
Setup.bat --config Release
```

`Setup.bat` brings the libraries, builds them, writes `Lunex-Engine.sln` and compiles the editor. Then:

1. Open `Lunex-Engine.sln` in Visual Studio 2022 or 2026.
2. Choose **Release** and press **F5**: `Lunex-Editor` is the start project.
3. In the launcher, create a project from a template.

| Option | What for |
|---|---|
| `--config Debug`, `Release` or `Dist` | which build to make first (Debug when none is given) |
| `--no-build` | only prepares the solution |
| `--no-dlss` | without the NVIDIA SDKs: the engine works, without DLSS |

**Linux**: the engine and the runtime build with GCC; the editor is Windows only for now. The recipe is in [Build and test](docs/AI/BUILD_AND_TEST.md).

## Your first script

Create a script in the Content Browser, drop it on an entity and open it: Visual Studio comes up with the solution of your project.

```cpp
#include "../../Lunex-ScriptCore/src/LunexScriptingAPI.h"

// A mine: it goes off when something comes near, digs a crater and breaks what is around
class Mine : public Lunex::Script
{
public:
    float Radius = 5.0f, Force = 220.0f;

protected:
    void Start() override
    {
        RegisterVarRange("Radius", &Radius, 0.5f, 20.0f);   // shown in the inspector
        RegisterVarRange("Force", &Force, 0.0f, 5000.0f);
    }

    void OnTriggerEnter(void* other) override
    {
        destructible.Explode(transform.GetPosition(), Radius, Force, 0.6f);
        fire.Start();
    }
};

LUNEX_REGISTER_SCRIPT(Mine)
```

The same can be wired in a blueprint with the nodes **On Trigger** and **Explosion**.

## How it is laid out

| Folder | What is in it |
|---|---|
| `Lunex` | the engine: renderer, scene, physics, animation, audio, network |
| `Lunex-Editor` | the editor, and the shaders and assets of the engine |
| `Lunex-Runtime` | plays a game, exported or from its project folder |
| `Lunex-ScriptCore` | the API that scripts and plugins are written against |
| `Lunex-MasterServer` | the list of online games |
| `Lunex-Tests` | tests that need neither a window nor a GPU |

## Documentation

| To know | Read |
|---|---|
| What there is and where | [Overview](docs/AI/ENGINE_OVERVIEW.md), [Architecture](docs/AI/ARCHITECTURE.md) |
| How to use the editor | [Editor workflow](docs/AI/EDITOR_WORKFLOW.md), [Assets](docs/AI/ASSET_PIPELINE.md) |
| What scripts and blueprints can do | [API reference](docs/AI/API_REFERENCE.md) |
| How it draws | [Rendering guide](docs/AI/RENDERING_GUIDE.md) |
| How to build, test and export | [Build and test](docs/AI/BUILD_AND_TEST.md) |
| What comes next | [Roadmap](docs/AI/ROADMAP.md) |

## Built on

[Bullet](https://github.com/bulletphysics/bullet3), [Box2D](https://github.com/erincatto/box2d), [Dear ImGui](https://github.com/ocornut/imgui), [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo), [imgui-node-editor](https://github.com/thedmd/imgui-node-editor), [EnTT](https://github.com/skypjack/entt), [Assimp](https://github.com/assimp/assimp), [Recast](https://github.com/recastnavigation/recastnavigation), [ENet](https://github.com/lsalzman/enet), [miniaudio](https://github.com/mackron/miniaudio), [meshoptimizer](https://github.com/zeux/meshoptimizer), [GLFW](https://github.com/glfw/glfw), [glm](https://github.com/g-truc/glm), [spdlog](https://github.com/gabime/spdlog), [yaml-cpp](https://github.com/jbeder/yaml-cpp) and [stb](https://github.com/nothings/stb). Thank you.

## License

[MIT](LICENSE). The NVIDIA SDKs are optional, are downloaded apart and have their own licenses.
