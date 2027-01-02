# ECS guide

How scenes, entities, components and scene systems work inside the engine; open it before changing `Lunex/src/Scene`.

Checked against commit `aea176a` (2026-12-22).

Game code does not use these classes. Scripts, blueprints and plugins use the API in [API reference](API_REFERENCE.md).

## Model

- `Lunex/src/Scene/Scene.h` (`Scene`) owns one EnTT 3.15 `entt::registry` and the list of systems.
- `Lunex/src/Scene/Entity.h` (`Entity`) is a handle: an `entt::entity` plus a `Scene*`. Copy it freely.
- Every entity gets an `IDComponent` (UUID), a `TransformComponent` and a `TagComponent` (name, "Entity" if empty) in `Scene::CreateEntityWithUUID`.
- The hierarchy is data: `RelationshipComponent` holds the parent UUID and child UUIDs.

## Entity API

```cpp
template<typename T, typename... Args> T& AddComponent(Args&&... args);
template<typename T, typename... Args> T& AddOrReplaceComponent(Args&&... args);
template<typename T> T&   GetComponent();
template<typename T> bool HasComponent();      // false for a null or destroyed entity
template<typename T> void RemoveComponent();
UUID GetUUID();
const std::string& GetName();
Scene* GetScene() const;
operator bool() const;                         // only "not null": see traps
```

## Scene API

| Area | Signatures |
|---|---|
| Entities | `Entity CreateEntity(const std::string& name = std::string())`, `Entity CreateEntityWithUUID(UUID uuid, const std::string& name = std::string())`, `void DestroyEntity(Entity)`, `Entity DuplicateEntity(Entity)` |
| Lookup | `Entity GetEntityByUUID(UUID)`, `bool IsEntityValid(Entity) const`, `GetAllEntitiesWith<Components...>()` (returns the EnTT view) |
| Hierarchy | `void SetParent(Entity child, Entity parent)`, `void RemoveParent(Entity child)`, `Entity GetParent(Entity)`, `std::vector<Entity> GetChildren(Entity)`, `bool IsAncestorOf(Entity potentialAncestor, Entity entity)` |
| Transform | `glm::mat4 GetWorldTransform(Entity)`, `void SetWorldTransform(Entity, const glm::mat4&)` |
| Camera, visibility | `Entity GetPrimaryCameraEntity()`, `void SetPrimaryCamera(Entity)`, `bool IsHidden(entt::entity)` |
| Run | `OnRuntimeStart()`, `OnRuntimeStop()`, `OnSimulationStart()`, `OnSimulationStop()`, `OnUpdateRuntime(Timestep)`, `OnUpdateSimulation(Timestep, EditorCamera&)`, `OnUpdateEditor(Timestep, EditorCamera&)`, `OnViewportResize(uint32_t, uint32_t)` |
| Pause, time | `SetPaused(bool)`, `IsPaused()`, `StepFrame()`, static `SetTimeScale(float)`, `GetTimeScale()`, `RequestQuit()`, `ConsumeQuitRequest()` |
| Systems | `GetSystem<T>()`, `GetContext()`, `GetMode()`, `DispatchEvent(const SceneSystemEvent&)` |
| Copy | `static Ref<Scene> Copy(Ref<Scene>)` |

## Traps

