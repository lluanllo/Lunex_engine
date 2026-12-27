# API reference (game code)

Everything a game can call: C++ scripts, blueprints and plugins; open it to write game code or to check whether a capability exists.

Checked against commit `aea176a` (2026-12-22).

## Public headers

| Header in `Lunex-ScriptCore/src/` | Use |
|---|---|
| `LunexScriptingAPI.h` | Scripts. Includes `LunexServices.h` |
| `LunexServices.h` | Service tables and their wrappers; include it through the above |
| `LunexPlugin.h` | Plugins |
| `ScriptPlugin.h` | Engine side loader. Not for games |
| `ScriptManager.h`, `ScriptContext.h` | **Legacy, unused** (nothing in the build includes `ScriptManager.h`; its functions are placeholders). Do not use |

Script builds also add `Lunex/src` to the include path, so engine headers compile. They are not game API and a script cannot link to engine functions.

## Read this first

| Fact | Consequence |
|---|---|
| Entities made in play (`scene.Create`, `scene.Instantiate`, `scene.Duplicate`, `net.Spawn`) exist at once, but `scene.Destroy` waits for the end of the frame | Until then a destroyed entity is still found by its name |
| Scripts of entities made during play start at the **next script update** | Their `Start` has not run yet when the call returns |
| `input.IsKeyPressed` and `IsKeyDown` are the same "is held" test; `IsKeyReleased` is "not held" | For the frame a key goes down or up use `input.WasKeyPressed` and `input.WasKeyReleased` |
| A script changed during play is not reloaded | It is picked up at the next Play |
| Wrappers return defaults when a component or service is missing | No error: check `Exists()` |

## A script

A `.cpp` file in the project's assets, one class per file. Attach it in the inspector ([Editor workflow](EDITOR_WORKFLOW.md), step 8). Adapted from `Lunex-Tests/smoke/Assets/Scripts/SmokeProbe.cpp`:

```cpp
#include "LunexScriptingAPI.h"   // the build adds Lunex-ScriptCore/src to the include path

namespace Lunex {
    class Probe : public Script {
    public:
        void Start() override {
            RegisterVar("Speed", &m_Speed);
            m_Crate = FindEntity("Crate");
        }
        void Update() override {
            if (input.IsKeyDown(LNX_KEY_SPACE) && m_Crate)
                transform.Translate(Vec3(0, m_Speed * deltaTime, 0));
        }
    private:
        float m_Speed = 2.0f;
        void* m_Crate = nullptr;
    };
}
LUNEX_REGISTER_SCRIPT(Lunex::Probe)   // outside the namespace: the full name
```

## Lifecycle and events

All are virtual members of `Script`. Events of a frame arrive just before `Update`.

| Signature | When |
|---|---|
| `void Start()` | Once, when the script is loaded: at scene start, or at the script update after its entity was created |
| `void Update()` | Every frame; `deltaTime` is set |
| `void OnDestroy()` | When its entity is destroyed (at once, the entity still exists), when the component is removed, when play stops or the scene changes |
| `void OnCollisionEnter(const Contact& contact)` | Needs a Rigidbody 3D or Character Controller. `Contact { void* Other; Vec3 Point, Normal; }` |
| `void OnCollisionExit(void* other)` | |
| `void OnTriggerEnter(void* other)`, `void OnTriggerExit(void* other)` | One of the two is a trigger |
| `void OnInteract(void* who)`, `void OnInteractFocus(void* who, bool focused)` | Entity has an Interactable |
| `void OnEvent(const Message& message)` | `SendEvent`, `Broadcast`, blueprint Call Event. `Message { std::string Name, Text; float Value; void* Sender; }` |
| `void OnBehaviorTask(const std::string& task)`, `void OnBehaviorTaskStopped(const std::string& task)` | Script Task of the behavior tree; end it with `behavior.Finish(success)` |
| `void OnSequenceFinished(const std::string& name, void* who)` | A cinematic ended, on any entity |
| `void OnPerceived(void* who, const std::string& sense, const Vec3& where)`, `void OnForgotten(void* who)` | Perception component; sense "Sight" or "Hearing" |
| `void OnNetworkEvent(const NetworkMessage& message)` | `NetworkMessage { std::string Name, Text; float Value; uint32_t Player; }` |
| `void OnPlayerJoined(uint32_t player, const std::string& name)`, `void OnPlayerLeft(uint32_t player, const std::string& name)` | Multiplayer |
| `void OnNetworkStatus(const std::string& status, const std::string& reason)`, `void OnLobbyChanged(uint32_t player)` | Session and lobby changes |

### Exposed variables

Call in `Start` (or in the constructor: then the value comes just before `Start`). The value set in the inspector replaces the code default at registration.

