# Asset pipeline

Projects, asset files, importing, materials, geometry nodes and animation assets; open it before reading, writing or adding an asset type.

Checked against commit `aea176a` (2026-12-22).

Game code uses the [API reference](API_REFERENCE.md). Components are in the [ECS guide](ECS_GUIDE.md).

## A project on disk

The editor makes it (`Lunex-Editor/src/Editor/Project/ProjectController.cpp`, `ProjectController::Create`; folders in `Lunex/src/Project/ProjectManager.cpp`, `ProjectManager::CreateProjectDirectories`):

```
MyGame/
  project.lunex        project file (YAML)
  .lnxast              asset index, generated (YAML)
  .lunex/              version snapshots (versions/) and project images
  Cache/Textures/      compressed textures, generated
  Cache/Models/        imported models, generated
  Assets/
    Scenes/SampleScene.lunex
    Scripts/ Textures/ Models/ Materials/ MeshAssets/ Shaders/ Audio/ Prefabs/
```

`.lunex` is the extension of both the project file and scenes. Every save of the project recreates missing standard folders; only a new project that brings no scene gets `Scenes/SampleScene.lunex` (`ProjectManager::SaveActive`).

`project.lunex` (`Lunex/src/Project/ProjectSerializer.cpp`), everything under a root `Project:` map:

| Key | Content |
|---|---|
| `Name`, `StartScene`, `AssetDirectory` | required. `StartScene` is relative to the assets, `AssetDirectory` to the project folder |
| `Version` | 1; read and written back, no migration depends on it |
| `ScriptModulePath` | optional |
| `Settings` | `Width`, `Height`, `VSync`, `RenderEngine` ("Rasterizer" by default) |
| `InputBindings` | list of `Key`, `Modifiers`, `Action` |
| other keys | settings sections: `PostProcessPreferences`, `Rendering`, `Physics`, `CollisionLayers` (`Lunex/src/Project/Settings/EngineSettings.cpp`), and the editor's `OutlinePreferences`, `Grid`, `Gizmo`, `ContentBrowser`, `ViewportOverlays` (`Lunex-Editor/src/Editor/Project/EditorSettings.cpp`) |