| Trap | Detail |
|---|---|
| Component asserts are Debug only | `AddComponent` twice, `GetComponent` or `RemoveComponent` of a missing component stop a Debug build; Release goes on with undefined behaviour. Test with `HasComponent` first, or use `AddOrReplaceComponent`. |
| A destroyed handle still tests true | `if (entity)` only checks for null. Use `Scene::IsEntityValid`. |
| Component references move on removal | Removing a component, or destroying an entity, moves another component of the same type into the freed slot. Do not keep a `T&` across removals. |
| `DestroyEntity` ignores the hierarchy | Children keep a dangling parent UUID and the parent keeps the child's. The caller fixes it: `Lunex-Editor/src/Editor/Entities/EntityOperations.cpp` (`EntityOperations::DeleteSelection` reparents, `DestroyRecursive` removes the subtree, after `RemoveParent`); `Lunex/src/Scene/Systems/BlueprintSystem.cpp` removes children first. |
| Removal has no hook | There is `OnComponentAdded`, no "removed" counterpart. |
| An ID is given once | `GetEntityByUUID` reads a map kept by the registry's signals of `IDComponent` (added, destroyed). Do not write `IDComponent::ID` of a living entity: the map would not know. |
| `TransformComponent` is local | Children inherit position, rotation and scale. For the world: `GetWorldTransform`, `GetWorldPose` (position, angles, scale), `GetCameraTransform` (no scale, for a view matrix); to write it: `SetWorldTransform`, `SetWorldPose`, `SetWorldPosition`. `SetParent` and `RemoveParent` keep the place in the world. |
| Global state | World (sky, hour of the day, clouds, fog) is `World::Get()`, shadows are `ShadowSystem::Get()`, time scale is static. They are not per `Scene`. |
| `Scene::Copy` is entities and components | It keeps UUIDs and viewport size, not the pause flag or any system state. A new component is copied only if it is in `AllComponents`. |

## Modes and frame

`Lunex/src/Scene/Core/SceneMode.h`: `Edit`, `Play`, `Simulate` (physics, no scripts), `Paused`.