- `RegisterVar(const std::string& name, T* var)` for `float`, `int`, `bool`, `Vec2`, `Vec3`, `std::string`.
- `RegisterVarRange(name, float* var, float min, float max)`, `RegisterVarTooltip(name, float* var, const std::string& tooltip)`.
- `KeepVar(name, T* var)`, same types, in `Start`: a private variable that keeps its value when the script is reloaded while the game runs. `IsReloading()`, in `Start` and `OnDestroy`: true during that change. See [How scripts are built](#how-scripts-are-built).
- The inspector finds variables **by parsing the source** (`Lunex/src/Scripting/ScriptReflection.cpp`): use a literal name, `&member`, and declare the member as `Type member = value;` in the same file.

### Script helpers

- `void* FindEntity(const std::string& name)` (first match), `void* Self() const`.
- Other entities: `TransformOf`, `RigidbodyOf`, `Rigidbody3DOf`, `MaterialOf`, `CharacterOf`, `ParticlesOf`, `LightOf`, `CameraOf`, `TextOf`, `SpriteOf`, `RagdollOf`, `RigOf`, `ShapeKeysOf`, `AnimatorOf` (all take `void* entity`).
- Bones: `animator.Attach(what, "hand_r", offset, rotation)` makes an entity go with a bone (it adds a `BoneAttachmentComponent`; without offset, from where it is now), `animator.Release(what)` leaves it where it is; `animator.HideBone("calf_l")` hides a bone and all that hangs from it, skin included (`HideBone(bone, false)`, `ShowAllBones()`). The blueprint nodes are `BP.AttachToBone`, `BP.ReleaseFromBone`, `BP.HideBone`.
- `PreloadScene(const std::string& path)`: gets a scene ready while this one goes on, a little every frame; `LoadScene` of the same path then changes to it with most of the work done. One at a time: another path replaces it, an empty one forgets it. `float GetPreloadProgress()`: 0 to 1 (ready), -1 when none was asked for or it could not be read. Blueprint nodes: `Preload Scene`, `Get Preload Progress`. What it covers: [Changing scenes](ECS_GUIDE.md#changing-scenes).
- `LoadScene(const std::string& path)` (relative to assets, applied at end of frame; behind the loading screen of the project when the scene is not ready yet, see [Loading screen](ECS_GUIDE.md#loading-screen)), `QuitGame()`, `SetTimeScale(float)`, `GetTimeScale()`, `Pause()`, `Resume()`.
- `LockMouse(bool locked = true)`, `IsMouseLocked()`, `Vec2 GetMouseDelta()` (0 while the mouse is not locked).
- `Vec2 GetMouseWheel()`: notches turned this frame, `y` 1 away from the user and -1 towards them, `x` for wheels that tilt (1 to the right); fractions on touchpads. Also while the mouse is not locked. Blueprint node: `Mouse Wheel`.
- `PlayAnimation(int clipIndex = -1)`, `StopAnimation()` (own Animator).
- `SendEvent(void* entity, name, float value = 0.0f, text = "")`, `Broadcast(name, value = 0.0f, text = "")`.
- `IsJointBroken(void* entity = nullptr)`, `JointBroke(entity)`, `BreakJoint(entity)`, `SetClothWind(const Vec3& wind, void* entity = nullptr)`.
- A body that was just instantiated is made in the next physics step: `SetLinearVelocity`, `SetAngularVelocity` and `ApplyImpulse` of `Rigidbody3DOf(entity)` before that are what it starts with (`Rigidbody3DComponent::StartVelocity`, `StartSpin`, also in Properties).
- `destructible` (own entity) and `DestructibleOf(void* entity)`: `Hit(point, impulse)` (N s at a point of the world: a bullet 5 to 20, a hammer 60), `Shatter()`, `IsBroken()`, `GetHolding()` (share of its pieces in place, 1 to 0), `Explode(center, radius, force, upwards = 0.3f)` (pushes bodies and active ragdolls, breaks what can break; returns how many it moved). `Rigidbody3D::ApplyImpulseAtPoint` on an object that breaks also hits it. When something comes off, the entity gets the message `Broken` (value: how many pieces). Blueprint nodes: Hit Object, Break Object, Is Broken, Explosion.
- `softBody` (own entity) and `SoftBodyOf(void* entity)`: `Push(point, impulse, radius)` (N s, shared by what is within the radius), `SetVelocity`/`GetVelocity`, `SetInflation(times)`, `SetStiffness(kPa)`, `SetDamping`, `SetFriction`, `SetGravityScale`, `GetMass()`, `GetVolume()` (times the one at rest), `Attach(SoftBodyAPI::Where::Top, entity, "bone")`, `Release()`. Blueprints: Push, Set and Release Soft Body.
- `cable` (own entity) and `CableOf(void* entity)`: `TieStart(entity, point)`, `TieEnd(entity, point)` (null: its own entity; the point is in the space of that one), `LetGo()`, `Cut(at = 0.5)` (a part of its length, 0 to 1), `IsCut()`, `PointAt(at)`, `SetLength(metres)`/`GetLength()` (winds it in: a crane, a hook), `Push(point, speed, radius)`. Blueprints: Cut Cable, Set Cable Length.
- `fire` (own entity) and `FireOf(void* entity)`: the gas (fire, smoke, explosions) and the particles of an entity and of what hangs from it. `Start()` (from the beginning: also sets off again an explosion that went off), `Stop()` (what burns goes on until it is spent), `Clear()`, `IsFeeding()`. Its domain: `SetBrightness`, `SetLight`, `SetSmokeDensity`, `SetSpeed(times)`, `SetWind`, `SetTint`, `SetSmokeColor`. The Gas Source of that same entity: `SetFuel`, `SetSmoke`, `SetFlow`, `SetForce` (N s on the bodies when it starts), `SetVelocity`, `SetSound` (0 silent). Blueprints: Start Fire, Stop Fire. To set one off from a script, leave its sources with Enabled off.
- `postZone` (own entity) and `PostZoneOf(void* entity)`: its Post Process Zone, the image settings of a place. `SetEnabled`, `IsEnabled`, `SetWeight(0 to 1)`, `GetWeight`, `Set("Saturation", 0.2f)` or with a `Vec3` for a colour (false: there is no such setting; the names are those of `PostProcessZones::Fields`), `Clear("Saturation")` (back to that of the project). For an effect of the whole image, such as being hurt, a zone with Area Everywhere and its weight. Blueprints: Set Post Process Zone, Set Post Process Value. The Sequencer moves Post Process Weight. Example: sandbox script DreamZone.
- `forces` (own entity) and `ForcesOf(void* entity)`: its Force Field (`SetEnabled`, `IsEnabled`, `SetStrength`, `GetStrength`, `SetFalloff`, `SetGusts`, `SetDetailSize`, `SetPull`, `SetLift`, `SetGrip`), and what all the fields of the scene do at a point, for what moves itself: `AirAt(point)` (m/s), `PushAt(point)` (m/s2), `At(point, air, push)`. Characters are not pushed by themselves: add it to their movement. Blueprints: Air At, Set Force Field. Example: sandbox script WindSwitch.
- `terrain`: the ground of the Terrain components of the scene. `HeightAt(point, none = 0)`, `At(point, surface, normal, &entity)`, and while the game runs `Dig(point, radius, depth)` (a hole with its rim; a negative depth, a mound), `Smooth(point, radius, strength = 0.5)`, `Level(point, radius)` (flat, at the height of the point). The mesh, the collider, the snow on it and what stood there follow. Explosions open craters by themselves where the terrain has Craters above 0. In a multiplayer game the server does it, on a terrain with a Network Object: every change reaches the others once and in order, also who joins later (`NetReplication::GatherGround`). The change lasts until Play stops. Blueprints: Terrain At, Dig Terrain, Smooth Terrain, Level Terrain.
- `decals`: marks on what is hit. `Spawn(material, point, normal, width, how)` returns a number for `Remove`, 0 when there is no such material; `DecalMark how` has `Depth`, `Length`, `Color`, `Opacity`, `Turn` (by chance unless it is set), `Life` and `FadeOut` in seconds, `Order` and `On` (the entity hit: the mark goes with it). `Clear()`, and `Prepare(material)` in `Start` so that the first shot does not wait for the file. Of the Decal of this entity, or of another with `DecalsOf(void* entity)`: `SetMaterial`, `SetColor`, `SetOpacity`, `GetOpacity`. Blueprints: Leave Decal, Remove Decal, Set Decal (category Rendering). The Sequencer moves Decal Opacity and Decal Color.
- `looseGround`: the snow, sand, ash or mud of the scene. `At(point, surface, thick, firm)` (false: there is none; `firm` is the height at which it holds a person), `ThickAt(point)`, `Dig(point, radius, depth)` (a hole with its rim; returns cubic metres), `Pour(point, radius, volume)` (negative takes away), and of its own Loose Ground component `SetFalls(centimetres a minute)` (negative: it melts). They already work in `Start`. Blueprints: Snow Or Sand At, Dig Snow Or Sand, Pour Snow Or Sand.
- `water` (own entity) and `WaterOf(void* entity)`. The water of the scene: `At(point)` (`Entity`, `Surface`, `Normal`, `Velocity`, `Under` in metres up to the surface, `Depth`; false when there is none), `IsUnder(point)`, `Splash(point, radius, height, foam)`. A character of this entity: `InWater()` (0 out, 1 all under), `IsSwimming()`, `Swim(up)` (m/s, every frame, along with `character.Move`). Its Water component: `SetSpeed`, `SetWaves`, `SetWaveLength`, `SetWind`, `SetClarity`, `SetTurbulence`, `SetRadius`, `SetDensity`, `SetColor`, `SetSound` (0 silent), and the tap of a jet or a spill, `SetFlowing(open)` and `IsFlowing()`. Blueprints: Water At, Splash Water, Set Water, Open Water Tap, Swim Character, and In Water and Swimming in Get Character.
- `style` (own entity) and `StyleOf(void* entity)`: the shaders of the image, of the Render Style of that entity or, when it has none, of the one the scene is drawn with. `Set(name, float or Vec3, shader = "")` changes a value by the name of its uniform (of every shader that has it, or only of one), `Get`, `GetVector`, `SetImage(name, path)`; `Enable(shader)`, `Disable(shader)`, `IsEnabled(shader)` for effects (the path of one that is not there adds it), `SetLighting(path)` ("" the light of the engine), `SetEnabled(bool)`. A shader is named by its path or, once it is there, by its file name without extension. Blueprints: Set Style Value, Set Style Color, Get Style Value, Enable Image Effect, Set Style Lighting. The inputs of a Shader File node of a material change with `material.SetParameter(name, value)`. Example: sandbox script StyleShow.
- `const Table* Service<Table>(const char* name) const`.
- Math: `Vec2`, `Vec3` (convert to and from glm), namespace `Math`, key codes `LNX_KEY_*`, mouse `LNX_MOUSE_BUTTON_*`.

## Accessors

Members of `Script`. In the signatures, a trailing `entity` argument defaults to the script's own entity unless said otherwise.

| Member | For |
|---|---|
| `transform`, `rigidbody` (2D), `rigidbody3d`, `character` | Movement and physics of own entity |
| `physics` | Casts, overlaps, collision layers |
| `scene`, `tags`, `interaction` | Names, hierarchy, visibility, gameplay tags, using things |
| `input`, `gamepad` | Keyboard, mouse, pads |
| `time`, `debug`, `draw` | Time, log, debug shapes |
| `material`, `light`, `camera`, `text`, `sprite`, `particles` | Components of own entity |
| `animator`, `rig`, `shapes`, `ragdoll` | Animation |
| `ui`, `save` | Game interface, save slots |
| `audio`, `audioInfo`, `music` | Sound |
| `behavior`, `nav`, `perception`, `sequence` | AI, navigation, cinematics |
| `net` | Multiplayer and prefab spawning |
| `world`, `settings` | Sky, hour of the day, clouds, fog, any project setting |
| `profiler` | What the frames cost |

### Movement and physics

- `transform`: `GetPosition()`, `SetPosition(const Vec3&)`, `Translate(const Vec3&)`, `GetRotation()`, `SetRotation(const Vec3&)`, `Rotate(const Vec3&)`, `GetScale()`, `SetScale(const Vec3&)`. Local values.
- `rigidbody`: `Exists()`, `GetVelocity()`, `SetVelocity(const Vec2&)`, `AddVelocity(const Vec2&)`, `ApplyImpulse(const Vec2&)`, `ApplyForce(const Vec2&)`, `GetMass()`, `GetGravityScale()`, `SetGravityScale(float)`.
- `rigidbody3d`: `Exists()`; `Get/SetLinearVelocity`, `AddLinearVelocity`, `Get/SetAngularVelocity`; `ApplyForce`, `ApplyForceAtPoint(force, point)`, `ApplyImpulse`, `ApplyImpulseAtPoint(impulse, point)`, `ApplyTorque`, `ApplyTorqueImpulse`; `Get/SetMass`, `Get/SetFriction`, `Get/SetRestitution`, `Get/SetLinearDamping`, `Get/SetAngularDamping`, `Get/SetLinearFactor`, `Get/SetAngularFactor`; `SetKinematic(bool)`, `IsKinematic()`, `ClearForces()`, `Activate()`, `Deactivate()`, `IsActive()`.
- `character`: `Move(const Vec3& direction, float speed = 0.0f)` (every frame; 0 = component speed), `Jump(float speed = 0.0f)`, `IsGrounded()`, `Vec3 GetVelocity()`, `SetVelocity(const Vec3&)` (upwards it leaves the ground), `SetGravityScale(float)`, `bool SetHeight(float)` (crouch: the feet stay where they are; false when there is no room to stand up).

`physics` (`PhysicsAPI`), 3D world. `Hit { void* Entity; Vec3 Point, Normal; float Distance; bool Trigger; std::string Bone, Surface; }` (`Bone`: the one that was hit, for the hit boxes of a Ragdoll component; `Surface`: what it is made of there, the Surface of the material of that triangle, for sparks, dust, marks and sounds: "Metal", "Wood"..., empty when no material says one), `Filter { std::string Layers, Tag; void* Ignore; bool IgnoreNone, Triggers; float Draw; }`. Every query has an optional last `const Filter&`; the own entity is ignored by default. A cast that starts touching something is stopped by it only when it moves into it, not along it nor away.

```cpp
bool Raycast(const Vec3& from, const Vec3& direction, float distance, Hit& hit);
bool SphereCast(const Vec3& from, float radius, const Vec3& direction, float distance, Hit& hit);
bool BoxCast(const Vec3& from, const Vec3& half, const Vec3& rotation, const Vec3& direction, float distance, Hit& hit);
bool CapsuleCast(const Vec3& from, float radius, float height, const Vec3& direction, float distance, Hit& hit);
std::vector<Hit> RaycastAll(const Vec3& from, const Vec3& direction, float distance);
std::vector<Hit> SphereCastAll(const Vec3& from, float radius, const Vec3& direction, float distance);
std::vector<Hit> OverlapSphere(const Vec3& center, float radius);
std::vector<Hit> OverlapBox(const Vec3& center, const Vec3& half, const Vec3& rotation = Vec3(0, 0, 0));
std::vector<Hit> OverlapCapsule(const Vec3& center, float radius, float height);
std::string GetLayer(void* entity = nullptr) const;
bool SetLayer(const std::string& layer, void* entity = nullptr);
```

### Scene, tags, interaction

- `scene`: `Exists(e)`, `GetName(e)`, `SetName(e, name)`, `uint64_t GetID(e)`, `FindByID(id)`, `GetParent(e)`, `SetParent(e, parent)` (null = root), `GetChildCount(e)`, `GetChild(e, index)`, `void* Create(name, parent = nullptr)` (empty, with a transform), `void* Instantiate(prefab, position, rotation = 0)` (a `.luprefab`, degrees; null when there is no such file), `Destroy(e)` (with its children, at the end of the frame), `Duplicate(e)` (with children), `SetVisible(e, bool)`, `IsVisible(e)`, `GetWorldPosition(e)`, `Raycast(from, direction, distance = 1000.0f)` (also with `SceneAPI::Hit&`). Here `e` is required.
- `tags` (hierarchical: "Enemy.Flying" has "Enemy"): `Has(tag, entity)`, `Add(tag, entity)`, `Remove(tag, entity)`, `Count(tag)`, `FindAll(tag)`, `Nearest(tag, const Vec3& to, float radius = 0.0f)`.
- `interaction`: `GetFocused(interactor)`, `Use(target, who)`, `SetEnabled(bool, entity)`, `SetPrompt(text, entity)`.

### Input, time, debug

- `input`: `IsKeyPressed(int)`, `IsKeyDown(int)`, `IsKeyReleased(int)`, `IsMousePressed(int button)`, `Vec2 GetMousePosition()`. Only in the frame it changes: `WasKeyPressed(int)`, `WasKeyReleased(int)`, `WasMousePressed(int button)`, `WasMouseReleased(int button)`.
- `gamepad`: `IsConnected(pad = -1)`, `IsDown(GamepadAPI::Button, pad)`, `LeftX`, `LeftY`, `RightX`, `RightY`, `LeftTrigger`, `RightTrigger` (all `(pad = -1)`; -1 = first pad).
- `time`: `DeltaTime()`, `GetTime()`. `debug`: `Log`, `LogWarning`, `LogError` (`const std::string&`).
- `draw` (color and seconds optional; not shown in compiled games without `--debug-draw`): `Line(a, b)`, `Arrow(a, b)`, `Sphere(center, radius)`, `Box(center, half, rotation)`, `Capsule(center, radius, height)`, `Point(at)`, `Text(at, string)`.

### Own components

- `material` (changes affect this entity only): `SetColor(const Vec3& rgb, float alpha = 1.0f)`, `GetColor()`, `SetMetallic`, `SetRoughness`, `SetSpecular`, `GetMetallic`, `GetRoughness`, `SetEmission(rgb, intensity)`, `SetFloat(property, v)`, `GetFloat(property)` ("Metallic", "Roughness", "Specular", "EmissionIntensity", "NormalIntensity"), `SetParameter(name, float or Vec3)` (named Value/RGB nodes of a graph material), `Reset()`.
- `particles`: `Emit(int)`, `Play()`, `Stop()`, `SetRate(float)`. On an entity with Geometry Nodes they act on all the emitters of its graph.
- `light`: `Exists`, `GetType`, `Get/SetColor`, `Get/SetIntensity`, `Get/SetRange`, `GetCone`, `SetCone(inner, outer)`, `Get/SetCastShadows`.
- `camera`: `Exists`, `Get/SetFieldOfView`, `GetClip`, `SetClip(near, far)`, `IsOrthographic`, `SetOrthographic`, `Get/SetOrthographicSize`, `IsPrimary`, `MakePrimary()`, `SetDepthOfField(enabled, focusDistance = 10.0f, fStop = 2.8f)`.
- `text`: `Exists`, `Get()`, `Set(utf8)`, `SetColor(rgb, alpha)`, `GetColor`, `Get/SetSize`. `sprite`: `Exists`, `SetColor(rgb, alpha)`, `GetColor`, `GetAlpha`, `Get/SetTiling`.

### Animation

`animator` (`AnimatorAPI`, names are `const char*`):

```cpp
bool Exists() const;
void SetFloat(const char*, float);  void SetInt(const char*, int);  void SetBool(const char*, bool);
void SetTrigger(const char*);       void ResetTrigger(const char*);
float GetFloat(const char*) const;  int GetInt(const char*) const;  bool GetBool(const char*) const;
void SetVector(const char* name, float x, float y, float z);
std::string GetState(int layer = 0) const;      std::string GetState(const char* machine) const;
bool InTransition(int layer = 0) const;         float GetStateTime(int layer = 0) const;
void SetSpeed(float times);  float GetSpeed() const;   // of the whole animator (1 = normal, 0 = still)
bool HasEvent(const char* name) const;          // notify this frame, "MontageBlendingOut", "MontageEnded"
bool PlayMontage(const char* clip, const char* slot = "DefaultSlot", float rate = 1.0f, float blendIn = 0.2f,
                 float blendOut = 0.2f, float start = 0.0f, bool loop = false);
bool PlayMontageSections(const char* clip, const char* sections, const char* startSection = "",
                         const char* slot = "DefaultSlot", float rate = 1.0f, float blendIn = 0.2f, float blendOut = 0.2f);
bool JumpToSection(const char* section, const char* slot = "");
bool SetNextSection(const char* section, const char* next, const char* slot = "");
std::string GetSection(const char* slot = "") const;
void StopMontage(const char* slot = "", float blendOut = -1.0f);
bool IsMontagePlaying(const char* slot = "") const;
float GetCurve(const char* name) const;
bool GetRootMotion(float& x, float& y, float& z, float& yaw) const;
Vec3 GetBonePosition(const char* bone) const;   bool GetBoneMatrix(const char* bone, float* out16) const;
```

- `rig`: `Exists`, `SetProperty(name, value, bone = "")`, `GetProperty(name, bone = "")`, `SetFrameRate(fps)`, `SetEnabled(bool)`, `GetBonePosition(bone)`, `GetBoneMatrix(bone, out16)`.
- `shapes`: `Exists`, `Set(key, value)`, `Get(key)`, `SetMute(key, bool)`, `Count()`, `GetName(index, char* out, int size)`.
- `ragdoll`: `Exists`, `IsActive`, `SetActive(bool)`, `Push(point, impulse)`, `GetRootPosition()`.

### Interface and saves

`ui` (elements are addressed by entity name, `e`):

- Read events: `Clicked(e)`, `Changed(e)`, `Hovered(e)`, `Pressed(e)`, `Submitted(e)`, `Dropped(e)`, `PointerOver()`, `IsTyping()`.
- Callbacks (register in `Start`): `OnClick(e, fn)`, `OnChange(e, fn)`, `OnSubmit(e, fn)`, `OnDrop(e, fn(const std::string&))`.
- Elements: `SetText`, `GetText`, `SetValue`, `GetValue`, `SetChecked`, `IsChecked`, `Show`, `Hide`, `SetVisible`, `IsVisible`, `SetInteractable`, `SetColor(e, r, g, b, a = 1)`, `SetTextColor`, `GetSelected`, `SetSelected(e, int)`, `SetOptions(e, vector<string>)`, `SetImage(e, path)`, `Focus(e)`, `Focused()`.
- Variables shown by texts as `{name}`: `Set(name, double or string)`, `GetNumber(name, fallback)`, `GetVariable(name)`.
- `Animate(e, property, float to, float seconds, ease = "Out", delay = 0, loops = 1, pingPong = false)`, `StopAnimations(e, property = "")`, `IsAnimating(e)`.
- Languages: `SetLanguage(code)`, `GetLanguage()`, `GetLanguages()`, `Translate(key)`.

`save`: `Save(slot)`, `Load(slot)` (end of frame), `Exists(slot)`, `Delete(slot)`, `SetNumber(key, double)`, `GetNumber(key, fallback = 0.0)`, `SetString(key, value)`, `GetString(key, fallback = "")`, `Has(key)`.

### Sound

`audio` (`source` = `.luaudio` asset, audio file or event name; voices are `uint64_t`):

- Own Audio Source: `Play()`, `PlayOnSource(source)`, `Stop(fade = -1)`, `IsPlaying()`, `SetVolume`, `SetPitch`.
- Any sound: `Play2D(source, volume = 1, pitch = 1, bus = "")`, `PlayLoop(source, volume = 1, bus = "")`, `PlayAt(source, position, volume = 1, pitch = 1, bus = "")`, `PostEvent(name)`, `StopVoice(voice, fade = -1)`, `StopAll()`, `SetPaused(voice, bool)`, `SetVoiceVolume`, `SetVoicePitch`, `Seek(voice, s)`, `IsVoicePlaying`, `GetTime`, `GetDuration`.
- Parameters and mixer: `SetParameter`, `SetEntityParameter`, `GetParameter`, `SetSwitch(group, v)`, `SetState(group, v)`, `Trigger(name)`, `SetBusVolume(bus, db)`, `GetBusVolume`, `SetBusMute`, `SetSnapshot(name, seconds = 0.5)`, `LoadBank`, `UnloadBank`.

`music`: `Play(music, fadeIn = 1.0f, section = "")`, `Stop(fade = 1.0f)`, `GoTo(section, MusicAPI::Sync)`, `PlayStinger(name)`, `SetVolume`, `IsPlaying`, `GetSection`, `GetNext`, `GetBar`, `GetBeat`, `GetPosition`, `GetLoops`.

`audioInfo`: `GetState(group)`, `GetSwitch(group, entity)`, `GetParameter(name, entity = nullptr)` (null = global), `GetBusLevel(bus)`, `GetVoices()`.

### AI, navigation, cinematics

- `behavior` (`entity` last): `Exists`, `IsSet(key)`, `GetFloat`, `GetInt`, `GetBool`, `GetVector`, `GetString`, `GetEntity`, `SetFloat(key, v)`, `SetInt`, `SetBool`, `SetVector`, `SetString`, `SetEntity`, `Clear(key)`, `Finish(success = true, task = "")`, `Restart`, `SetEnabled(bool)`, `IsEnabled`, `SetTree(path)`, `GetCurrent`.
- `nav`: `HasMesh()`, `FindPath(from, to, bool* complete = nullptr)`, `CanReach(from, to)`, `ClosestPoint(at, out, range = 2.0f)`, `RandomPoint(center, radius, out)`, `Raycast(from, to, hit)`; Nav Agent: `MoveTo(target, entity)`, `Stop`, `GetState`, `IsMoving`, `HasArrived`, `GetRemaining`, `GetVelocity`, `Warp(at, entity)`, `SetSpeed(float, entity)`, `GetSpeed`, `SetEnabled(bool, entity)` (off: not moved, and the others do not go around it), `IsEnabled`, `IsOnMesh`. The mesh is ready in `Start`.
- `route` (`entity` last; a Route component walking along a Curve): `Exists`, `Pause`, `Resume` (also ends attending; it goes back to the closest point of the curve), `GetState` (`RouteAPI::State`: NoRoute, Walking, Waiting, Attending, Returning, Paused, Finished), `IsWalking`, `SetSpeed(v)` (0: the ones of the component and its stops), `GetSpeed`, `GetDistance`, `GetProgress` (0..1), `PositionAt(at, out, entity)` (world point at 0..1 of its curve, or of the curve of its Route), `DirectionAt(at, out)`, `Closest(to, at, point)`, `GetLength`, and `SetPlace(at)` for a Route in the mode Held. Blueprints: Pause Route, Resume Route, Get Route State, Set Route Speed, Place on Curve, Get Point on Curve, Get Closest Point on Curve. Behavior trees: Follow Route (it walks only while the node runs) and Next Patrol Point (the points of a curve, or the children of an entity). Sequencer: Place on Curve and Route Speed. Using an entity with a Route and an Interactable makes it attend without any script.
- `perception`: `GetPerceived(entity)` (`Perceived { Entity, Seen, Heard, Position, Age }`), `Perceives(target)`, `Sees(target)`, `CanSee(target)`, `MakeNoise(at, loudness = 1.0f, who = nullptr)`, `Forget(target = nullptr)`.
- `sequence`: `Exists`, `Play(entity, fromStart = true)`, `Resume`, `Pause`, `Stop`, `Skip`, `IsPlaying`, `GetTime`, `SetTime(s)`, `GetLength`, `GetSpeed`, `SetSpeed(v)`, `Bind(name, other, entity)`, `PlayFile(path)`.

### Multiplayer (`net`)

The server decides; scripts run on every machine. Guard game logic with `net.HasAuthority()` or `net.IsServer()` (offline, authority is true).

```cpp
bool Host(int port = 7777);  bool Join(const std::string& address, int port = 7777);  void Leave();
void* Spawn(const std::string& prefab, const Vec3& position, const Vec3& rotationDegrees = Vec3(0.0f), uint32_t owner = 0); // client: asks, returns null
bool Despawn(void* entity);  bool LoadScene(const std::string& scene);
```

- State: `IsServer`, `IsClient`, `IsOnline`, `IsConnected`, `LocalPlayer`, `GetPlayers`, `GetPlayerName`, `GetPing`, `GetError`, `GetStats`, `GetCorrections`.
- Ownership: `GetOwner(entity)`, `SetOwner(entity, player)`, `HasAuthority(entity)`, `IsOwner(entity)`, `FindPlayerObject(player)`.
- Network variables: `SetFloat`, `SetVec3`, `SetText` (name, value, entity); `GetFloat`, `GetVec3`, `GetText`, `HasVar`.
- `SendEvent(name, value = 0, text = "", target = NetworkAPI::All, entity = nullptr)`.
- Lobby: `SetReady`, `IsReady`, `AllReady`, `Set/GetPlayerProperty`, `Set/GetSessionProperty`.
- `Explode(center, radius, force, upwards = 0)`, with authority: the explosion of `destructible.Explode` on every machine.
- `Rewind(player)`, on the server: `auto past = net.Rewind(shooter);` puts the bodies of the shared objects where that player saw them (its ping and the interpolation) until `past` goes away. Do the ray casts of a shot inside that block. Blueprints: Begin Rewind and End Rewind.
- What a Network Object sends by itself: where it is, its animator (parameters, triggers, the last montage, or its clip), its Synchronized Properties (those a sequence can animate: `Cinematics::Properties`), whether it is hidden, and what broke of it. The server also sends the hour, the clouds (with how far the wind took them and their lightnings) and the fog. A script only has to set them where there is authority.
- Discovery: `Configure(sessionName, maxPlayers = 8, isPublic = true, masterServer = "")`, `FindGames(seconds = 2.0f)`, `IsSearching`, `GetFoundGames`, `JoinFoundGame(index)`.

### World and settings

- `world` (restored when the game stops): `GetFog`, `SetFog(WorldAPI::Fog)`, `SetFogEnabled`, `SetFogDensity`, `SetFogColor`, `Get/SetSkyStrength`, `Get/SetSkyRotation`, `Get/SetSkyColor`; with a Day Night Sky `Get/SetTimeOfDay` (hour, 0 to 24), `Get/SetDayLength` (minutes, 0 stops the time), `GetSunDirection` (toward the sun), `IsNight`; `Get/SetClouds(CloudValues)`, `Get/SetCloudLook(CloudLook)`; `Get/SetStorm(StormValues)` (lightnings per minute, how bright, how loud) and `StrikeLightning(at, power = 1)`, one now that ends at that point, with its thunder. Blueprints: Set Time of Day, Set Day Length, Get Time of Day, Set Clouds, Set Storm, Strike Lightning. The hour starts at the node's Time in every scene.
- `settings` (restored when the scene ends, see below), any option by path such as "Physics.Gravity", "PostProcessPreferences.Exposure" or "Quality.Level" ("Low", "Medium", "High", "Ultra"): `Has`, `GetFloat`, `GetInt`, `GetBool`, `GetVec3`, `GetText`, `SetFloat`, `SetInt`, `SetBool`, `SetVec3`, `SetText`; `SetRenderEngine`, `GetRenderEngine`, `UsePathTracer`, `UseRasterizer`, `IsPathTracing`; `SetFrameGeneration`, `IsFrameGenerationAvailable`, `IsFrameGenerationOn`, `GetPresentedFps`; `GetBuildConfiguration`, `GetBuildProfile`, `GetPlatform`, `IsShipping`, `IsEditor`. Read only: `Render.PathTracerAvailable` and `Render.DlssAvailable` (this machine and this API can use them).
- `data`: the tables of the game (`.ludata`). `DataTable t = data.Open("Data/Weapons.ludata")`, `t["Pistol"].GetFloat("Damage", fallback)`, `GetInt`, `GetBool`, `GetVec3` (vectors and colors), `GetText` (any cell), `Has`, `Exists`; `t.Rows()`, `RowCount`, `Row(i)`, `Columns`, `Version` (another number after every change). Read values where they are used: an edit in the editor, saved or not, is seen by the game that plays there. A row or column that is not there gives the fallback and is said once in the console. Blueprints: Table Value, Table Row.
- `profiler` (what the Stats panel shows): `GetSections()` (`Name`, `CpuMs`, `GpuMs` -1 when not measured, `Depth`), `GetFrame()` (`AverageMs`, `MaxMs`, `OnePercentLowFps`, `DrawCalls`, `Meshes`, `CulledMeshes`, `Triangles`, memory), `Write(path)` (a `.csv`; a relative path is in the save folder).
- The window, through `settings`: `SetFullscreen`, `IsFullscreen`, `SetResolution(width, height)`, `GetResolution`, `GetDesktopResolution`, `GetResolutions`, `SetVSync`, `GetVSync`, `SetFrameRateLimit(fps)` (0: none), `GetFrameRateLimit`, `CanChangeWindow`. The same as paths: "Window.Mode", "Window.Width", "Window.Height", "Window.VSync", "Window.FrameRateLimit" (`Lunex/src/Scripting/Runtime/GameWindow.h`). In the editor the values are kept but no window changes.
- The player's options, through `settings`: `Save(path)` or `Save({ paths })` keeps the value an option has now for the next runs, `Reset(path)` and `ResetAll()` go back to what the game came with. Any option that can be set works, and so does "User.<name>", a value of the game's own such as "User.MouseSensitivity" (`Lunex/src/Scripting/Runtime/GameOptions.h`).

How long a change lasts:

| What | Without `Save` | After `Save` |
|---|---|---|
| Project settings, render engine | until the scene ends | next runs too |
| "Window." options | until the game closes | next runs too |
| "User." values | until the game closes | next runs too |

Blueprints: Set Setting, Set Setting Text, Get Setting, Save Setting, Reset Setting. In the editor, saved options also apply in Play, on top of the project's settings, and go back at Stop.

## How scripts are built

`Lunex/src/Scripting/ScriptBuild.cpp` (`ScriptBuild::Compile`, `NeedsCompile`). One shared library per script: `<script folder>/bin/<Debug|Release|Dist>/<name>`.

- Windows needs MSVC (found with vswhere); Linux uses `CXX`, g++ or clang++. C++20. The build compiles the script plus `LunexScriptingAPI.cpp`; it cannot pull in other `.cpp` files.
- When: at scene start (`ScriptingEngine::OnScriptsStart`, out-of-date scripts in parallel), and in the background while the editor edits or plays (`Lunex-Editor/src/Editor/Scripting/ScriptAutoCompiler.cpp`, one look at the files per second) when the component has `AutoCompile`.
- A loaded script is a private copy of the library, so rebuilding during play works. The library is made apart and replaces the old one when it is ready: scripts that start meanwhile use the previous one.
- Reload while playing, editor only (`ScriptingEngine::ReloadRebuilt`, values in `Lunex/src/Scripting/ScriptReload.h`): when a new version is ready it replaces every running instance. The old one gets `OnDestroy`, the new one `Start`. Public variables the game or the inspector changed after `Start` keep their value; untouched ones take the value of the new code; `KeepVar` ones always keep theirs. Everything else starts from zero: a `Start` that creates, destroys or renames entities must ask `IsReloading()`. A build with errors, or a library that does not load, leaves the running version in place.
- Errors show in the log and the inspector (`ScriptBuild::GetStatus`).
- Export (`Lunex/src/Project/Export/GameExporter.cpp`) compiles scripts and plugins; the game then only loads what exists (`SetPrebuiltOnly`). Running a project from its folder (`--project`) compiles like the editor. See [Build and test](BUILD_AND_TEST.md).

## Versioning and services

| Constant | Value | Rule |
|---|---|---|
| `SCRIPTING_API_VERSION` (`LunexScriptingAPI.h`) | 3 | Must match exactly or the script is not loaded (`ScriptPlugin.cpp`). Raise only for breaking `EngineContext` changes |
| `PLUGIN_API_VERSION` (`LunexPlugin.h`) | 1 | Must match exactly (`Lunex/src/Plugins/PluginManager.cpp`) |

Newer features are services: plain C function tables that start with `uint32_t Size`, registered by name ("Lunex.Scene", "Lunex.Gameplay", "Lunex.Network", ...) with `ScriptBindings::RegisterService`. `Service<T>(name)` returns null if the engine's table is smaller than the script's `T`. Tables only grow at the end. The registered names are in `Lunex/src/Scripting/Bindings/`.

## Calls that did nothing

A function that was asked for a change it cannot make logs a warning that names it as the script writes it, the entity and what is missing: `Script: light.SetColor: entity 'Lamp' has no Light component`. Code: `Lunex/src/Scripting/Bindings/ScriptWarnings.h` (`Warn`, `WarnCall`, `ComponentFor`, `EntityFor`, `ComponentToStop`); a new binding that changes something uses them.

- **What warns:** setters and commands (set, play, move, warp, show, hide, animate, apply...) on a missing component, a null or destroyed entity, an interface element or canvas that does not exist, an unknown setting path or a value it does not take, an unknown animation graph parameter, clip number, shape key, rig bone, collision layer, audio bus or snapshot, sequence binding, behavior tree file or language, a value out of range (clip planes, sizes, frame rate) and a physics body that does not exist yet.
- **Once** per function, entity name (entities with the same name count as one) and reason, in each play session, and at most 100 in a session; then one line says that the rest are kept quiet.
- **Silent:** queries (`Has`, `Is...`, `Get...`, `Find...`, raycasts, events); `Stop`-like calls (`Stop`, `StopMontage`, `Pause`, `Skip`, `Finish`, `nav.Stop`) when nothing is playing or the entity is null or destroyed (a live entity without the component does warn); destroying what is already gone (`scene.Destroy`, `DestroyEntity`, `net.Despawn`, deleting a save, `tags.Remove`); answers a game has to expect (a path that cannot be reached, no room to stand up, not being the authority or offline in `net`); a null entity where it means something (`scene.SetParent` to the root, global audio parameters); `perception`; material graph parameter names (any name is kept) and custom rig property names; an empty sound name; `net.SendEvent`.
- Failures already logged deeper are not logged twice: missing sounds and events, music sections and stingers, prefabs, sequences and behavior trees named by a component, save slots, `LoadScene`, animation graph clips.

## Blueprints

Visual node graphs, **Done**. Asset `.lublueprint` (`Lunex/src/Scripting/Blueprint/Blueprint.h`, `BlueprintAsset`), attached with a Blueprint component, run by `BlueprintSystem` in Play, including on entities spawned during play. Variables: Float, Int, Bool, Vector, Color, String, Entity; exposed ones are editable per entity. White wires are flow; data is pulled on demand.

Node categories: Events, Flow, Math, Vector, Lists, Variables, Debug, Entity, Transform, Game, Gameplay, Physics, Interface, Input Devices, Audio, Animation, Rendering, Material, Texture, Text, Color, Particles, World, Settings, plus AI, navigation, cinematic and network nodes. Blueprints can do things scripts cannot: Create Entity, Spawn Prefab and Destroy Entity (with children).

Add a built-in node:

1. Pick the `Register...Nodes` file in `Lunex/src/Scripting/Blueprint/` (declared in `BlueprintExec.h`, called from `Blueprint::GetRegistry` in `Blueprint.cpp`).
2. Add a `def(id, title, category, width, build, run)`, `action(..., inputs, outputs, fn)` or `pure(..., inputs, outputs, fn)` call with a unique "BP." id.
3. `build` fills `Node::Inputs` / `Outputs`; `run` reads pins with `x.F`, `x.S`, `x.B`, `x.V3`, `x.E`, writes with `x.SetF`, `x.SetS`, `x.SetE`, continues with `x.Then(n)`.

## Plugins

Project-level native extensions, **Done** (example: `Lunex-Tests/smoke/Assets/Plugins/SmokePlugin`). Layout: `<project>/Assets/Plugins/<Folder>/<Name>.luplugin` plus sources; all `.cpp` files under the folder go into one library.

```yaml
Plugin:
  Name: MyPlugin          # default: file name
  Version: "1.0"
  Description: ""
  Author: ""
  Enabled: true
  EditorOnly: false       # true: left out of games
  Module: MyPlugin.cpp    # default: <Name>.cpp
```

```cpp
#include "LunexPlugin.h"
class Hello : public Lunex::Plugin {
public:
    void OnLoad() override {
        AddCommand("hello", "says hello", [](const std::string& args) { return "Hello " + args; });
        Node("Hello.Add", "Add (Hello)", "Hello").In("A").In("B").Out("Sum").Pure()
            .Run([](Lunex::PluginNode& n) { n.SetFloat(0, n.Float(0) + n.Float(1)); });
    }
};
LUNEX_PLUGIN(Hello)
```

- Hooks: `OnLoad`, `OnUnload`, `OnSceneStart` (Play and Simulate), `OnUpdate(float)` (Play only), `OnSceneStop`, `OnEditorUpdate(float)`.
- Register: `AddCommand(name, help, fn)` (console; unique names), `AddMenuItem(path, fn)` (editor Plugins menu), `Node(type, title, category = "Plugins")` then `In`, `InText`, `Out`, `Pure`, `Description`, `Run`; `RegisterService(name, table)` / `FindService<T>(name)`.
- Also: `Log`, `Warning`, `Error`, `IsEditor()`, `Folder()`.
- A service table starts with `uint32_t Size = sizeof(T);` and outlives the plugin; scripts read it with `Service<T>(name)`, sharing only the header.

Packages, **Done** (`Lunex/src/Plugins/PluginPackage.h`; UI: Plugin Manager, `Export...` and `Import plugin...`, or drop the file on the editor; console: `export_plugin`):

- `ExportPackage(folder, output, error)` writes `<file>.lxplugin`, an asset pack with one mount (the plugin folder). Left out: `bin`, `bin-int`, compiled binaries, temporary and hidden files. File and folder names must be ASCII.
- `ReadPackage(file, info, error)` writes nothing. `InstallPackage(file, assetsDirectory, replace, error)` installs into `Assets/Plugins/<Folder>`; unsafe paths, binaries and packages without exactly one descriptor are refused.
- A new plugin is installed with `Enabled: false`; a replaced one keeps its `Enabled`. The plugin being replaced must be unloaded first (the panel does it).
- Packages are not signed and have no checksum, and their C++ code runs inside the editor: import only trusted ones.
- Plugins load when the project opens. The editor's Plugin Manager panel creates, enables and reloads them (rebuilding if changed): `Lunex/src/Plugins/PluginManager.h` (`Plugins::Create`, `SetEnabled`, `Reload`).

## Recipe: add a service to the script API (engine change)

Follow the lights service; replace "X" with the new name.

1. `Lunex-ScriptCore/src/LunexServices.h`: add a table struct "XService" (first field `uint32_t Size`, then C types and function pointers only) and a wrapper class "XAPI" that null-checks the table (model `LightAPI`).
2. `Lunex-ScriptCore/src/LunexScriptingAPI.h`: add the member to `Script` and set it in `Script::OnLoad` through `Service<T>` under the name "Lunex.X"; for per-entity services also add a helper like `LightOf`.
3. New file "XServiceBindings.cpp" in `Lunex/src/Scripting/Bindings/`: fill a static table, set `Size`, call `RegisterService` (model `Lunex/src/Scripting/Bindings/LightServiceBindings.cpp`). Resolve handles with `EntityOf`.
4. Declare its "BindXService" function in `Lunex/src/Scripting/Bindings/ScriptBindings.h` and call it from `ScriptingEngine::Initialize` in `Lunex/src/Scripting/ScriptingEngine.cpp`.
5. Run premake. Do not raise the API version. To append to an existing table, add at the end and guard the wrapper like `AnimatorAPI`.

Without changing the engine: a plugin registers its own service.