Version history: local snapshots of the project in `.lunex/versions` (`Lunex/src/Project/ProjectVersioning.h`, `LocalSnapshotProvider`, used by the project launcher) and, separately, Git with optional LFS (`Lunex/src/Project/GitRepository.h`, the editor's Version Control view; it writes `.gitignore` and `.gitattributes`).

## Paths stored in files

The process working folder is the **engine's** folder, not the project. `Lunex/src/Project/Project.cpp` (`Project::ResolveAssetPath`) resolves a stored path: relative to the assets; an absolute path that no longer exists is found by its part after the last `Assets` folder.

Scenes, prefabs, `.lumat` textures, the `SourcePath` of a `.lumesh` and the HDRI of a sky (`EnvironmentMap::LoadFromHDRI`) are read through it, so write paths relative to the assets (`Materials/Red.lumat`). The `FilePath` of a `MeshComponent` (a model placed without a `.lumesh`, the old way) too. What the editor writes inside the assets folder goes that way by itself (`Project::StoredAssetPath`: meshes, materials, fonts, images of node materials and of the World); older files change when they are saved.

A material that is not found shows the default one, with a warning; its path is kept when the scene is saved.

Exported games rewrite absolute paths (see [Export](#export)).

## Asset types

| Extension | What | Class | Create | Open | Referred to by |
|---|---|---|---|---|---|
| `.lunex` | scene (YAML) | `Lunex/src/Scene/SceneSerializer.h` | New > Scene | double click | `StartScene`, scripts by path |
| `.lumat` | material (YAML) | `MaterialAsset` in `Lunex/src/Assets/Materials/MaterialAsset.h` | New > Material, model import | material graph panel | `MaterialComponent` (ID and path). `Surface` says what it sounds like under a foot (`Footsteps::Surfaces`, or any name) |
| `.lushader` | shader of the user (GLSL text) | `ShaderFile` in `Lunex/src/Renderer/Style/ShaderFiles.h` | New > Look, + Create > Look | Visual Studio | `RenderStyleComponent` (light and effects), Shader File node of a material (surfaces). Kept by path |
| `.lumesh` | mesh asset: import settings and source path, **no geometry** (YAML) | `MeshAsset` in `Lunex/src/Assets/Mesh/MeshAsset.h` | import a model | item menu > Reimport... | `MeshComponent` (ID and path) |
| `.luprefab` | entity tree (YAML) | `Prefab` in `Lunex/src/Asset/Prefab.h` | from an entity, or "Create Prefab" on a `.lumesh` | drag into the viewport (no editor panel) | particles, network spawns, the blueprint node Spawn Prefab |
| `.luanim` | keyframe clip by bone name | `AnimationAsset` | Animation Editor | Animation Editor | `AnimatorComponent::AnimationAssets` |
| `.luaction` | F-curve action | `ActionAsset` | converted from a clip, retargeting | Animation Editor | `AnimatorComponent::AnimationAssets` |
| `.lurig` | rig: constraints, IK, drivers | `RigAsset` | rig inspector | rig inspector | `RigComponent::RigAsset` |
| `.luanimgraph` | animation graph | `AnimGraphAsset` | New > Animation Graph, Animator inspector | graph panel | `AnimatorComponent::Graph` |
| `.lugeo` | geometry node graph | `Lunex/src/Geometry/Asset/GeometryNodesAsset.h` | New > Geometry Nodes | node panel | `GeometryNodesComponent::GraphPath` |
| `.lunature` | recipe of a plant, a rock or a crystal | `Lunex/src/Nature/NatureAsset.h` | New > Nature, + Create > Nature (59 made) | Nature panel | `NatureComponent::Recipe`, scatter brush |
| `.lusim` | fire, smoke, blast or liquid as a graph of nodes | `Sim::SimAsset` in `Lunex/src/Simulation/SimAsset.h` | New > Simulation, + Create > Fire And Smoke or Liquids | Simulation panel | `GasDomainComponent::Asset`, drop in the viewport |
| `.luhair` | hairstyle several models can wear: style, combed guides, physics, material, the head it was made on (YAML; no vertex groups) | `HairAsset` in `Lunex/src/Scene/Components/HairAsset.h` | New > Hairstyle, "Save As Hairstyle" in the Hair inspector | Hair Studio | `HairComponent::Asset` (fitted to the head with `Placed`), drop on a mesh in the viewport |
| `.lublueprint` | visual script | `BlueprintAsset` in `Lunex/src/Scripting/Blueprint/Blueprint.h` | New > Blueprint | blueprint editor | `BlueprintComponent::BlueprintPath` |
| `.lubehavior` | behavior tree and blackboard | `BehaviorTree` in `Lunex/src/AI/BehaviorTree.h` | New > Behavior Tree | tree editor | `BehaviorTreeComponent::Tree` |
| `.lusequence` | cinematic | `Sequence` in `Lunex/src/Cinematics/Sequence.h` | New > Sequence | sequencer | `SequenceComponent::Sequence` |
| `.ludata` | data table: rows by name, typed columns (YAML, one value per line) | `DataTableAsset` in `Lunex/src/Assets/Data/DataTableAsset.h` | New > Data Table | grid editor | scripts (`data.Open`) and blueprints, by path |
| `.luaudio` | sound event: clips (each one a file or a stretch of it, `AudioSlice`) or a sound graph (`NodeGraph` inside it), bus, 3D (YAML) | `AudioAsset` in `Lunex/src/Audio/AudioAsset.h`, `Sound::Compile` in `Lunex/src/Audio/SoundGraph.h` | New > Audio Asset, or New > Sound Graph | audio editor; Sound Graph (`Lunex-Editor/src/Panels/SoundGraphPanel.h`) | `AudioSourceComponent::Source` (also takes a plain audio file), `FootstepsComponent::Sound` (switch group `Surface`) |
| `Fire.synth`, `Explosion.synth`, `Stream.synth`, `Rush.synth`, `Splash.synth`, `Thunder.synth`, `DistantThunder.synth` | not files: sounds that the engine makes; their name goes wherever an audio file does | `SynthSounds` in `Lunex/src/Audio/SynthSounds.h` | none | none | `AudioSourceComponent::Source`, clips |
| `.lumusic` | dynamic music | `MusicAsset` in `Lunex/src/Audio/AudioMusic.h` | New > Music | music editor | `MusicComponent::Music` |
| `.lunav` | baked navmesh (binary) | `Lunex/src/Navigation/NavMesh.h` | Bake in the navmesh inspector | none | `NavMeshVolumeComponent::Baked`; made at start when empty |
| `.cpp` | script | `Lunex/src/Scripting/ScriptBuild.h` | New > Script | the system's editor | `ScriptComponent` |
| `.lusave` | save game (YAML) in `%APPDATA%/Lunex/Saves/<project>` | `Lunex/src/Scene/SaveGame.h` | `save` in scripts | none | slot name |
| `Options.yaml` | the player's saved options, in the same folder | `Lunex/src/Scripting/Runtime/GameOptionsFile.h` | `settings.Save` in scripts | none | none; read when the game starts |

Scenes keep linked copies of a prefab as ordinary entities plus `PrefabLinkComponent` ([ECS guide](ECS_GUIDE.md)): a missing file leaves them as they are (one warning). "Apply" rewrites the `.luprefab` (`PrefabLinks::Apply`).

`.lutex` and `.lufont` are only names in `Lunex/src/Assets/Core/Asset.h`; `.luskel` and `.luparticle` only in the content browser (`Lunex-Editor/src/Panels/ContentBrowser/AssetFileTypes.cpp`). Nothing reads or writes them. Textures and fonts are used as their source files. The interface has **no asset file**: it is entities with `UICanvasComponent` and `UIElementComponent` in scenes and prefabs.

The Create menu is `kAssetKinds` (`Lunex-Editor/src/Panels/ContentBrowser/ContentBrowserPanel.cpp`), double click is `ContentBrowserPanel::OpenAsset` (`Lunex-Editor/src/Panels/ContentBrowser/ContentBrowserPanel.cpp`).

## Loading: two systems

| System | State |
|---|---|
| `Asset` base class (`Lunex/src/Assets/Core/Asset.h`) | **Done**: ID, name, path, dirty flag of materials, meshes, prefabs and the animation assets |
| `AssetRegistry`, `AssetManager`, `AssetLoader`, `AssetHandle` (`Lunex/src/Assets/Core`) | initialized and updated by `Application`, but **nothing loads through them**. Do not build on them |
| `AssetDatabase` | only keeps `.lnxast` (opened with the project, scanned again after content browser file operations, listed by a console command). A scan reads only the files whose size or time changed since the last one. Nothing loads from it |
| A cache per type (`GetOrLoad`, or `MaterialRegistry`) | **what the engine uses. Follow this for a new type** |

Reload when the file changes on disk:

| Reloads | Does not |
|---|---|
| Blueprint, behavior tree, sequence, geometry graph, audio, music, `.luanim`, and `.luaction` / `.lurig` / `.luanimgraph` (`Lunex/src/Assets/Animation/FileCache.h`). The geometry graph, `.luanim` and `FileCache` types keep unsaved editor changes | In a game: materials, textures and models while something holds them (the editor reads them again, see below) |

In the editor, `SourceFileWatch` (`Lunex-Editor/src/Editor/Project/SourceFileWatch.h`) looks once a second, on another thread, at the files of the materials and of the images in use (materials, sky, sprites, particles, interface), also while the game plays. One that another program changed is read once its time stays the same twice, in the same object: `MaterialAsset::Reload`, `TextureLibrary::Reload`, `TextureLibrary::ReloadTracked` for the textures made with `Texture2D::Create(path)`, and `World::ReloadImage` for the sky, so entities, models and node graphs show it without opening the scene again. A material with changes that were not saved keeps them, with a warning in the console. An image that cannot be read leaves the texture as it was. The model files of the mesh assets in the scene are looked at as well: one that changed is read on another thread with the settings of its `.lumesh` (that is not written), and the entities take it, once the scene is in Edit mode. Materials follow the rule of a reimport: an existing `.lumat` of the same name is kept.

## Importing

### Models

Extensions (`Lunex/src/Assets/Mesh/MeshImporter.cpp`): `.obj .fbx .gltf .glb .dae .3ds .ply .stl`. Loading is in two halves:

1. CPU, any thread: `LoadModelData` (`Lunex/src/Resources/Mesh/ModelImport.cpp`) gives a `ModelData` (`ModelData.h`): vertices, indices, bones, shape keys, materials, texture references with their sRGB flag, skeleton, clips and lights. From the model cache, else Assimp (`ImportModelData`).
2. Main thread: `Model` (`Model.cpp`, `Model::Build`) looks for the textures next to the model and makes the meshes and textures.

`SceneSerializer::Deserialize` first gives the mesh assets the scene names to `MeshAsset::Preload`, which does half 1 for them in parallel on the job system. Prefabs, spawns and `FilePath` models do both halves when they load.

**Model cache** (`Cache/Models` in the project, `ModelCache.h`): one `.lxmd` per source file (path from the project folder) and import options. Used only while the size and write time of the source, of the `.bin` buffers of a glTF and of the `.mtl` of an OBJ are those it was made from, and the format and Assimp versions match; a damaged or cut entry (checksum, counts and indices are checked) is imported again. Textures are kept as the model writes them, so a moved project keeps its cache. No project: no cache. Deleting the folder is safe. A change to what the importer makes must bump `kVersion` in `ModelCache.cpp`. Entries of files or options no longer used are not removed.

The import dialog (`Lunex-Editor/src/Panels/MeshImportModal.cpp`) takes one or several files and shows each model in 3D with its size, a person next to it, its contents and its own settings (`ModelPreview.h`). Its clips play from the Animations tab (shape keys do not move there); in Vulkan, Triangles draws its edges and Distance shows it with the triangles it has from that far on a screen of 1080 lines (`ModelDetail.h`). Files are read on a worker (`MeshAsset::Reader`, then `MeshImporter::Import` with what it read, on the main thread); after Import the dialog closes and a note in the corner says how far it is. It writes only the `.lumesh`: the model file is read when the first entity that uses it loads, so **keep it in the project**. For a file from outside, "Copy into the project" (on by default) copies it with its buffers, materials and images to `Models/<name>` (`Lunex/src/Resources/Mesh/ModelFiles.h`). Entities share it: `MeshAsset::LoadShared` and `MaterialRegistry::LoadCurrent` return the one in memory until its file changes; who is going to change a mesh asks for its own copy (`MeshComponent::OwnModel`).

| Option (`MeshImportSettings`) | Default |
|---|---|
| `Scale`, `Rotation` (degrees), `Translation`, baked into vertices. The dialog has unit presets | 1, 0, 0 |
| `GenerateNormals`, `GenerateTangents`, `OptimizeMesh`, `FlipUVs` | true, true, true, false |
| `WeldVertices`: joins vertices that are the same (`Lunex/src/Resources/Mesh/VertexWeld.h`). Some FBX repeat them for each triangle and could not be simplified. It changes the number of each vertex, so an asset without the key reads false and stays as it was until it is reimported with it | true |
| `ImportMaterials`, `ImportLights` | true, true |
| `Collision`: none, static triangle mesh, dynamic convex hull | none |

- No unit or up-axis conversion of its own: set Units; Z-up files usually need rotation X = -90.
- Produced: submeshes; skeleton (up to 8 influences per vertex); clips and shape keys (clips only with a skeleton); directional, point and spot lights (child entities when placed).
- Not imported: cameras, ambient and area lights.
- Materials are written when the mesh is first put on an entity, not at import: `.lumat` files in `Materials/<model>` next to the model (`Lunex/src/Assets/Materials/MaterialImporter.cpp`). An existing `.lumat` of the same name is kept.
- Textures are looked for where the model says, then by file name next to it, in its `textures` and `maps` folders and in `../textures` (`Lunex/src/Resources/Mesh/TextureReference.cpp`). Embedded ones are extracted to `<model>.textures/`.
- Reimporting over a `.lumesh` keeps its ID.

### Textures, HDR, fonts, audio

| Topic | Fact |
|---|---|
| Decoded images | what `stb_image` reads: PNG, JPG, BMP, TGA, Radiance `.hdr` (`Lunex/src/Renderer/Texture.cpp`, `Texture2D::DecodeFromFile`) |
| Not decoded | `.exr`, `.ktx`, `.ktx2`, `.dds`, although the editor lists or offers some of them |
| Colour space | decided by the use: colour maps and sRGB image nodes are sRGB, data maps linear |
| Compression | BC4 (one channel), BC1 (opaque), BC3 (alpha), mips made on the CPU (`Lunex/src/Renderer/Textures/BlockCompression.h`); HDR stays RGBA16F |
| Cache | `Cache/Textures` in the project, keyed by path, checked against file size and time (`TextureDiskCache::Read`) |
| Video memory | whole while it fits. Past Settings > Rendering > Performance > Video Memory Limit (0.9 of what the system gives), textures that are far away or hidden lose their largest levels and get them back from the cache when they are needed (`Lunex/src/Renderer/Textures/TextureStreaming.h`, what to take out and bring back in `TexturePlan.h`; Vulkan, and only what has its compressed copy in the project cache). `Texture2D::GetWidth` stays the size of the file |
| HDR environment | the world's node graph, edited from the World settings page |
| Fonts | `.ttf`, `.otf`; an empty or unreadable path gives the engine font (`Lunex/src/Renderer/Text/FontLibrary.h`) |
| Audio | WAV, MP3, FLAC, OGG, AIFF, AU through miniaudio; AAC, M4A, WMA, Opus and others through Windows Media Foundation (`Lunex/src/Audio/AudioAsset.h`, `AudioAsset::Extensions`). Wwise is optional |

## Materials

Every material is a node graph. A file without one gets a graph built from the flat parameters when loaded (`MaterialAsset::EnsureNodeGraph`). With a graph, the graph is the truth: the flat parameters are baked from it as a fallback, so change the graph, not the setters.

Fields: albedo, metallic, roughness, specular, emission colour and intensity, normal intensity, subsurface colour and amount, UV tiling and offset, seven texture maps with multipliers, detail normals, a channel-packed texture, the graph. GPU side: [Rendering guide](RENDERING_GUIDE.md).

Create and assign in engine code:

```cpp
Ref<MaterialAsset> material = CreateRef<MaterialAsset>("Red");
material->SetAlbedo({ 1.0f, 0.0f, 0.0f, 1.0f });
material->SaveToFile(path);                       // sets the asset's path
MaterialRegistry::Get().RegisterMaterial(material);
entity.GetComponent<MaterialComponent>().SetMaterialAsset(material);
```

Per-entity values go to the component's instance (`Lunex/src/Resources/Render/MaterialInstance.h`), not to the asset. Scripts use `material.SetColor`, `SetRoughness`... and `material.SetParameter("Wetness", 1.0f)`. A parameter name is the `Name` of a Value or RGB node, or the name of an unlinked Principled BSDF input. In the editor: Material > **Only This Object** lists the named Value and RGB nodes, and "+ Change a Value" any socket of the surface; the rest keeps following the material. What an entity changes, and nothing else, is saved with the scene (`Parameters` and the flat values of `MaterialComponent`).

### Add a material node type

Follow Checker Texture (`CheckerTexture`):

1. The type name constant in `Lunex/src/Assets/Materials/MaterialGraph.h`.
2. Sockets, enums, visibility: `reg(...)` in `Lunex/src/Assets/Materials/NodeTypes/TextureNodeTypes.cpp` (one file per category).
3. GLSL: an emitter and `registry.Add` in `Lunex/src/Assets/Materials/Codegen/Nodes/TextureNodes.cpp`.
4. Helper functions in `Lunex-Editor/assets/shaders/material_graph` (`noise.glsl` has the checker). A new global must be declared in every shader wrapper ([Rendering guide](RENDERING_GUIDE.md)).
5. If it makes a pattern or colour: the CPU version in `Lunex/src/Assets/Materials/MaterialGraphSampler.cpp` (the `Supported` list and the evaluation), used by sculpt brush masks.

## Geometry nodes

- `.lugeo` holds one graph; `GeometryNodesAsset::GetOrLoad` shares it between the editor and all entities.
- `GeometryNodesComponent` has the graph path and the entity's own values of the graph's Group Input sockets (`Values` for numbers, `Texts` for strings and materials).
- `Lunex/src/Scene/Systems/GeometryNodesSystem.h` evaluates on a worker and shows the result through the entity's `MeshComponent`; again only when the graph, the values, the input mesh, an object read by Object Info or the used time changes. The result is not saved.
- What the graph can see of the scene: the entity's own mesh and its Curve (both come in through the first Geometry input), another entity with Object Info (its mesh and its Curve) and the ground of a terrain with Sample Terrain (no name: the terrain of the entity). It runs again when any of them changes (`Lunex/src/Scene/Systems/GeometryNodes/GeometryEvaluationInputs.cpp`).
- Normals of an imported model go through the nodes (`Lunex/src/Geometry/Conversion/ModelNormals.h`): hard edges and leaning normals are kept in two corner attributes, `normal_group` and `normal_offset`, relative to the surface, so they follow a mesh that is moved, bent or subdivided. Set Shade Smooth drops them on the faces it touches. Meshes made by nodes have neither.
- `Lunex/src/Geometry/Nodes/SurroundingNodes.cpp`: Raycast, Geometry Proximity, Sample Nearest Surface (a tree of boxes, `Lunex/src/Geometry/Data/MeshSearch.h`), Sample Terrain, and Fracture Mesh, which gives each piece as an instance. Particles Feed Gas makes the particles of the graph leave fire or smoke in the Gas Domain they cross. Set Curve Normal keeps what follows a curve level.
- Starters written in C++ with `Lunex/src/Geometry/Asset/GraphSketch.h`: `ParticleEffectGraphs.cpp` and `CurveGraphs.cpp` (road, fence, pipe, railway, line of fire).
- Evaluator: `Lunex/src/Geometry/Evaluation/GeometryEvaluator.h` (`GeometryNodes::Evaluate`).
- **Particles** are part of the geometry that goes through the nodes (`GeometrySet::Emitters`, `Lunex/src/Geometry/Data/ParticleEmitter.h`; category "Particles", `Lunex/src/Geometry/Nodes/ParticleNodes.cpp`). Particle Emitter makes one from a mesh, a curve, points or instances; the values of its Birth and Shape groups are fields read where each particle is born. Forces, Turbulence, Attractor, Vortex, Collide, Over Life, Sprite and Trail change those that pass through them; Join Geometry puts several in one effect. The entity runs them (`GeometryNodesComponent::State.Particles`, `Lunex/src/Scene/Components/ParticleEffect.h`); an emitter keeps its particles when the graph runs again, matched by the node that made it. Starters: `Lunex/src/Geometry/Asset/ParticleEffectGraphs.cpp`.

### Add a geometry node

Follow Decimate (`Geo.Decimate`): in the category's Register function (`Lunex/src/Geometry/Nodes/MeshOperationNodes.cpp`), call `defs.Add` with type name, title, category, colour, width, a build lambda (sockets) and an exec lambda (`ExecContext`: `Geometry`, `Int`, `Float`, `Output`). The algorithm goes in `Lunex/src/Geometry/Operations`. A new category file needs its Register function declared in `Lunex/src/Geometry/Nodes/NodeDefinitions.h` and called in `NodeDefinitions.cpp`; add the file, then run premake.

## Nature: plants, rocks and crystals

A `.lunature` is a `Nature::Recipe` (`Lunex/src/Nature/Recipe.h`): a tree of parts, each of a kind (`Kind`: Stem, Leaf, Body, Plate, Rock, Crystal, Model, Lichen) that puts its pieces on the ground or on the pieces of another part. A grass blade is one part; the oak is trunk, limbs, branches, twigs and leaves.

- **Values.** `Lunex/src/Nature/Params.cpp` describes every one (name, group, limits, usual value, the kinds that have it). The panel, the file and the builder read that table: a new value is one line there and its use in `Lunex/src/Nature/Parts/`. The file has only what differs from the usual value.
- **Building.** `Nature::Build` (`Lunex/src/Nature/Builder.h`) has no state and no GPU: it runs on a worker (`Nature::Growing`), can be stopped, and the same recipe and seed give the same shape. `Nature::Finish` makes the model on the graphics thread. `Nature::Garden` shares one result between all the entities with the same file and variation.
- **Lichens** (`Parts/Lichen.cpp`) grow on the part they are on (and on `P::Reach` levels of its stems): shapes aggregated once on a flat sheet and laid on the carrier, never one colony inside another. Each lichen part takes at most an eighth of the triangles of the rest. `Shape::Colonies` says where they are.
- **Crown** (`Parts/Crown.h`). A stem of the ground with `P::Crown` trims all that grows on it to a shape (dome, sphere, cone, column, vase, umbrella) with its width, height and lowest leaves; `P::CrownFill` says how much grows in the shade inside. `P::Browse` keeps a part above a height, as a tree that cattle eat. Holm Oak uses both.
- **Joints and wear of rocks** (`Parts/Rock.cpp`). `P::Joints` cuts the stone in blocks with three families of fractures, `P::Wear` rounds its edges. A fracture is never thinner than a cell of the grid (`Field::Cell`), and the blocks come to the same height at it: a thinner step makes spikes in the mesh.
- **Up close** (`nature.glsl`). A skin is not seen to repeat: moved copies of its picture pass into each other by their height (`lnx_nature_copies`). Below about 6 mm per pixel the same picture, smaller, adds grain, and what is deep gets darker. All of it fades with the distance (`lnx_nature_near`).
- **Triangles.** They follow the real thickness of each stem and the Detail of each part, more than `kMaxTriangles` are not made, and what is far has its own levels (`Lunex/src/Nature/Parts/Far.cpp`): fewer and larger leaves that cover the same area, because a simplifier deletes loose leaves. They reach the renderer through `Mesh::SetLods`.
- **Looks.** Each part has a material made of nodes (`Lunex/src/Nature/Looks.h`) with the nodes Nature Surface, Nature Growth and Nature Glow (category Nature, `Lunex-Editor/assets/shaders/material_graph/nature.glsl`). "Edit As Nodes" writes it to a `.lumat` that the part uses from then on. Vertex colour and the second UV carry what those nodes need: do not overwrite them.
- **A new species** is a function in `Lunex/src/Nature/Presets.cpp`; `Lunex-Tests/src/suites/NatureTests.cpp` builds them all. With `NATURE_OBJ=<folder>` the suite also writes each one as OBJ.
- **Scans.** 44 folders `Lunex-Editor/assets/nature/<Name>/`, about 69 MB, all CC0 from ambientCG and Poly Haven, listed in `SOURCES.md`; `scan.yaml` says what each one is. 19 are skins (bark and stone): a repeating photograph with its `relief.pgm`, whose height shapes the mesh itself (`Parts/Stem.cpp`, `Parts/Rock.cpp`). 25 are cuts (leaves, petals, grass, twigs): their outlines in `cuts.txt` are real triangles in three levels, not cards.
- **Photo of a part.** A part names its scan in `Part::Scan` (`Recipe.h`), chosen with Photo in the panel. "Its own colour" (`P::Tint`) goes from the photograph to the colors of the part. "None: drawn" uses the drawn `Pattern`.
- **Your own scan.** A folder with those files anywhere in the assets of the project shows up in the picker (`ScanPicker::Look`). `scripts/nature/make_scans.py <downloads> <output> [name...]` made the built-in ones and documents the files. The export packs the folder of each scan in use (`GameExporter.cpp`). `assets/nature/Moss` (`Nature::kMossScan`) goes with any recipe, because the materials use it without naming it in a file.
- **Wood.** What happened to a stem is in its values (`struct Wood` in `Parts/Stem.cpp`): knots and holes of lost branches, cracks of drying, bark that fell (`P::Bare`: that skin goes to a surface of its own, `Skin::Bare`), splinters, twisted fibres. Tunnel empties it from its ends and Open tears a side of it: both need an end that is Sawn or Broken (`IsOpen` in `Recipe.h`). The hollow ones give their walls to the collision (`Shape::Walls`), so one can crawl through.
- **Rocks.** `Parts/Rock.cpp` carves a field; Fused, Flakes and Chips give joined stones, broken layers and struck edges. Only the largest piece is kept: nothing floats.
- **3D models as parts.** `Kind::Model` puts a `.lumesh` (`Part::Mesh`) wherever a leaf could go (`Parts/Placed.cpp`), with its own materials.
- **From an atlas.** In the photo picker, New From Pictures (`ScanMakerWindow`, `Lunex/src/Nature/ScanMaker.h`) makes a scan of your images: it finds the pieces of an atlas, cuts their outlines in three levels and writes the folder in the project. Flat twigs with `P::Cross` 2 or 3 make a whole branch of crossed cards.
- **Careful with `Workshop::SurfaceOf`.** It may add a surface: a `Surface&` taken before is no longer good.
- **Geometry nodes.** The node Nature (`Geo.Nature`, category Input: Recipe, Variation, Size, Detail, As Instance) gives the mesh of a recipe with its materials (`Lunex/src/Nature/NatureGeometry.h`); As Instance gives one instance to put on points. The result is one realized mesh, without wind and without the plant's own levels or voxels, so many copies weigh a lot: for a forest use the scatter brush.
- **Hair.** `Lunex/src/Nature/Hair.h` (`GrowHair`) puts strands, cards of a scan, 3D models or a whole recipe on the skin of any mesh: see `HairComponent` in the [ECS guide](ECS_GUIDE.md).
- **Foliage.** The leaves and stems of a plant are marked with `Mesh::SetFoliage`: see voxel foliage in the [Rendering guide](RENDERING_GUIDE.md).

## Animation

- Clips come from the model, then from `AnimationAssets` (`.luanim`, `.luaction`); `ClipIndex` counts across both (`Lunex/src/Scene/Systems/AnimatorClips.h`).
- A `.luanimgraph`, when set in `Graph`, picks and blends the clips (by name or path) instead of `ClipIndex`.
- A `.lurig` is linked by `RigComponent` and applied after the clip.
- Tracks are by bone name, so clips work on any skeleton with the same names; for other naming, retarget in the Animator inspector (`AnimatorClips::Retarget`).

From FBX or glTF to a driven character:

1. Put the model and its textures in the project; import it (double click) and add it to the scene.
2. The entity of a model with bones is created with an Animator; add one to an entity that was there from before (without it, the scale and rotation of the import do not reach the model).
3. In its inspector press "Graph From Clips": one state per clip and an Int parameter `clip`. "New Graph" makes a Locomotion state machine to build yourself; add parameters in the graph panel.
4. Set the parameters from a script (`animator`, see [API reference](API_REFERENCE.md)): `animator.SetInt("clip", 1);`. Play one-off clips with `animator.PlayMontage`.
5. Press Play, or enable Preview In Editor.

## Writing asset files by hand or from a script

All `.lu*` files above are YAML except `.lunav`. Vectors are `[x, y, z]`, entity rotations are radians. IDs are any unique non-zero 64-bit integers. Templates: `Lunex-Editor/src/Panels/ContentBrowser/AssetTemplates.cpp`.

Scene (`Scene` and each `Entity` ID are required; missing component fields keep their defaults; unknown keys are ignored; a repeated ID is replaced):

```yaml
Scene: Test
Version: 3
Entities:
  - Entity: 1001
    TagComponent:
      Tag: Red Cube
    TransformComponent:
      Translation: [0, 0, 0]
      Rotation: [0, 0, 0]
      Scale: [1, 1, 1]
    MeshComponent:
      Type: 0
    MaterialComponent:
      MaterialAssetID: 2001
      MaterialAssetPath: C:/Games/MyGame/Assets/Materials/Red.lumat
```

`Type: 0` is the cube primitive. `MaterialAssetPath` is relative to the assets (see [paths](#paths-stored-in-files)).

Material (`Material.ID` and `Material.Name` are required; an `Albedo` has four values):

```yaml
Material:
  ID: 2001
  Name: Red
Properties:
  Albedo: [1, 0, 0, 1]
  Metallic: 0
  Roughness: 0.5
```

Do not copy a `.lumat` outside the editor without changing its ID: scenes find materials by ID first, so two files with one ID get mixed up. The content browser's duplicate and copy/paste give the copy a new ID (`GiveNewAssetIDs` in `Lunex/src/Assets/Core/AssetIdentity.cpp`).

For graph assets (`.lugeo`, `.lublueprint`, `.lubehavior`, `.luanimgraph`) start from a file the editor made; a node of an unknown type is dropped on load.

## Add a new asset type

Follow the behavior tree:

1. Class with `Save`, `Load`, `GetOrLoad`, `CreateNew` and an extension constant: `Lunex/src/AI/BehaviorTree.h`. Check the file time in `GetOrLoad` (or use `FileCache`). Add the files, then run premake.
2. A component with a path string, its serializer and its system ([ECS guide](ECS_GUIDE.md)). Read the path through `Project::ResolveAssetPath`.
3. `Lunex-Editor/src/Panels/ContentBrowser/AssetFileTypes.cpp`: a row in `kTypes` (and `kFolderKinds`, `DisplayName` if wanted).
4. `ContentBrowserPanel.cpp` (same folder): an entry in `kAssetKinds` (`Lunex-Editor/src/Panels/ContentBrowser/ContentBrowserPanel.cpp`) and a branch in `ContentBrowserPanel::OpenAsset`.
5. The panel with static `CreateIn` and `Open`: `Lunex-Editor/src/Panels/BehaviorTreePanel.cpp`.
6. `Lunex-Editor/src/Editor/EditorLayer.h` and `.cpp`: the panel member, `SetContext`, `OnImGuiRender`.
7. Inspector with a drop target and "new" button: `Lunex-Editor/src/Panels/Properties/Inspectors/BehaviorTreeInspector.cpp`.
8. Export needs nothing for a file under the assets. A binary format: add its extension to `IsBinaryFormat` in `Lunex/src/Project/Export/AssetPack.cpp` and to the list in `GitRepository.cpp`.

No value in `AssetType` is needed (the behavior tree has none).

## Export

An exported game carries what `Cache/` already has for the files it packs: the textures compressed, the models imported and their triangle groups (`AddCache` in `GameExporter.cpp`, the profile's `IncludeCache`, "Prepared assets" in Build Profiles). The pack keeps write times (`AssetPack::Entry::Time`, format version 2; version 1 is still read) and the entries are named from the project folder, so `TextureDiskCache` and `ModelCache` take them as good where the game unpacks. What was never loaded in this project (the export log says how many images) is made on the player's first start. **[run]** 2026-12-27, TOLLWORKS, first start of a new player: 193 s without, 68 s with (24 of them unpacking; the driver had part of its own shader cache in the second case), second start 17 s.

An image whose prepared texture goes in the pack is replaced by a **stand-in**: 16 bytes with its name, its write time and the size it had (`TextureDiskCache::StandInFor`, `IsStandIn`). What reads the pixels of an image on the CPU (graph nodes, average colours, skies) takes them from the prepared texture (`TextureLibrary::LinearPixels`): code that opens an image of the project by itself must do the same. "Original images" in Build Profiles (`KeepImages`) keeps them, for a game that reads the files itself. **[run]** 2026-12-27, TOLLWORKS: 3937 MB instead of 5163; the images look the same and the loading time is the same within what it varies.

Commands and output: [Build and test](BUILD_AND_TEST.md). What goes in (`Lunex/src/Project/Export/GameExporter.cpp`, `GameExporter::Export`):

- **The whole asset folder**, used or not, except: sources and build files (`SkipAsset`), the profile's excluded folders, disabled and editor-only plugins, and model files whose name no text file mentions.
- Script DLLs, compiled from the `ScriptPath` entries of `.lunex` and `.luprefab` files.
- Engine shaders, fonts and a few other engine files.
- Files outside the assets that a packed text file names by absolute path (their folder too, up to 512 MB). A path built in code is not seen.