| Call | Effect |
|---|---|
| `PreloadSystems` | `ISceneSystem::OnPreload` of the systems that have something left, one step ([Changing scenes](#changing-scenes)) |
| `OnRuntimeStart` | Mode `Play`, time scale 1, `ISceneSystem::OnRuntimePrepare` on every enabled system (what the scripts may ask for in their `Start`: the navigation mesh, the sequences, the mixer) and then `ISceneSystem::OnRuntimeStart(SceneMode::Play)` on every enabled system |
| `OnSimulationStart` | Mode `Simulate`, the same call with `Simulate` |
| `OnRuntimeStop` / `OnSimulationStop` | `OnRuntimeStop()` on all systems, mode `Edit` |
| `OnUpdateRuntime` | `Input::BeginFrame`, systems with `min(ts, kMaxFrameTime) * time scale`, then renders the primary camera |
| `OnUpdateSimulation` | Systems (no time scale), renders the editor camera |
| `OnUpdateEditor` | Systems active in `Edit`, renders the editor camera |

- Pause is a flag (`SetPaused`), not `GetMode()`: while paused, systems run with `ts = 0` and mode `Paused`. `StepFrame` runs one frame of 1/60 s (times the time scale in Play) in the real mode. A game's own pause is time scale 0.
- Editor: `Lunex-Editor/src/Editor/Scene/SceneSession.cpp` (`SceneSession::Play`, `Simulate`, `Stop`, `Update`). Play and Simulate run a `Scene::Copy`; the edited scene is untouched.
- Game: `Lunex-Runtime/src/GameSession.cpp` (`GameSession::Start`, `Update`, `ChangeScene` for scene changes).
- `Scene` only calls `OnUpdate`. `OnFixedUpdate` is not driven by `Scene` (`PhysicsSystem2D` calls its own; `PhysicsSystem3D` steps in `OnUpdate`). `OnLateUpdate` has no caller.

## Changing scenes

`Lunex/src/Scene/SceneLoader.h` (`SceneLoader`) gives the next scene to whoever changes it (`GameSession::ChangeScene`, `SceneSession::SwapRuntimeScene`): ready, half ready, or read at once when nobody asked for it before. `PreloadScene(path)` in a script asks for it.

### Loading screen

`Lunex/src/Scene/SceneChange.h` (`SceneChange`) carries a running game to its first scene and to any other: `GameSession` and `SceneSession` own one each, so the editor's Play shows what the game will. A change asked for with `LoadScene`, a button of the interface or a saved game goes through it unless the scene is ready (`PreloadScene`) or `Enabled` is off.

1. The scene that plays is paused (`Scene::SetPaused`) and the screen comes in. A scene that is ready within 0.12 s is changed without one.
2. `SceneLoader` works 14 ms a frame. In the exported game the old scene is not drawn once nothing of it is seen.
3. The scene is changed. The new one is drawn, paused, until its shaders are compiled (Vulkan: materials, and the path tracer's), 120 s at most.
4. The screen goes away, at once or after a key (`WaitForKey`), and the game goes on. `--host`, `--join`, `--exec` and `--frames` of the exported game count from here.

In a multiplayer game nothing is paused, and no key is waited for: the connection has to be attended.

How it looks: `LoadingScreenConfig` (`Lunex/src/Interface/LoadingView.h`), section `LoadingScreen` of the project file, edited in Settings > Project > Loading Screen. `Interface` is a scene whose canvases replace the built-in look; these variables of the interface are for it: `loading.progress` (0 to 1), `loading.percent`, `loading.stage`, `loading.detail`, `loading.scene`, `loading.tip`. The stages are translated with keys such as `loading.loading_models` and `loading.compiling_shaders`.

| Stage | Where | What |
|---|---|---|
| Reading | IO worker | The file into YAML (`SceneReader::Parse`, `Lunex/src/Scene/Serialization/SceneReader.h`) |
| Files | main | The mesh assets the entities name (`.lumesh`), one a step |
| Models | IO worker, then main | The data of each model (`MeshAsset::ReadAhead`), then its GPU resources (`MeshAsset::Accept`, `GetModel`), one file a step |
| Entities | main | One entity a step (`SceneReader::ReadSome`) |
| Systems | main, some on a worker | `ISceneSystem::OnPreload` of each system, a step at a time. On a worker: collision shapes (`MeshShapes`), tiles of the navigation mesh, images of the interface (`UIPreload`), scripts that changed (`ScriptingEngine::CompileAhead`). On the main thread: animation clips and graphs, models that are written into (shape keys), particle resources, meshes to the GPU, and what the rays need of them (`VulkanSceneRenderer::PrepareTraced`) |

Decisions, and what they cost:

- **The new scene touches nothing global until it is taken.** `World` and the shadows are one for the engine: `LoadedScene::ApplySettings` puts them in place after the old scene stopped. Its scripts are bound in `OnRuntimePrepare`, not when the `Scene` is made.
- **The main thread works at most about 3 ms a frame on it, in whole steps**: an entity or a model that takes longer holds that frame. The log line `Scene '...' ready in` gives the longest step.
- **Long jobs go through `JobSystem::ScheduleIO`** (or `ScheduleIdle` when nobody waits for the result: it runs behind the others and is dropped at shutdown), never `Schedule`: a thread that waits for a counter runs jobs of the second kind, and the main thread would end up reading a file.
- **What a system did not get to do ahead, it does as always.** `OnPreload` only fills what the first update would fill, so a scene behaves the same with it and without it.
- A navigation mesh that is not baked is made ahead from the scene as the file has it. The first time the running game asks for it, `Navigation::InputSignature` is compared: if a saved game or a `Start` moved, added or removed static geometry, volumes, modifiers or links, the mesh is made again, on the main thread as always. Vertices written in place (cloth, shape keys, terrain) are not in the signature.
- **Bodies are not made ahead**: there is one physics world. Their shapes are, and bodies of one model at one scale share theirs (`Lunex/src/Physics/MeshShapes.h`).
- **The old scene is destroyed afterwards, a few entities a frame** (`SceneLoader::LetGo`, `Scene::DestroySome`), and the text of the new one on a worker.
- Not made ahead: the `Start` of the scripts and what it asks for (models it loads, entities it spawns), a sky image that differs, terrains, geometry nodes, sounds, meshes whose alpha depends on the UV (their ray tracing structure).

## Systems

Registered in `Lunex/src/Scene/Scene.cpp` (`Scene::InitializeSystems`), then sorted by priority with `std::sort`: **systems with equal priority have no guaranteed order**. Sources are in `Lunex/src/Scene/Systems/`. "Physics modes" means Play and Simulate. All are Done.

| Priority | System | Runs in | Does |
|---|---|---|---|
| 45 | `TerrainSystem` | all | Terrain heights into meshes |
| 50 | `GeometryNodesSystem` | all | Geometry node graphs |
| 50 | `NatureSystem` | all | Builds the `.lunature` of each `NatureComponent` on a worker and shows it through the entity's mesh. Sets `MeshComponent::Wind` |
| 90 | `NetworkReceiveSystem` | Play, Paused | Applies received multiplayer state |
| 95 | `GameplaySystem` | Play | Contacts, interaction |
| 96 | `PerceptionSystem` | Play | AI sight and hearing |
| 97 | `BehaviorSystem` | Play | Behavior trees |
| 99 | `PluginSystem` | Play, Paused | Plugin scene hooks |
| 100 | `ScriptSystem` | Play | C++ scripts, `NativeScriptComponent` |
| 100 | `BlueprintSystem` | Play | Blueprints |
| 150 | `SequenceSystem` | Play | Cinematics |
| 160 | `RouteSystem` | all | Walks the entities with a Route along their curve (Play); keeps those in the mode Held in their place on it (always) |
| 170 | `NavigationSystem` | Play | Navmesh agents. An obstacle that appears, goes or stops elsewhere remakes on workers only the tiles it touches (`NavMesh::RebuildTiles`) |
| 190 | `CharacterSystem3D` | Physics modes | Character controllers |
| 200 | `PhysicsSystem2D` | Physics modes | Box2D |
| 200 | `PhysicsSystem3D` | Physics modes | Bullet |
| 199 | `ForceFieldSystem` | all | Winds, pushes, magnets, whirlwinds. Pushes the rigid bodies in every physics step, as a `PhysicsTick` of `PhysicsSystem3D`; cloth, soft bodies, water, particles and gas ask it (`Gather`, `For`, `At`) |
| 210 | `DestructionSystem` | all (editing: the pieces it will have) | Objects that break. Also works inside every physics substep, as a `PhysicsTick` of `PhysicsSystem3D` |
| 212 | `SoftBodySystem` | all (editing: its cells, when selected) | Meshes that give way. Solved in every physics step, as a `PhysicsTick` of `PhysicsSystem3D`: it pushes rigid bodies and is pushed by them |
| 213 | `WaterSystem` | all (editing: level water, without waves) | Lakes, rivers, jets and spills. Solved in every physics step, as a `PhysicsTick` of `PhysicsSystem3D`: it holds up and carries rigid bodies, soft bodies and characters, and they move it |
| 214 | `LooseGroundSystem` | all (editing: it lies on the ground, still) | Snow, sand, ash and mud. Finds the ground on a worker (`Navigation::GroundLater`; again every 0.4 s), solves in every physics step as a `PhysicsTick` of `PhysicsSystem3D`: bodies sink in it and are held by a constraint of its own (`Holding`), feet of humanoid skeletons and capsules leave prints, force fields that act on the ground carry it (`LooseField::Blow`). `Find`, `Dig`, `Pour`, `Blast`. Stopping puts it back |
| 300 | `AnimationSystem` | all | Animators, skinning |
| 300 | `VolumeSystem` | Play, Simulate | Volume noise drift |
| 300 | `ParticleSystem` | all but Paused | Particles |
| 300 | `GasSystem` | all but Paused | Time of gas domains and sources; evaluates the graph of those with an `Asset` (`.lusim`), starts their shock waves, and pushes the rigid bodies in a liquid |
| 300 | `ClothSystem` | Edit, Play, Simulate | Cloth. In Play, cloth that looks small or is behind the camera takes a step every 2 to 4 frames |
| 300 | `CableSystem` | Edit, Play, Simulate | Ropes and wires between two entities (`CableComponent`). Editing, they hang as they rest (a catenary, `Physics/Cable/CableRope`); running, they swing, lie on things and feel the fields of the cloth. One that Holds limits how far its two bodies get, in every physics step (`PhysicsTick`, `HoldWithRope`, the same as a Rope joint). `Ends`, `LineOf`, `LengthOf`, `SetLength`, `Push`, `Blast` |
| 350 | `RagdollSystem` | Physics modes | Ragdolls |
| 360 | `BoneAttachmentSystem` | all | Puts what has a `BoneAttachmentComponent` on its bone, after the clip and the ragdoll |
| 450 | `SequenceCameraSystem` | Play | Cinematic camera, after everything moved |
| 470 | `DecalSystem` | all | Materials of the decals, and the marks that the game leaves (`Spawn`: they follow what they are on, grow old and go) |
| 480 | `NetworkSendSystem` | Play, Paused | Sends changed multiplayer state |
| 460 | `HairSystem` | all | Grows the hair of each `HairComponent` on the mesh of its parent, on a worker, and again when the mesh, its vertex groups or the style change. On a skinned one it goes with its bones. With `Physics` its strands are chains that it steps and puts after the bones in the palette of the mesh (`MeshPieces`) |
| 500 | `AudioSystem` | Play, Simulate, Paused | Sources, listener, reverb, music, and what is heard of fire, blasts and water without any source (`NatureSounds`) |
| 1000 | `SceneRenderSystem` | all | Rendering, see [Rendering guide](RENDERING_GUIDE.md) |

`Lunex/src/Scene/Systems/UISystem.h` (`UISystem`) is **not** a scene system. It is a static helper that lays out and draws the game interface, called by `Lunex-Runtime/src/RuntimeLayer.cpp`, `Lunex-Editor/src/Viewport/GameUIOverlay.cpp` and `Lunex-Editor/src/Panels/UIEditorPanel.cpp`.

## Components

Headers are in `Lunex/src/Scene/Components/`; `Lunex/src/Scene/Components.h` includes them all and lists `AllComponents`.

| Header | Components |
|---|---|
| `CoreComponents.h` | `IDComponent`, `TagComponent` (name), `TransformComponent` (local; rotation in radians), `RelationshipComponent`, `GroupComponent` (folder), `HiddenComponent` (not drawn; physics and scripts go on; `InGame` false: only while editing, set with `Scene::SetHidden`) |
| `RenderComponents.h` | `CameraComponent`, `LightComponent`, `EnvironmentComponent` (image lighting), `SpriteRendererComponent` (quad), `CircleRendererComponent`, `TextComponent` (world text) |
| `MeshComponents.h` | `MeshComponent` (model), `MaterialComponent`, `TextureComponent` (**deprecated**, kept for old scenes) |
| `GeometryComponents.h`, `TerrainComponents.h`, `VolumeComponents.h` | `GeometryNodesComponent`, `TerrainComponent`, `VolumeComponent` |
| `NatureComponents.h` | `NatureComponent` (`Recipe`, `Variation`, `Wind`: times what the air moves it, 0 still): owns the model of the entity's `MeshComponent`. A `MeshCollider3DComponent` of that entity uses its trunks and rocks, never its leaves |
| `HairComponent.h` | `HairComponent` (`Style`: strands, cards, models or nature, and its `Groom` when it was combed by hand (`Nature/HairGuides.h`, saved as text); `Material`, `Wind`, `Physics` (`Nature/HairChains.h`: off by default)): on a child of the entity with the mesh, one for each kind of hair. "Add > Hair" makes the child. Density, length and hold may follow a vertex group. With `Asset` (`.luhair`) style, physics and material come from the file |
| `CableComponent.h` | `CableComponent` |
| `PhysicsComponents.h` | `Rigidbody2DComponent`, `BoxCollider2DComponent`, `CircleCollider2DComponent`, `Rigidbody3DComponent`, `BoxCollider3DComponent`, `SphereCollider3DComponent`, `CapsuleCollider3DComponent`, `CylinderCollider3DComponent`, `ConeCollider3DComponent`, `MeshCollider3DComponent`, `CharacterController3DComponent`, `JointComponent`, `ClothComponent`, `RagdollComponent` |
| `ScriptComponents.h` | `ScriptComponent` (C++ scripts, several per entity), `BlueprintComponent`, `NativeScriptComponent` (**runtime only**: engine C++ `ScriptableEntity`, not saved) |
| `AnimationComponents.h` | `AnimatorComponent`, `RigComponent`, `ArmatureComponent` (engine-made skeleton), `BoneAttachmentComponent` (goes with a bone of its target, or of the nearest parent with a skeleton; `Offset` and `Rotation` are the data, the transform is worked out from them each frame and the undo history does not count it), `SkinWeightsComponent` (the vertex groups of any mesh, with bones or without: `Lunex/src/Animation/Skin/VertexGroups.h`), `ShapeKeysComponent` |
| `ParticleComponents.h`, `InterfaceComponents.h` | `ParticleSystemComponent`, `UICanvasComponent`, `UIElementComponent` |
| `DestructionComponents.h` | `DestructibleComponent` (breaks where it is hit). A copy starts whole |
| `SoftBodyComponents.h` | `SoftBodyComponent` (material, air, what holds it, detail). Not together with a `Rigidbody3DComponent`. A copy starts at rest |
| `WaterComponents.h` | `WaterComponent` (Lake: a rectangle, with `OnlyBasins` only where the ground closes round it, as in a fountain; River: along a `CurveComponent`; Jet; Spill: a thread along a curve, `Width` and `Radius` (its thickness)). `Flowing` and `StartsEmpty`: the tap of a jet or a spill. A copy starts still. `CharacterController3DComponent` has `Floats` and `SwimSpeed` |
| `DecalComponent.h` | `DecalComponent`: a material painted over what is in its box (the scale of the entity is its size, Y its depth); on what is still, on everything, or only on its parent |
| `PostProcessZoneComponent.h` | `PostProcessZoneComponent`: image settings of a place (everywhere, box or sphere: the scale of the entity is its size), with a fade distance, a weight and a priority |
| `ForceFieldComponent.h` | `ForceFieldComponent` (wind, push, attract, vortex, turbulence, thick air; everywhere, box, sphere or cone: the scale of the entity is its size). The math is `Physics/Fields/ForceField.h` and, the same, `assets/shaders/vulkan/shared/force_field.glsl` |
| `LooseGroundComponent.h` | `LooseGroundComponent` (Layer or Heap; seven presets with `ApplyLooseGroundPreset`). Its mesh and its material are made by the system: they are not saved. The simulation is `Physics/Loose/LooseField.h` (heights, no engine in it), its mesh `Physics/Loose/LooseMesh.h` |
| `StyleComponents.h` | `RenderStyleComponent` (a lighting shader and effects over the image, with their values). The first one that is on and not hidden counts for the scene |
| `GasComponents.h` | `GasDomainComponent` (box where fire, smoke or a liquid is simulated: the transform is its size; with `Asset` everything comes from a `.lusim` and the scale multiplies the size in it), `GasSourceComponent` (what feeds it; `Sound`: how loud its fire or its bang is). A copy starts empty; a move keeps its fire |
| `GameplayComponents.h` | `GameplayTagsComponent`, `InteractableComponent`, `InteractorComponent` |
| `AIComponents.h`, `CinematicComponents.h`, `NetworkComponents.h` | `BehaviorTreeComponent`, `SequenceComponent`, `NetworkObjectComponent` |
| `NavigationComponents.h` | `NavMeshVolumeComponent`, `NavModifierComponent`, `NavLinkComponent`, `NavObstacleComponent`, `NavAgentComponent`, `PerceptionComponent` |
| `RouteComponents.h` | `CurveComponent` (points in local space), `RouteComponent` (walks along a curve) |
| `AudioComponents.h` | `AudioSourceComponent`, `AudioListenerComponent`, `AudioReverbZoneComponent` ("Audio Zone": ambience and reverb of a sphere or a box), `AudioParameterComponent` (moves a game parameter), `MusicComponent` |
| `FootstepComponents.h` | `FootstepsComponent`: a sound at every step, by the surface under the foot (`FootstepSystem`) |

## Recipes

### Create an entity from engine code

Pattern from `EntityOperations::GroupSelection`:

```cpp
Entity door = scene->CreateEntity("Door");
door.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };   // already there
door.AddComponent<Rigidbody3DComponent>();
door.AddComponent<BoxCollider3DComponent>();
scene->SetParent(door, parent);                                               // keeps the world position
```

### Offset of a 3D collider

`Offset` of a 3D collider is in the axes of the entity and is multiplied by its scale, as `HalfExtents` is. The Bullet body is created at the center of the collider, which is also its center of mass; `CustomMotionState` and `RigidBodyComponent` convert, so `RigidBodyComponent::GetPosition` and `SetTransform` always speak of the entity. Code that uses the `btRigidBody` directly has to convert with `RigidBodyComponent::GetOffset` or `GetEntityFrame`, as `PhysicsSystem3D` does for joints: their anchors are relative to the entity. The `point` of `ApplyForceAtPoint` and `ApplyImpulseAtPoint` is measured from the center of mass. Mesh colliders have no offset.

### What the hit boxes of a ragdoll meet

While a `RagdollComponent` with `HitBoxes` is at rest, its limbs are bodies that follow the animation: casts and overlaps find them. `PairFilter` (`Lunex/src/Physics/PhysicsWorld.cpp`) gives them no pair with other hit boxes nor with static bodies made of triangles (the level): they cannot push each other and with a crowd they are nearly all the pairs of the world. Triggers and convex bodies still meet them. When the ragdoll is activated its limbs are ordinary bodies and fall on the level (`BodyOwner::SetHitBox`).

### Add a component type

1. Declare the struct in a header of `Lunex/src/Scene/Components/`. Give it copy semantics that drop runtime pointers (see `BlueprintComponent`). A new header is also included in `Components.h`.
2. Add it to `AllComponents` in `Lunex/src/Scene/Components.h` (scene copy for Play, and duplication).
3. Add `Scene::OnComponentAdded<T>` in `Lunex/src/Scene/Scene.cpp` (empty is fine). The generic version is a `static_assert`, so `AddComponent<T>` does not compile without it.
4. Serialize it: declare the factory in `Lunex/src/Scene/Serialization/ComponentSerializerEntries.h`, implement it with `ComponentSerializer::For<T>("TypeName", write, read)` in the matching serializers file there, and add it to the list in `Lunex/src/Scene/Serialization/ComponentSerializers.cpp` (`ComponentSerializers::All`). List order is file order and read order.
5. Editor inspector: declare a draw function in `Lunex-Editor/src/Panels/Properties/Inspectors.h`, implement it under `Lunex-Editor/src/Panels/Properties/Inspectors/`, add an `Entry<T>` in `Lunex-Editor/src/Panels/Properties/ComponentInspectorRegistry.cpp` (this also fills Add Component).
6. Category and icon: `Lunex-Editor/src/UI/Components/ComponentDrawer.cpp`. Create menu, if wanted: `Lunex-Editor/src/Editor/Entities/EntityCreateMenu.cpp`.
7. Behavior goes in a system. Expose it to games with a service or a blueprint node ([API reference](API_REFERENCE.md)).
8. New files: add the file, then run premake.

### Add a system

1. Create `Lunex/src/Scene/Systems/<Name>System.h/.cpp` deriving `ISceneSystem` (`Lunex/src/Scene/Core/ISceneSystem.h`).
2. Implement `OnAttach(SceneContext&)`, `OnDetach()`, `OnUpdate(Timestep, SceneMode)`, `GetName()`, `GetPriority()`. Set `m_Context = &context` yourself in `OnAttach`.
3. Override `IsActiveInMode`: the default is every mode, including `Edit` and `Paused`. Optional: `OnRuntimePrepare(SceneMode)` (before the `OnRuntimeStart` of any system), `OnRuntimeStart(SceneMode)` (called for every mode, filter it yourself), `OnRuntimeStop()` (also called on disabled systems), `OnSceneEvent`.
4. Pick a priority distinct from anything you depend on.
5. Register it in `Scene::InitializeSystems` (include, `make_unique`, `OnAttach`, `push_back`). There is no runtime registration.
6. Run premake.

## Curves and routes

- Maths: `Lunex/src/Math/Spline.h` (`Math::Spline`): Catmull-Rom (centripetal), Bezier or linear, open or closed, measured by distance. Logic without the scene: `Lunex/src/Gameplay/RouteFollower.h` (both tested by `Route` in `Lunex-Tests`). Scene side: `RouteSystem`.
- A Route moves a wanted point along the curve and the entity goes after it: through its Nav Agent when it has one (and there is a navigation mesh), else by its Character Controller or dynamic body, else by its transform. The point waits while the entity is further than a lead distance behind, so a blocked one is not left behind.
- Interaction: `Interaction::Use` (the one path of the player key, `interaction.Use` and the blueprint node) calls `RouteSystem::OnInteract` on the used entity or its closest parent with a Route. It attends for `InteractTime` and goes back to the closest point of the curve, in the same direction.
- A behavior tree of the same entity wins while a `Move To` of it is running (`AI::BehaviorShared::Moving`). A tree with a `Follow Route` node also says when the route walks (`Route::Release`, `Route::Hold`): who is being attended is not left halfway. Only that: a tree that turns or animates, a script that calls `nav.MoveTo` or `transform`, or a cinematic do not hold the route; call `route.Pause` for them.
- The place on the route (`RouteComponent::Run`) is runtime state: a copy starts again. A saved game writes it apart (`RouteComponent::Saved`) and `RouteSystem::OnRuntimePrepare` takes it.

## Scene files

`Lunex/src/Scene/SceneSerializer.cpp` (`SceneSerializer::Serialize`, `Deserialize`). Extension `.lunex`, YAML:

```yaml
Scene: Untitled          # required by the reader
Version: 3               # SCENE_FORMAT_VERSION
World: ...               # World graph
GlobalShadows: ...
Entities:
  - Entity: <uuid>
    TagComponent: { Tag: Door }
    TransformComponent: ...
```

- One map per component present, keyed by the struct name.
- Entities are written in the order they were created, which is the order a file is read in and `Scene::Copy` (Play) keeps: saving a scene that did not change gives the same file. Files saved before 2026-12-25 may be in reverse, as each save turned them around.
- Tolerated: unknown keys are ignored; a component that throws a YAML error is logged and skipped; a repeated entity ID gets a new one; a missing `World` is built from the legacy `GlobalSkybox`.
- **`Version`** (`SCENE_FORMAT_VERSION` in `Lunex/src/Scene/SceneSerializer.h`, now 3). Before 3 a child inherited only the position of its parent: files without the key, or with a lower one, are converted when read (`SceneSerializer::ConvertPositionOnlyChildren`), so that everything stays where it was. **A scene or prefab written by hand needs `Version: 3`**, else its children are converted too.
- Binary scenes (`SerializeRuntime`, `DeserializeRuntime`) are **not implemented**: they do nothing.
- Single entities as text: `EntityToText`, `DeserializeEntity`, `DeserializeEntities`.

## Prefabs, snapshots, saves

- Prefabs, **Done**: `Lunex/src/Asset/Prefab.h` (`Prefab::CreateFromEntity`, `LoadFromFile`, `SaveToFile`, `Instantiate`, `InstantiateAsChild`), extension `.luprefab`. The header says DEPRECATED (a planned move), but it is what the editor (`EntityOperations::CreatePrefab`, `InstantiatePrefab`), blueprints, particles and networking use. `Instantiate` gives new UUIDs and returns the root.
- Linked prefabs, **Done**: a copy placed by the editor (`Prefab::Instantiate(scene, position, true)`) or the entity a prefab was just made from carries `PrefabLinkComponent` on every entity: `Source` (the matching entity of the file, `"p<hex>"`), `Changed` (paths `Component/Field`, `Component`, `Parent`), and on the root `Prefab` (path), `Version` (FNV-1a of the file it was synchronised with) and `Removed`. Code: `Lunex/src/Asset/PrefabMerge.h` (pure, tested by `PrefabMerge` in `Lunex-Tests`) and `Asset/PrefabLinks`. `SceneSerializer::Deserialize` calls `PrefabLinks::SyncNodes` (also in the game; nothing but a file hash when the file did not change); the editor calls `PrefabLinks::BeforeSave` before writing a scene. The root's name, position and rotation are always the copy's. Runtime spawns (scripts, blueprints, particles, network, cinematics) stay unlinked. The entities of a prefab file have IDs of their own.
- Snapshots: `Lunex/src/Scene/SceneSnapshot.h` (`Capture`, `CaptureStep`, `Apply`, `ToText`, `FromText`): per-entity text, used by undo and save games. `Apply` only touches what differs.
- Save slots: `Lunex/src/Scene/SaveGame.h` (`SaveGame`): YAML `.lusave` files in the `Lunex/Saves/<project>` folder of the user's roaming data: entities, body velocities, current scene, key/value store. Games use it through `save` in scripts.
