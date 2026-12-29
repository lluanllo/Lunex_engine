#pragma once

/**
 * @file LunexServices.h
 * @brief The parts of the engine a script reaches by name (GameServices::GetService), one table
 * per part: the scene and its hierarchy, lights, cameras, text, sprites, the world (sky and fog)
 * and every option of the project settings.
 *
 * Included by LunexScriptingAPI.h (after its vector types). Scripts use the wrappers through
 * the members of Script: scene, world, settings, light, camera, text, sprite.
 *
 * Each table starts with its size: a script built against a newer header than the engine gets
 * null (and the wrappers do nothing) instead of a table shorter than it expects. Tables only grow
 * at their end.
 */

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

namespace Lunex {

	// ========================================================================
	// TABLES (what crosses the DLL boundary: plain C types only)
	// ========================================================================

	// "Lunex.Scene": entities, their names and hierarchy, physics queries
	struct SceneService {
		uint32_t Size;
		bool  (*Exists)(void* entity);
		int   (*GetName)(void* entity, char* out, int outSize);                 // full length
		void  (*SetName)(void* entity, const char* name);
		uint64_t (*GetID)(void* entity);                                        // saved with the scene
		void* (*FindByID)(uint64_t id);
		void* (*GetParent)(void* entity);
		void  (*SetParent)(void* entity, void* parent);                         // null parent: the root
		int   (*GetChildCount)(void* entity);
		void* (*GetChild)(void* entity, int index);
		void* (*Duplicate)(void* entity);                                       // with its children
		void  (*GetWorldPosition)(void* entity, float* xyz);
		// 3D physics bodies along a segment. Fills what is not null; false when nothing is hit
		bool  (*Raycast)(const float* from, const float* direction, float distance,
			void** hitEntity, float* hitPoint, float* hitNormal, float* hitDistance);
		void  (*SetVisible)(void* entity, bool visible);                        // and its children
		bool  (*IsVisible)(void* entity);
		void* (*Create)(const char* name, void* parent);
		void  (*Destroy)(void* entity);                                         // with its children, at the end of the frame
		void* (*Instantiate)(const char* prefab, const float* position, const float* rotation);   // degrees
		void  (*Preload)(const char* scenePath);                                // null or empty: forget the one asked for
		float (*GetPreloadProgress)();
	};

	// "Lunex.Gameplay": physics queries, collision layers, gameplay tags, events, interaction, debug drawing
	struct GameplayQuery {
		int Mode;                   // 0 the first thing on the way, 1 everything on the way, 2 what is inside
		int Shape;                  // 0 ray, 1 sphere (radius in Size[0]), 2 box (half sides), 3 capsule (radius, height)
		float Size[3], Rotation[3]; // degrees
		float From[3], Direction[3];
		float Distance;
		const char* Layers;         // "Enemy, Player"; empty: all
		const char* Tag;
		void* Ignore;               // with its children
		int Triggers;
		float Draw;                 // seconds on screen
	};
	struct GameplayHit { void* Entity; float Point[3], Normal[3]; float Distance; int Trigger; };
	struct GameplayEvent {
		int Kind;                   // 0 message, 1/2 collision enter/exit, 3/4 trigger enter/exit, 5 interact, 6/7 focus on/off
		const char* Name;
		const char* Text;
		float Value[4];
		void* Other;
		float Point[3], Normal[3];
	};
	struct GameplayService {
		uint32_t Size;
		int   (*Query)(const GameplayQuery* query, GameplayHit* out, int max);  // how many there are
		int   (*GetLayer)(void* entity, char* out, int outSize);
		bool  (*SetLayer)(void* entity, const char* layer);
		bool  (*HasTag)(void* entity, const char* tag);
		bool  (*AddTag)(void* entity, const char* tag);
		bool  (*RemoveTag)(void* entity, const char* tag);
		int   (*FindTagged)(const char* tag, void** out, int max);
		void* (*NearestTagged)(const char* tag, const float* to, float radius, void* except);
		bool  (*NextEvent)(void* entity, uint64_t* cursor, GameplayEvent* out);
		void  (*SendEvent)(void* target, const char* name, float value, const char* text, void* sender);
		void  (*Broadcast)(const char* name, float value, const char* text, void* sender);
		void* (*GetFocused)(void* interactor);
		bool  (*Interact)(void* who, void* target);
		void  (*SetInteractable)(void* entity, bool enabled);
		void  (*SetPrompt)(void* entity, const char* prompt);
		// 0 line a-b, 1 arrow a-b, 2 sphere (a, radius b[0]), 3 box (a, half b), 4 capsule (a, radius b[0], height b[1]), 5 point (a, pixels b[0])
		void  (*Draw)(int shape, const float* a, const float* b, const float* rotation, const float* color, float seconds);
		void  (*Label)(const float* at, const char* text, const float* color, float seconds);
		int   (*GetHitBone)(int hit, char* out, int outSize);                   // of a hit of the last Query; empty: not the hit box of a skeleton
		int   (*GetHitSurface)(int hit, char* out, int outSize);                // what it is made of there: the Surface of the material
	};

	// "Lunex.Behavior": BehaviorTreeComponent and its blackboard
	struct BehaviorService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		// Types: 0 number, 1 vector, 2 text, 3 entity; -1: there is no such key
		int   (*GetType)(void* entity, const char* key);
		bool  (*IsSet)(void* entity, const char* key);
		void  (*GetValue)(void* entity, const char* key, float* xyz);
		int   (*GetText)(void* entity, const char* key, char* out, int outSize);
		void* (*GetEntity)(void* entity, const char* key);
		bool  (*SetValue)(void* entity, const char* key, int type, const float* xyz, const char* text, void* value);
		void  (*Clear)(void* entity, const char* key);
		bool  (*Finish)(void* entity, bool success, const char* task);
		void  (*Restart)(void* entity);
		void  (*SetEnabled)(void* entity, bool enabled);
		bool  (*IsEnabled)(void* entity);
		bool  (*SetTree)(void* entity, const char* path);
		int   (*GetCurrent)(void* entity, char* out, int outSize);
	};

	// "Lunex.Sequence": SequenceComponent (cinematics)
	struct SequenceService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		bool  (*Play)(void* entity, bool fromStart);
		bool  (*Pause)(void* entity);
		bool  (*Stop)(void* entity);
		bool  (*Skip)(void* entity);
		bool  (*IsPlaying)(void* entity);
		float (*GetTime)(void* entity);                                         // seconds
		void  (*SetTime)(void* entity, float seconds);
		float (*GetLength)(void* entity);
		float (*GetSpeed)(void* entity);
		void  (*SetSpeed)(void* entity, float speed);
		bool  (*Bind)(void* entity, const char* name, void* other);             // null: the one of the sequence
		void* (*PlayFile)(const char* path);                                    // the entity that plays it
	};

	// "Lunex.Navigation": the navigation mesh and the Nav Agents
	struct NavigationService {
		uint32_t Size;
		bool  (*HasMesh)();
		int   (*FindPath)(const float* from, const float* to, float* corners, int max, bool* complete);   // how many corners (0: no way)
		bool  (*ClosestPoint)(const float* at, float range, float* out);
		bool  (*RandomPoint)(const float* center, float radius, float* out);
		bool  (*Raycast)(const float* from, const float* to, float* hit);   // true: something stops it
		bool  (*MoveTo)(void* entity, const float* target);
		void  (*Stop)(void* entity);
		int   (*GetState)(void* entity);                                    // -1 no agent, 0 idle, 1 moving, 2 arrived, 3 failed, 4 on a link
		float (*GetRemaining)(void* entity);
		void  (*GetVelocity)(void* entity, float* out);
		void  (*Warp)(void* entity, const float* at);
		void  (*SetSpeed)(void* entity, float speed);
		float (*GetSpeed)(void* entity);
		void  (*SetEnabled)(void* entity, bool enabled);
		bool  (*IsEnabled)(void* entity);
		bool  (*IsOnMesh)(void* entity);
	};

	// "Lunex.Route": Route components (walking along a Curve), and curves
	struct RouteService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*Pause)(void* entity);
		void  (*Resume)(void* entity);
		int   (*GetState)(void* entity);                        // -1 no route, 0 walking, 1 waiting, 2 attending, 3 returning, 4 paused, 5 finished
		void  (*SetSpeed)(void* entity, float speed);           // 0: the ones of the component and its stops
		float (*GetSpeed)(void* entity);
		float (*GetDistance)(void* entity);                     // meters along the curve
		float (*GetProgress)(void* entity);                     // 0..1
		bool  (*PositionAt)(void* entity, float at, float* out);   // of its curve, or of the one of its route; at 0..1
		bool  (*DirectionAt)(void* entity, float at, float* out);
		bool  (*Closest)(void* entity, const float* to, float* at, float* point);
		float (*Length)(void* entity);
		void  (*SetPlace)(void* entity, float at);              // of a route in the mode Held
	};

	// "Lunex.Perception": what the Perception components see and hear
	struct PerceivedInfo { void* Entity; int Seen, Heard; float Position[3]; float Age; };
	struct PerceptionService {
		uint32_t Size;
		int   (*GetPerceived)(void* entity, PerceivedInfo* out, int max);   // how many there are
		void  (*MakeNoise)(const float* at, float loudness, void* who);
		bool  (*CanSee)(void* entity, void* target);
		void  (*Forget)(void* entity, void* target);                        // null target: all
	};

	// "Lunex.Music": the dynamic music (.lumusic)
	struct MusicService {
		uint32_t Size;
		bool  (*Play)(const char* music, float fadeIn, const char* section);
		void  (*Stop)(float fade);
		bool  (*GoTo)(const char* section, int sync);                       // sync -1: the transitions table
		bool  (*Stinger)(const char* name);
		void  (*SetVolume)(float volume);
		bool  (*GetStatus)(char* section, char* next, int size, float* position, int* bar, int* beat, int* loops);   // false: no music
	};

	// "Lunex.Audio": what the GameServices audio functions do not tell
	struct AudioVoiceDesc { uint64_t Voice; char Name[64]; char Clip[64]; char Bus[32]; float Time, Duration, Volume, Pitch, Distance; };
	struct AudioService {
		uint32_t Size;
		int   (*GetState)(const char* group, char* out, int size);          // length of the value
		int   (*GetSwitch)(const char* group, void* entity, char* out, int size);
		float (*GetParameter)(const char* name, void* entity);              // the entity's, else the global one
		int   (*GetVoices)(AudioVoiceDesc* out, int max);                   // how many are playing
		void  (*GetBusLevel)(const char* bus, float* leftRight);           // peak of the last moments, linear
	};

	// "Lunex.Lights": LightComponent
	struct LightService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		int   (*GetType)(void* entity);                                         // 0 directional, 1 point, 2 spot
		void  (*GetColor)(void* entity, float* rgb);
		void  (*SetColor)(void* entity, const float* rgb);
		float (*GetIntensity)(void* entity);
		void  (*SetIntensity)(void* entity, float intensity);
		float (*GetRange)(void* entity);
		void  (*SetRange)(void* entity, float range);
		void  (*GetCone)(void* entity, float* innerOuter);                      // degrees
		void  (*SetCone)(void* entity, float inner, float outer);
		bool  (*GetCastShadows)(void* entity);
		void  (*SetCastShadows)(void* entity, bool cast);
	};

	// "Lunex.Cameras": CameraComponent
	struct CameraService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		float (*GetFieldOfView)(void* entity);                                  // vertical, degrees
		void  (*SetFieldOfView)(void* entity, float degrees);
		void  (*GetClip)(void* entity, float* nearFar);
		void  (*SetClip)(void* entity, float nearClip, float farClip);
		bool  (*IsOrthographic)(void* entity);
		void  (*SetOrthographic)(void* entity, bool orthographic);
		float (*GetOrthographicSize)(void* entity);
		void  (*SetOrthographicSize)(void* entity, float size);
		bool  (*IsPrimary)(void* entity);
		void  (*MakePrimary)(void* entity);                                     // the one the game is seen through
		void  (*SetDepthOfField)(void* entity, bool enabled, float focusDistance, float fStop);
		void* (*GetPrimary)();
	};

	// "Lunex.Text": TextComponent
	struct TextService {
		uint32_t Size;
		bool (*Has)(void* entity);
		int  (*GetText)(void* entity, char* out, int outSize);                  // full length
		void (*SetText)(void* entity, const char* utf8);
		void (*GetColor)(void* entity, float* rgba);
		void (*SetColor)(void* entity, const float* rgba);
		float (*GetSize)(void* entity);
		void (*SetSize)(void* entity, float size);
	};

	// "Lunex.Sprites": SpriteRendererComponent
	struct SpriteService {
		uint32_t Size;
		bool (*Has)(void* entity);
		void (*GetColor)(void* entity, float* rgba);
		void (*SetColor)(void* entity, const float* rgba);
		float (*GetTiling)(void* entity);
		void (*SetTiling)(void* entity, float tiling);
	};

	// The fog of the world, in the terms of the World Volume node
	// "Lunex.Ragdolls": RagdollComponent
	struct RagdollService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		bool  (*IsActive)(void* entity);
		void  (*SetActive)(void* entity, bool active);                          // physics takes the skeleton / the animation takes it back
		bool  (*Push)(void* entity, const float* point, const float* impulse);  // on the limb nearest to the point, while (or as) it turns active
		bool  (*GetRootPosition)(void* entity, float* xyz);                     // its hips in the world, once it has bodies
	};

	// "Lunex.Destruction": DestructibleComponent, and explosions
	struct DestructionService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		bool  (*IsBroken)(void* entity);                                       // something came off it
		float (*Holding)(void* entity);                                        // share of its pieces still in place, 0 to 1
		bool  (*Hit)(void* entity, const float* point, const float* impulse);  // N s, at a point of the world
		bool  (*Shatter)(void* entity);
		int   (*Explode)(const float* center, float radius, float force, float upwards);
	};

	// "Lunex.Water": WaterComponent, and the water of the scene at a point
	struct WaterService {
		enum Value { Speed = 0, Waves, WaveLength, Wind, Depth, Clarity, Turbulence, Radius, Density, Drag, Sound, Flowing };   // Flowing: 0 or 1
		struct Place { void* Entity; float Surface[3], Normal[3], Velocity[3]; float Under, Depth; };
		uint32_t Size;
		bool  (*Find)(const float* point, Place* place);
		bool  (*Splash)(const float* point, float radius, float height, float foam);
		bool  (*Has)(void* entity);
		void  (*SetValue)(void* entity, int which, float value);
		float (*GetValue)(void* entity, int which);
		void  (*SetColor)(void* entity, const float* rgb);
		float (*CharacterInWater)(void* entity, bool* swims);       // how much of its height; swims may be null
		void  (*CharacterSwim)(void* entity, float up);             // m/s, for this frame
	};

	// "Lunex.Style": the Render Style of an entity, or that of the scene when it has none. shader: path or file name; "" see StyleAPI
	struct StyleService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*SetEnabled)(void* entity, bool on);
		bool  (*SetLighting)(void* entity, const char* shader);
		bool  (*Enable)(void* entity, const char* shader, bool on);
		bool  (*IsEnabled)(void* entity, const char* shader);
		bool  (*SetValue)(void* entity, const char* shader, const char* name, const float* xyzw);
		void  (*GetValue)(void* entity, const char* shader, const char* name, float* xyzw);
		bool  (*SetImage)(void* entity, const char* shader, const char* name, const char* path);
	};

	// "Lunex.SoftBodies": SoftBodyComponent
	struct SoftBodyService {
		enum Value { Stiffness = 0, Inflation, Damping, Friction, GravityScale, Mass, Volume };   // Mass and Volume are only read
		uint32_t Size;
		bool  (*Has)(void* entity);
		bool  (*Push)(void* entity, const float* point, const float* impulse, float radius);   // N s, shared by what is within `radius`
		bool  (*SetVelocity)(void* entity, const float* velocity, const float* spin);          // spin: radians/s, may be null
		bool  (*GetVelocity)(void* entity, float* velocity);
		void  (*SetValue)(void* entity, int which, float value);
		float (*GetValue)(void* entity, int which);
		void  (*Attach)(void* entity, int where, void* to, const char* bone);                  // where: 0 nothing, 1 bottom, 2 top, 3 around its point
	};

	// "Lunex.Cables": CableComponent
	struct CableService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*Tie)(void* entity, bool end, void* to, const float* point);   // to: null, its own entity; point: in the space of `to`, null: the one it had
		void  (*SetLoose)(void* entity, bool loose);
		void  (*Cut)(void* entity, float at);                                 // 0..1 of its length
		bool  (*IsCut)(void* entity);
		bool  (*Point)(void* entity, float at, float* point);
		void  (*SetLength)(void* entity, float metres);
		float (*GetLength)(void* entity);
		void  (*Push)(void* entity, const float* point, const float* speed, float radius);
	};

	// "Lunex.Fire": GasDomainComponent, GasSourceComponent and the particles that go with them
	struct FireService {
		enum Value { Brightness = 0, Light, SmokeDensity, Speed, Fuel, Smoke, Flow, Force, Sound };   // up to Speed, of the domain; the others, of the source of the entity
		enum Vector { Wind = 0, Tint, SmokeColor, Velocity };                                  // the same: Velocity is the source's
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*Start)(void* entity);
		void  (*Stop)(void* entity);
		void  (*Clear)(void* entity);
		bool  (*IsFeeding)(void* entity);
		void  (*SetValue)(void* entity, int which, float value);
		float (*GetValue)(void* entity, int which);
		void  (*SetVector)(void* entity, int which, const float* xyz);
		void  (*GetVector)(void* entity, int which, float* xyz);
	};

	// "Lunex.Forces": Force Field components, and what those of the scene do at a point
	struct ForceService {
		enum Value { Strength = 0, Falloff, Gusts, DetailSize, Pull, Lift, Grip };
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*SetEnabled)(void* entity, bool enabled);
		bool  (*IsEnabled)(void* entity);
		void  (*SetValue)(void* entity, int which, float value);
		float (*GetValue)(void* entity, int which);
		bool  (*At)(const float* point, float* air, float* push);   // false: nothing blows nor pushes there
	};

	// "Lunex.PostZones": Post Process Zone components, the image settings of a place
	struct PostZoneService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*SetEnabled)(void* entity, bool enabled);
		bool  (*IsEnabled)(void* entity);
		void  (*SetWeight)(void* entity, float weight);
		float (*GetWeight)(void* entity);
		bool  (*SetValue)(void* entity, const char* setting, const float* value);   // three numbers; false: no such setting
		bool  (*Clear)(void* entity, const char* setting);                          // back to that of the project
	};

	// "Lunex.Decals": marks left on what is hit (bullet holes, blood, scorches), and Decal components
	struct DecalService {
		struct Mark {
			const char* Material;                       // .lumat
			float Point[3], Normal[3], Size[3];         // metres: width, depth, length
			float Tint[4];                              // a: opacity
			float Turn, Life, FadeOut;                  // radians; seconds (life 0: until there are too many)
			int Order;
			void* On;                                   // it goes with it; null: on what is still
		};
		uint32_t Size;
		uint32_t (*Spawn)(const Mark* mark);           // a number for Remove; 0: no such material
		void  (*Remove)(uint32_t id);
		void  (*Clear)();
		bool  (*Prepare)(const char* material);
		bool  (*Has)(void* entity);
		void  (*SetMaterial)(void* entity, const char* material);
		void  (*SetTint)(void* entity, const float* rgba);
		void  (*GetTint)(void* entity, float* rgba);
	};

	// "Lunex.LooseGround": snow, sand, ash and mud on the ground
	struct LooseGroundService {
		uint32_t Size;
		bool  (*At)(const float* point, float* surface, float* thick, float* firm);   // false: none there
		float (*Dig)(const float* point, float radius, float depth);                  // cubic metres that came out
		bool  (*Pour)(const float* point, float radius, float volume);
		void  (*SetFalls)(void* entity, float centimetres);                           // each minute
	};

	// "Lunex.Terrain": the sculpted ground
	struct TerrainService {
		uint32_t Size;
		bool (*At)(const float* point, float* surface, float* normal, void** entity);   // false: no terrain under or over it
		bool (*Dig)(const float* point, float radius, float depth);                     // these three: false, nothing changed
		bool (*Smooth)(const float* point, float radius, float strength);
		bool (*Level)(const float* point, float radius);
	};

	// "Lunex.Animators": the Animator and its animation graph
	struct AnimatorService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*SetParameter)(void* entity, const char* name, float value);   // floats, ints, bools (0/1), triggers (1 sets)
		float (*GetParameter)(void* entity, const char* name);
		int   (*GetState)(void* entity, int layer, char* out, int outSize);   // full length, -1: no graph
		bool  (*InTransition)(void* entity, int layer);
		bool  (*HasEvent)(void* entity, const char* name);                    // a notify fired this frame
		float (*GetStateTime)(void* entity, int layer);                        // seconds in the current state
		// Node graphs: machines by name, vectors, montages, curves, root motion
		int   (*GetMachineState)(void* entity, const char* machine, char* out, int outSize);
		void  (*SetVector)(void* entity, const char* name, const float* xyz);
		bool  (*PlayMontage)(void* entity, const char* clip, const char* slot, float rate, float blendIn, float blendOut, float start, bool loop);
		void  (*StopMontage)(void* entity, const char* slot, float blendOut);   // slot "" = all; blendOut < 0: its own
		bool  (*IsMontagePlaying)(void* entity, const char* slot);
		float (*GetCurve)(void* entity, const char* name);
		bool  (*GetRootMotion)(void* entity, float* xyz, float* yaw);          // this frame, world space
		bool  (*GetBoneMatrix)(void* entity, const char* bone, float* out16);  // world, column major, of the last pose
		// Montages with sections ("Start@0; Loop@0.8>Loop; End@2.1>")
		bool  (*PlayMontageSections)(void* entity, const char* clip, const char* sections, const char* startSection, const char* slot,
			float rate, float blendIn, float blendOut);
		bool  (*JumpToSection)(void* entity, const char* section, const char* slot);
		bool  (*SetNextSection)(void* entity, const char* section, const char* next, const char* slot);
		int   (*GetSection)(void* entity, const char* slot, char* out, int outSize);
		// Bones that are not drawn, with all that hangs from them
		bool  (*HideBone)(void* entity, const char* bone, bool hide);          // false: it has no such bone
		void  (*ShowAllBones)(void* entity);
		// An entity that goes with a bone of another. offset and rotation null: it stays as it is now from the bone
		bool  (*Attach)(void* what, void* entity, const char* bone, const float* offset, const float* rotation);   // false: no such bone
		void  (*Release)(void* what);
		void  (*SetSpeed)(void* entity, float speed);                          // 1: as it was made
		float (*GetSpeed)(void* entity);
	};

	// "Lunex.Rigs": the Rig component (custom properties drive its drivers and constraints)
	struct RigService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		void  (*SetProperty)(void* entity, const char* name, const char* bone, float value);   // bone "" = of the object
		float (*GetProperty)(void* entity, const char* name, const char* bone);
		bool  (*GetBoneMatrix)(void* entity, const char* bone, float* out16);                   // world, column major, after the rig ran
		void  (*SetFrameRate)(void* entity, float fps);
		void  (*SetEnabled)(void* entity, bool enabled);
	};

	// "Lunex.ShapeKeys": shape keys of the entity's model (Blender's key_blocks)
	struct ShapeKeyService {
		uint32_t Size;
		bool  (*Has)(void* entity);
		bool  (*Set)(void* entity, const char* key, float value);   // false: no key with that name
		float (*Get)(void* entity, const char* key);
		int   (*Count)(void* entity);
		int   (*GetName)(void* entity, int index, char* out, int outSize);
		void  (*SetMute)(void* entity, const char* key, bool mute);
	};

	// "Lunex.Interface": variables, animation, focus and translations of the in-game interface (the
	// basic functions are in GameServices). Elements are found by the name of their entity
	struct InterfaceService {
		uint32_t Size;
		void   (*SetNumber)(const char* name, double value);
		void   (*SetText)(const char* name, const char* text);
		double (*GetNumber)(const char* name, double fallback);
		int    (*GetText)(const char* name, char* out, int outSize);
		bool   (*Animate)(const char* element, const char* property, float to, float seconds, const char* ease, float delay, int loops, bool pingPong);
		void   (*StopAnimations)(const char* element, const char* property);
		bool   (*IsAnimating)(const char* element);
		void   (*Focus)(const char* element);
		int    (*GetFocused)(char* out, int outSize);
		bool   (*IsTyping)();
		bool   (*WasSubmitted)(const char* element);
		bool   (*IsPressed)(const char* element);
		int    (*GetDropped)(const char* element, char* out, int outSize);
		int    (*GetSelected)(const char* element);
		void   (*SetSelected)(const char* element, int option);
		void   (*SetOptions)(const char* element, const char* options);   // one per line
		void   (*SetImage)(const char* element, const char* path);
		bool   (*SetLanguage)(const char* code);
		int    (*GetLanguage)(char* out, int outSize);
		int    (*LanguageCount)();
		int    (*GetLanguageName)(int index, char* out, int outSize);
		int    (*Translate)(const char* key, char* out, int outSize);
	};

	// "Lunex.Gamepad": pads with the layout of an Xbox one. Pad -1: the first one connected
	struct GamepadService {
		uint32_t Size;
		bool  (*IsConnected)(int pad);
		bool  (*IsDown)(int button, int pad);
		float (*GetAxis)(int axis, int pad);
	};

	struct FogValues {
		int Enabled;
		float Color[3];                // of the light it scatters
		float Density;                 // per unit of distance
		float Anisotropy;              // > 0: bright toward the lights
		float Absorption[3];
		float Emission[3];
		float EmissionStrength;
		float Height, Falloff;         // full density below Height, thinning above it
		float Distance;                // how far it reaches in front of the sky
	};

	// The clouds of the World (its Volumetric Clouds; meters, and meters per second)
	struct CloudValues {
		int32_t Enabled = 0;
		float Coverage = 0.45f, Type = 0.6f, Density = 1.0f, Cirrus = 0.3f;     // Type: 0 stratus, 1 cumulus
		float Altitude = 1500.0f, Thickness = 2500.0f;
		float Wind[2] = { 12.0f, 4.0f };                                        // X and Z
		float Shadow = 0.8f;
	};
	// Their color, and the light that is lost inside them
	struct CloudLook {
		float Color[3] = { 1.0f, 1.0f, 1.0f };
		float Absorption = 0.35f;                                               // 0 snow white, 1 dark hearts and bases
		float AbsorptionColor[3] = { 0.62f, 0.7f, 0.82f };                      // of the light that is left
		float Variation = 0.4f;                                                 // from one cloud to another
	};

	// The lightning of the clouds
	struct StormValues {
		float Lightning = 0.0f;                                                 // strikes per minute, 0 to 40
		float Power = 1.0f, Thunder = 1.0f;                                     // how bright, how loud
	};

	// "Lunex.World": the sky and the fog while the game runs (the scene's World is back when it stops)
	struct WorldService {
		uint32_t Size;
		void  (*GetFog)(FogValues* out);
		void  (*SetFog)(const FogValues* fog);
		float (*GetSkyStrength)();
		void  (*SetSkyStrength)(float strength);
		float (*GetSkyRotation)();
		void  (*SetSkyRotation)(float degrees);
		void  (*GetSkyColor)(float* rgb);
		void  (*SetSkyColor)(const float* rgb);                                 // the sky without an HDRI
		float (*GetTimeOfDay)();                                                // hour of a Day Night Sky, 0 to 24
		void  (*SetTimeOfDay)(float hour);
		float (*GetDayLength)();                                                // minutes a day lasts, 0: it stands still
		void  (*SetDayLength)(float minutes);
		void  (*GetSunDirection)(float* xyz);                                   // toward the sun
		void  (*GetClouds)(CloudValues* out);
		void  (*SetClouds)(const CloudValues* clouds);
		void  (*GetCloudLook)(CloudLook* out);
		void  (*SetCloudLook)(const CloudLook* look);
		void  (*GetStorm)(StormValues* out);
		void  (*SetStorm)(const StormValues* storm);
		void  (*StrikeLightning)(const float* xyz, float power);                // ends there; seen on this machine
	};

	// "Lunex.Settings": any option of the project settings by its path ("Section.Field",
	// "Section.Group.Field"): "PostProcessPreferences.Exposure", "Physics.Gravity",
	// "PostProcessPreferences.PathTracer.SamplesPerPixel"... Changes last until the scene
	// ends, unless they are saved; "Window.*" and "User.*" last until the game closes
	struct SettingsService {
		uint32_t Size;
		int  (*Get)(const char* path, float* out4);                             // numbers it has (0: text, -1: no option)
		bool (*Set)(const char* path, const float* numbers, int count);
		int  (*GetText)(const char* path, char* out, int outSize);              // full length, -1: no option
		bool (*SetText)(const char* path, const char* text);
		bool (*Save)(const char* path);                                         // the player's options: the next run starts with it
		bool (*Reset)(const char* path);                                        // the value the game started with, no longer saved
		void (*ResetAll)();
	};

	// "Lunex.Data": the tables of the game (.ludata). `table` is what Open gave, -1: it cannot be read
	struct DataService {
		uint32_t Size;
		int      (*Open)(const char* path);                                     // relative to the assets
		uint32_t (*GetVersion)(int table);                                      // another number after every change
		int      (*RowCount)(int table);
		int      (*ColumnCount)(int table);
		int      (*GetRowName)(int table, int row, char* out, int outSize);
		int      (*GetColumnName)(int table, int column, char* out, int outSize);
		bool     (*Has)(int table, const char* row, const char* column);        // no column: only the row
		int      (*Get)(int table, const char* row, const char* column, float* out4);                 // numbers it has (0: text, -1: no such cell)
		int      (*GetText)(int table, const char* row, const char* column, char* out, int outSize);  // full length, -1: no such cell
	};

	// "Lunex.Profiler": what the frames cost (the Stats panel of the editor)
	struct ProfilerSection { char Name[64]; float CpuMs, GpuMs; int Depth; };   // smoothed; GpuMs -1: not measured
	struct ProfilerFrame {
		float AverageMs, MaxMs, OnePercentLowFps;
		uint32_t DrawCalls, Meshes, CulledMeshes;
		uint64_t Triangles, ProcessMemory, VideoMemoryTotal, VideoMemoryFree;   // bytes
	};
	struct ProfilerService {
		uint32_t Size;
		int  (*GetSections)(ProfilerSection* out, int max);                     // how many there are
		void (*GetFrame)(ProfilerFrame* out);
		bool (*Write)(const char* path);
	};

	// Scripts compiled again while the game runs ("Lunex.Reload"). Types as VarType (LunexScriptingAPI.h)
	struct ReloadService {
		uint32_t Size;
		bool (*IsReloading)();
		bool (*Restore)(const char* name, int type, void* data);   // the value the earlier version left; false: none
		void (*Keep)(const char* name, int type, void* data);
	};

	// ========================================================================
	// WRAPPERS (what scripts use)
	// ========================================================================

	namespace ServiceText {
		// A text function of the engine (it returns the full length) into a string
		template<typename Fn>
		std::string Read(Fn fn) {
			char buffer[256];
			const int length = fn(buffer, static_cast<int>(sizeof(buffer)));
			if (length < 0) return {};
			if (length < static_cast<int>(sizeof(buffer))) return std::string(buffer);
			std::string big(static_cast<size_t>(length) + 1, '\0');
			fn(big.data(), length + 1);
			big.resize(static_cast<size_t>(length));
			return big;
		}
	}

	// scene.FindByID(id), scene.SetParent(child, parent), scene.Raycast(from, dir, 50.0f, hit)...
	class SceneAPI {
	public:
		struct Hit { void* Entity = nullptr; Vec3 Point, Normal; float Distance = 0.0f; };

		SceneAPI(const SceneService* table = nullptr) : m_T(table) {}

		bool Exists(void* entity) const                 { return m_T && m_T->Exists(entity); }
		std::string GetName(void* entity) const         { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetName(entity, b, n); }) : std::string(); }
		void SetName(void* entity, const std::string& name) { if (m_T) m_T->SetName(entity, name.c_str()); }
		uint64_t GetID(void* entity) const              { return m_T ? m_T->GetID(entity) : 0; }
		void* FindByID(uint64_t id) const               { return m_T ? m_T->FindByID(id) : nullptr; }
		void* GetParent(void* entity) const             { return m_T ? m_T->GetParent(entity) : nullptr; }
		void SetParent(void* entity, void* parent)      { if (m_T) m_T->SetParent(entity, parent); }
		int GetChildCount(void* entity) const           { return m_T ? m_T->GetChildCount(entity) : 0; }
		void* GetChild(void* entity, int index) const   { return m_T ? m_T->GetChild(entity, index) : nullptr; }
		void* Duplicate(void* entity)                   { return m_T ? m_T->Duplicate(entity) : nullptr; }
		// An empty entity (with a transform). Its handle is valid until it is destroyed
		void* Create(const std::string& name, void* parent = nullptr) { return m_T ? m_T->Create(name.c_str(), parent) : nullptr; }
		// A prefab (.luprefab), placed in the world. Null: there is no such file. Its scripts start at the next update
		void* Instantiate(const std::string& prefab, const Vec3& position, const Vec3& rotation = Vec3(0, 0, 0)) {
			const float p[3] = { position.x, position.y, position.z }, r[3] = { rotation.x, rotation.y, rotation.z };
			return m_T ? m_T->Instantiate(prefab.c_str(), p, r) : nullptr;
		}
		// See PreloadScene and GetPreloadProgress of Script
		void Preload(const std::string& scenePath)      { if (m_T) m_T->Preload(scenePath.c_str()); }
		float GetPreloadProgress() const                { return m_T ? m_T->GetPreloadProgress() : -1.0f; }
		// With its children, at the end of the frame: until then it still exists
		void Destroy(void* entity)                      { if (m_T) m_T->Destroy(entity); }
		// Not drawn, with its children; its physics and scripts go on
		void SetVisible(void* entity, bool visible)     { if (m_T) m_T->SetVisible(entity, visible); }
		bool IsVisible(void* entity) const              { return m_T && m_T->IsVisible(entity); }
		Vec3 GetWorldPosition(void* entity) const       { float p[3] = { 0, 0, 0 }; if (m_T) m_T->GetWorldPosition(entity, p); return Vec3(p[0], p[1], p[2]); }
		bool Raycast(const Vec3& from, const Vec3& direction, float distance, Hit& hit) const {
			if (!m_T) return false;
			const float f[3] = { from.x, from.y, from.z }, d[3] = { direction.x, direction.y, direction.z };
			float p[3], n[3];
			if (!m_T->Raycast(f, d, distance, &hit.Entity, p, n, &hit.Distance)) return false;
			hit.Point = Vec3(p[0], p[1], p[2]);
			hit.Normal = Vec3(n[0], n[1], n[2]);
			return true;
		}
		bool Raycast(const Vec3& from, const Vec3& direction, float distance = 1000.0f) const { Hit hit; return Raycast(from, direction, distance, hit); }

	private:
		const SceneService* m_T;
	};

	// What is around, in the 3D physics world:
	//     PhysicsAPI::Hit hit;
	//     if (physics.Raycast(eyes, forward, 50.0f, hit)) ...                              // never this entity itself
	//     PhysicsAPI::Filter enemies; enemies.Layers = "Enemy"; enemies.Draw = 1.0f;       // (seen for a second)
	//     for (auto& hit : physics.OverlapSphere(transform.GetPosition(), 5.0f, enemies)) SendEvent(hit.Entity, "Damage", 10.0f);
	class PhysicsAPI {
	public:
		// Bone: which one was hit, when it is the hit box of a skeleton (Ragdoll component with Hit Boxes)
		struct Hit { void* Entity = nullptr; Vec3 Point, Normal; float Distance = 0.0f; bool Trigger = false; std::string Bone;
			std::string Surface;         // what it is made of there ("Metal", "Wood"...): the Surface of the material of that triangle
		};
		struct Filter {
			std::string Layers;          // collision layers, separated by commas; empty: all
			std::string Tag;             // gameplay tags, separated by commas; empty: any entity
			void* Ignore = nullptr;      // with its children; null: the entity of the script
			bool IgnoreNone = false;
			bool Triggers = false;
			float Draw = 0.0f;           // seconds that the query stays on screen
		};

		PhysicsAPI(const GameplayService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		bool Raycast(const Vec3& from, const Vec3& direction, float distance, Hit& hit) const { return Raycast(from, direction, distance, hit, Filter()); }
		bool Raycast(const Vec3& from, const Vec3& direction, float distance, Hit& hit, const Filter& filter) const { return First(0, Vec3(0, 0, 0), from, direction, distance, Vec3(0, 0, 0), hit, filter); }
		bool SphereCast(const Vec3& from, float radius, const Vec3& direction, float distance, Hit& hit) const { return SphereCast(from, radius, direction, distance, hit, Filter()); }
		bool SphereCast(const Vec3& from, float radius, const Vec3& direction, float distance, Hit& hit, const Filter& filter) const { return First(1, Vec3(radius, 0, 0), from, direction, distance, Vec3(0, 0, 0), hit, filter); }
		// (half: half of each side; rotation in degrees)
		bool BoxCast(const Vec3& from, const Vec3& half, const Vec3& rotation, const Vec3& direction, float distance, Hit& hit) const { return BoxCast(from, half, rotation, direction, distance, hit, Filter()); }
		bool BoxCast(const Vec3& from, const Vec3& half, const Vec3& rotation, const Vec3& direction, float distance, Hit& hit, const Filter& filter) const { return First(2, half, from, direction, distance, rotation, hit, filter); }
		bool CapsuleCast(const Vec3& from, float radius, float height, const Vec3& direction, float distance, Hit& hit) const { return CapsuleCast(from, radius, height, direction, distance, hit, Filter()); }
		bool CapsuleCast(const Vec3& from, float radius, float height, const Vec3& direction, float distance, Hit& hit, const Filter& filter) const { return First(3, Vec3(radius, height, 0), from, direction, distance, Vec3(0, 0, 0), hit, filter); }

		// Everything on the way, the closest first (each entity once)
		std::vector<Hit> RaycastAll(const Vec3& from, const Vec3& direction, float distance) const { return RaycastAll(from, direction, distance, Filter()); }
		std::vector<Hit> RaycastAll(const Vec3& from, const Vec3& direction, float distance, const Filter& filter) const { return Ask(1, 0, Vec3(0, 0, 0), from, direction, distance, Vec3(0, 0, 0), filter); }
		std::vector<Hit> SphereCastAll(const Vec3& from, float radius, const Vec3& direction, float distance) const { return SphereCastAll(from, radius, direction, distance, Filter()); }
		std::vector<Hit> SphereCastAll(const Vec3& from, float radius, const Vec3& direction, float distance, const Filter& filter) const { return Ask(1, 1, Vec3(radius, 0, 0), from, direction, distance, Vec3(0, 0, 0), filter); }
		// What is inside
		std::vector<Hit> OverlapSphere(const Vec3& center, float radius) const { return OverlapSphere(center, radius, Filter()); }
		std::vector<Hit> OverlapSphere(const Vec3& center, float radius, const Filter& filter) const { return Ask(2, 1, Vec3(radius, 0, 0), center, Vec3(0, 1, 0), 0.0f, Vec3(0, 0, 0), filter); }
		std::vector<Hit> OverlapBox(const Vec3& center, const Vec3& half, const Vec3& rotation = Vec3(0, 0, 0)) const { return OverlapBox(center, half, rotation, Filter()); }
		std::vector<Hit> OverlapBox(const Vec3& center, const Vec3& half, const Vec3& rotation, const Filter& filter) const { return Ask(2, 2, half, center, Vec3(0, 1, 0), 0.0f, rotation, filter); }
		std::vector<Hit> OverlapCapsule(const Vec3& center, float radius, float height) const { return OverlapCapsule(center, radius, height, Filter()); }
		std::vector<Hit> OverlapCapsule(const Vec3& center, float radius, float height, const Filter& filter) const { return Ask(2, 3, Vec3(radius, height, 0), center, Vec3(0, 1, 0), 0.0f, Vec3(0, 0, 0), filter); }

		// The collision layer of a body or a character (null: this entity). Names: Project Settings > Physics
		std::string GetLayer(void* entity = nullptr) const { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetLayer(entity ? entity : m_Self, b, n); }) : std::string(); }
		bool SetLayer(const std::string& layer, void* entity = nullptr) { return m_T && m_T->SetLayer(entity ? entity : m_Self, layer.c_str()); }

	private:
		std::vector<Hit> Ask(int mode, int shape, const Vec3& size, const Vec3& from, const Vec3& d, float distance, const Vec3& r, const Filter& f) const {
			if (!m_T) return {};
			const GameplayQuery q = { mode, shape, { size.x, size.y, size.z }, { r.x, r.y, r.z }, { from.x, from.y, from.z }, { d.x, d.y, d.z }, distance,
				f.Layers.c_str(), f.Tag.c_str(), f.IgnoreNone ? nullptr : f.Ignore ? f.Ignore : m_Self, f.Triggers ? 1 : 0, f.Draw };
			std::vector<GameplayHit> raw(mode == 0 ? 1 : 64);
			int count = m_T->Query(&q, raw.data(), static_cast<int>(raw.size()));
			if (count > static_cast<int>(raw.size())) { raw.resize(static_cast<size_t>(count)); count = m_T->Query(&q, raw.data(), count); }
			std::vector<Hit> hits;
			for (int i = 0; i < count && i < static_cast<int>(raw.size()); i++) {
				const GameplayHit& h = raw[static_cast<size_t>(i)];
				hits.push_back({ h.Entity, Vec3(h.Point[0], h.Point[1], h.Point[2]), Vec3(h.Normal[0], h.Normal[1], h.Normal[2]), h.Distance, h.Trigger != 0,
					ServiceText::Read([&](char* b, int n) { return m_T->GetHitBone(i, b, n); }), ServiceText::Read([&](char* b, int n) { return m_T->GetHitSurface(i, b, n); }) });
			}
			return hits;
		}
		bool First(int shape, const Vec3& size, const Vec3& from, const Vec3& d, float distance, const Vec3& r, Hit& hit, const Filter& f) const {
			const auto hits = Ask(0, shape, size, from, d, distance, r, f);
			if (hits.empty()) return false;
			hit = hits[0];
			return true;
		}
		const GameplayService* m_T;
		void* m_Self;
	};

	// Labels with levels: an entity with "Enemy.Flying" has "Enemy" too. Null entity: the one of the script
	//     if (tags.Has("Enemy", other)) ...      for (void* e : tags.FindAll("Pickup")) ...
	class TagsAPI {
	public:
		TagsAPI(const GameplayService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		bool Has(const std::string& tag, void* entity = nullptr) const { return m_T && m_T->HasTag(entity ? entity : m_Self, tag.c_str()); }
		bool Add(const std::string& tag, void* entity = nullptr)       { return m_T && m_T->AddTag(entity ? entity : m_Self, tag.c_str()); }
		bool Remove(const std::string& tag, void* entity = nullptr)    { return m_T && m_T->RemoveTag(entity ? entity : m_Self, tag.c_str()); }
		int Count(const std::string& tag) const                        { return m_T ? m_T->FindTagged(tag.c_str(), nullptr, 0) : 0; }
		std::vector<void*> FindAll(const std::string& tag) const {
			std::vector<void*> found(static_cast<size_t>(Count(tag)));
			if (!found.empty()) m_T->FindTagged(tag.c_str(), found.data(), static_cast<int>(found.size()));
			return found;
		}
		// The closest to a point (never this entity); radius 0: however far. Null when there is none
		void* Nearest(const std::string& tag, const Vec3& to, float radius = 0.0f) const { const float p[3] = { to.x, to.y, to.z }; return m_T ? m_T->NearestTagged(tag.c_str(), p, radius, m_Self) : nullptr; }

	private:
		const GameplayService* m_T;
		void* m_Self;
	};

	// The Interactor and the Interactable components (null entity: the one of the script)
	class InteractionAPI {
	public:
		InteractionAPI(const GameplayService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		void* GetFocused(void* interactor = nullptr) const      { return m_T ? m_T->GetFocused(interactor ? interactor : m_Self) : nullptr; }
		// Uses it now, whatever the distance
		bool Use(void* target, void* who = nullptr)             { return m_T && m_T->Interact(who ? who : m_Self, target); }
		void SetEnabled(bool enabled, void* entity = nullptr)   { if (m_T) m_T->SetInteractable(entity ? entity : m_Self, enabled); }
		void SetPrompt(const std::string& prompt, void* entity = nullptr) { if (m_T) m_T->SetPrompt(entity ? entity : m_Self, prompt.c_str()); }

	private:
		const GameplayService* m_T;
		void* m_Self;
	};

	// The behavior tree of an entity and what it knows (null entity: the one of the script)
	//     behavior.SetEntity("Target", player);  behavior.SetBool("Alert", true);
	//     void OnBehaviorTask(const std::string& task) override { if (task == "Attack") { Swing(); behavior.Finish(); } }
	class BehaviorAPI {
	public:
		BehaviorAPI(const BehaviorService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		bool Exists(void* entity = nullptr) const                                       { return m_T && m_T->Has(Who(entity)); }

		// ---- Blackboard (Set returns false when the key is of another kind)
		bool IsSet(const std::string& key, void* entity = nullptr) const                { return m_T && m_T->IsSet(Who(entity), key.c_str()); }
		float GetFloat(const std::string& key, void* entity = nullptr) const            { return GetVector(key, entity).x; }
		int GetInt(const std::string& key, void* entity = nullptr) const                { return static_cast<int>(GetFloat(key, entity)); }
		bool GetBool(const std::string& key, void* entity = nullptr) const              { return GetFloat(key, entity) != 0.0f; }
		Vec3 GetVector(const std::string& key, void* entity = nullptr) const            { float v[3] = { 0, 0, 0 }; if (m_T) m_T->GetValue(Who(entity), key.c_str(), v); return Vec3(v[0], v[1], v[2]); }
		std::string GetString(const std::string& key, void* entity = nullptr) const     { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetText(Who(entity), key.c_str(), b, n); }) : std::string(); }
		void* GetEntity(const std::string& key, void* entity = nullptr) const           { return m_T ? m_T->GetEntity(Who(entity), key.c_str()) : nullptr; }
		bool SetFloat(const std::string& key, float value, void* entity = nullptr)      { const float v[3] = { value, 0, 0 }; return Set(key, 0, v, "", nullptr, entity); }
		bool SetInt(const std::string& key, int value, void* entity = nullptr)          { return SetFloat(key, static_cast<float>(value), entity); }
		bool SetBool(const std::string& key, bool value, void* entity = nullptr)        { return SetFloat(key, value ? 1.0f : 0.0f, entity); }
		bool SetVector(const std::string& key, const Vec3& value, void* entity = nullptr) { const float v[3] = { value.x, value.y, value.z }; return Set(key, 1, v, "", nullptr, entity); }
		bool SetString(const std::string& key, const std::string& value, void* entity = nullptr) { const float v[3] = { 0, 0, 0 }; return Set(key, 2, v, value.c_str(), nullptr, entity); }
		bool SetEntity(const std::string& key, void* value, void* entity = nullptr)     { const float v[3] = { 0, 0, 0 }; return Set(key, 3, v, "", value, entity); }
		void Clear(const std::string& key, void* entity = nullptr)                      { if (m_T) m_T->Clear(Who(entity), key.c_str()); }

		// ---- The tree
		// Ends a Script Task (empty: the ones that are running)
		bool Finish(bool success = true, const std::string& task = "")                  { return m_T && m_T->Finish(m_Self, success, task.c_str()); }
		void Restart(void* entity = nullptr)                                            { if (m_T) m_T->Restart(Who(entity)); }
		void SetEnabled(bool enabled, void* entity = nullptr)                           { if (m_T) m_T->SetEnabled(Who(entity), enabled); }
		bool IsEnabled(void* entity = nullptr) const                                    { return m_T && m_T->IsEnabled(Who(entity)); }
		// Another .lubehavior; it starts with the next frame
		bool SetTree(const std::string& path, void* entity = nullptr)                   { return m_T && m_T->SetTree(Who(entity), path.c_str()); }
		// The tasks that are running ("Move To")
		std::string GetCurrent(void* entity = nullptr) const                            { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetCurrent(Who(entity), b, n); }) : std::string(); }

	private:
		void* Who(void* entity) const { return entity ? entity : m_Self; }
		bool Set(const std::string& key, int type, const float* v, const char* text, void* value, void* entity) { return m_T && m_T->SetValue(Who(entity), key.c_str(), type, v, text, value); }
		const BehaviorService* m_T;
		void* m_Self;
	};

	// Cinematics (null entity: the one of the script)
	//     sequence.Play(director);  sequence.Bind("Hero", player, director);
	//     void OnSequenceFinished(const std::string& name, void* who) override { if (name == "Intro") StartGame(); }
	class SequenceAPI {
	public:
		SequenceAPI(const SequenceService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		bool Exists(void* entity = nullptr) const                   { return m_T && m_T->Has(Who(entity)); }
		bool Play(void* entity = nullptr, bool fromStart = true)    { return m_T && m_T->Play(Who(entity), fromStart); }
		bool Resume(void* entity = nullptr)                         { return Play(entity, false); }
		bool Pause(void* entity = nullptr)                          { return m_T && m_T->Pause(Who(entity)); }
		bool Stop(void* entity = nullptr)                           { return m_T && m_T->Stop(Who(entity)); }       // without OnSequenceFinished
		bool Skip(void* entity = nullptr)                           { return m_T && m_T->Skip(Who(entity)); }       // to its end
		bool IsPlaying(void* entity = nullptr) const                { return m_T && m_T->IsPlaying(Who(entity)); }
		float GetTime(void* entity = nullptr) const                 { return m_T ? m_T->GetTime(Who(entity)) : 0.0f; }
		void SetTime(float seconds, void* entity = nullptr)         { if (m_T) m_T->SetTime(Who(entity), seconds); }
		float GetLength(void* entity = nullptr) const               { return m_T ? m_T->GetLength(Who(entity)) : 0.0f; }
		float GetSpeed(void* entity = nullptr) const                { return m_T ? m_T->GetSpeed(Who(entity)) : 1.0f; }
		void SetSpeed(float speed, void* entity = nullptr)          { if (m_T) m_T->SetSpeed(Who(entity), speed); }
		// Another entity takes the part of `name` (null: the one of the sequence again)
		bool Bind(const std::string& name, void* other, void* entity = nullptr) { return m_T && m_T->Bind(Who(entity), name.c_str(), other); }
		// A file, once ("Cinematics/Intro.lusequence"). Returns the entity that plays it
		void* PlayFile(const std::string& path)                     { return m_T ? m_T->PlayFile(path.c_str()) : nullptr; }

	private:
		void* Who(void* entity) const { return entity ? entity : m_Self; }
		const SequenceService* m_T;
		void* m_Self;
	};

	// Navigation (null entity: the one of the script)
	//     nav.MoveTo(Vec3(4, 0, 8));  if (nav.HasArrived()) ...;  auto way = nav.FindPath(from, to);
	class NavigationAPI {
	public:
		enum class State { NoAgent = -1, Idle = 0, Moving, Arrived, Failed, OnLink };
		NavigationAPI(const NavigationService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		bool HasMesh() const                                        { return m_T && m_T->HasMesh(); }
		// The corners of the way (empty: there is none). `complete` false: it only gets as close as it can
		std::vector<Vec3> FindPath(const Vec3& from, const Vec3& to, bool* complete = nullptr) const {
			std::vector<Vec3> out;
			if (!m_T) return out;
			float corners[256 * 3];
			const float a[3] = { from.x, from.y, from.z }, b[3] = { to.x, to.y, to.z };
			bool whole = false;
			const int n = m_T->FindPath(a, b, corners, 256, &whole);
			for (int i = 0; i < n; i++) out.emplace_back(corners[i * 3], corners[i * 3 + 1], corners[i * 3 + 2]);
			if (complete) *complete = whole && n > 0;
			return out;
		}
		bool CanReach(const Vec3& from, const Vec3& to) const       { bool complete = false; return !FindPath(from, to, &complete).empty() && complete; }
		bool ClosestPoint(const Vec3& at, Vec3& out, float range = 2.0f) const { return Call3(out, [&](float* o) { const float p[3] = { at.x, at.y, at.z }; return m_T->ClosestPoint(p, range, o); }); }
		bool RandomPoint(const Vec3& center, float radius, Vec3& out) const    { return Call3(out, [&](float* o) { const float p[3] = { center.x, center.y, center.z }; return m_T->RandomPoint(p, radius, o); }); }
		// Walks a straight line on the mesh: true when something stops it (`hit` is there)
		bool Raycast(const Vec3& from, const Vec3& to, Vec3& hit) const        { return Call3(hit, [&](float* o) { const float a[3] = { from.x, from.y, from.z }, b[3] = { to.x, to.y, to.z }; return m_T->Raycast(a, b, o); }); }

		// ---- Nav Agent ----
		bool MoveTo(const Vec3& target, void* entity = nullptr)     { const float p[3] = { target.x, target.y, target.z }; return m_T && m_T->MoveTo(Who(entity), p); }
		void Stop(void* entity = nullptr)                           { if (m_T) m_T->Stop(Who(entity)); }
		State GetState(void* entity = nullptr) const                { return m_T ? static_cast<State>(m_T->GetState(Who(entity))) : State::NoAgent; }
		bool IsMoving(void* entity = nullptr) const                 { const State s = GetState(entity); return s == State::Moving || s == State::OnLink; }
		bool HasArrived(void* entity = nullptr) const               { return GetState(entity) == State::Arrived; }
		float GetRemaining(void* entity = nullptr) const            { return m_T ? m_T->GetRemaining(Who(entity)) : 0.0f; }
		Vec3 GetVelocity(void* entity = nullptr) const              { float v[3] = {}; if (m_T) m_T->GetVelocity(Who(entity), v); return Vec3(v[0], v[1], v[2]); }
		void Warp(const Vec3& at, void* entity = nullptr)           { const float p[3] = { at.x, at.y, at.z }; if (m_T) m_T->Warp(Who(entity), p); }
		// Meters per second (0: the one of the Character Controller)
		void SetSpeed(float speed, void* entity = nullptr)          { if (m_T) m_T->SetSpeed(Who(entity), speed); }
		float GetSpeed(void* entity = nullptr) const                { return m_T ? m_T->GetSpeed(Who(entity)) : 0.0f; }
		// Off: it is not moved, and the others do not see it (somebody dead, or driven by an animation)
		void SetEnabled(bool enabled, void* entity = nullptr)       { if (m_T) m_T->SetEnabled(Who(entity), enabled); }
		bool IsEnabled(void* entity = nullptr) const                { return m_T && m_T->IsEnabled(Who(entity)); }
		// Close enough to the mesh to walk on it
		bool IsOnMesh(void* entity = nullptr) const                 { return m_T && m_T->IsOnMesh(Who(entity)); }

	private:
		template<typename F> bool Call3(Vec3& out, F&& f) const { float o[3] = {}; if (!m_T || !f(o)) return false; out = Vec3(o[0], o[1], o[2]); return true; }
		void* Who(void* entity) const { return entity ? entity : m_Self; }
		const NavigationService* m_T;
		void* m_Self;
	};

	// Routes (null entity: the one of the script)
	//     route.Pause();  ...  route.Resume();   // it goes back to the closest point of its curve
	//     Vec3 p; route.PositionAt(0.5f, p, curveEntity);
	class RouteAPI {
	public:
		enum class State { NoRoute = -1, Walking = 0, Waiting, Attending, Returning, Paused, Finished };
		RouteAPI(const RouteService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		bool Exists(void* entity = nullptr) const                   { return m_T && m_T->Has(Who(entity)); }
		void Pause(void* entity = nullptr)                          { if (m_T) m_T->Pause(Who(entity)); }
		void Resume(void* entity = nullptr)                         { if (m_T) m_T->Resume(Who(entity)); }      // also ends attending
		State GetState(void* entity = nullptr) const                { return m_T ? static_cast<State>(m_T->GetState(Who(entity))) : State::NoRoute; }
		bool IsWalking(void* entity = nullptr) const                { const State s = GetState(entity); return s == State::Walking || s == State::Returning; }
		void SetSpeed(float speed, void* entity = nullptr)          { if (m_T) m_T->SetSpeed(Who(entity), speed); }
		float GetSpeed(void* entity = nullptr) const                { return m_T ? m_T->GetSpeed(Who(entity)) : 0.0f; }
		float GetDistance(void* entity = nullptr) const             { return m_T ? m_T->GetDistance(Who(entity)) : 0.0f; }
		float GetProgress(void* entity = nullptr) const             { return m_T ? m_T->GetProgress(Who(entity)) : 0.0f; }
		// A point of a curve, in the world (at 0..1 of its length)
		bool PositionAt(float at, Vec3& out, void* entity = nullptr) const {
			float o[3] = {};
			if (!m_T || !m_T->PositionAt(Who(entity), at, o)) return false;
			out = Vec3(o[0], o[1], o[2]);
			return true;
		}
		// Which way it goes there (length 1)
		bool DirectionAt(float at, Vec3& out, void* entity = nullptr) const {
			float o[3] = {};
			if (!m_T || !m_T->DirectionAt(Who(entity), at, o)) return false;
			out = Vec3(o[0], o[1], o[2]);
			return true;
		}
		// The point of the curve closest to `to`, and where it is (0..1)
		bool Closest(const Vec3& to, float& at, Vec3& point, void* entity = nullptr) const {
			const float i[3] = { to.x, to.y, to.z };
			float o[3] = {};
			if (!m_T || !m_T->Closest(Who(entity), i, &at, o)) return false;
			point = Vec3(o[0], o[1], o[2]);
			return true;
		}
		float GetLength(void* entity = nullptr) const               { return m_T ? m_T->Length(Who(entity)) : 0.0f; }   // meters
		// Where a route in the mode Held keeps it: a lift, a train, a camera on a rail
		void SetPlace(float at, void* entity = nullptr)             { if (m_T) m_T->SetPlace(Who(entity), at); }

	private:
		void* Who(void* entity) const { return entity ? entity : m_Self; }
		const RouteService* m_T;
		void* m_Self;
	};

	// The game's music: sections, layers that follow game parameters, stingers
	//     music.Play("Music/Level.lumusic");   music.GoTo("Combat");   music.PlayStinger("Hit");
	//     audio.SetParameter("Intensity", 0.8f);   // its layers follow it
	//     audio.SetState("Mood", "Calm");          // music that follows "Mood" goes to "Calm"
	class MusicAPI {
	public:
		enum class Sync { Default = -1, Immediate = 0, Beat, Bar, End };
		MusicAPI(const MusicService* table = nullptr) : m_T(table) {}

		bool Play(const std::string& music, float fadeIn = 1.0f, const std::string& section = "") { return m_T && m_T->Play(music.c_str(), fadeIn, section.c_str()); }
		void Stop(float fade = 1.0f)                                 { if (m_T) m_T->Stop(fade); }
		bool GoTo(const std::string& section, Sync sync = Sync::Default) { return m_T && m_T->GoTo(section.c_str(), static_cast<int>(sync)); }
		bool PlayStinger(const std::string& name)                    { return m_T && m_T->Stinger(name.c_str()); }
		void SetVolume(float volume)                                 { if (m_T) m_T->SetVolume(volume); }

		bool IsPlaying() const                                       { return Status().Playing; }
		std::string GetSection() const                               { return Status().Section; }
		std::string GetNext() const                                  { return Status().Next; }   // the one it is going to
		int GetBar() const                                           { return Status().Bar; }
		int GetBeat() const                                          { return Status().Beat; }
		float GetPosition() const                                    { return Status().Position; }
		int GetLoops() const                                         { return Status().Loops; }

	private:
		struct Info { bool Playing = false; std::string Section, Next; float Position = 0.0f; int Bar = 0, Beat = 0, Loops = 0; };
		Info Status() const {
			Info i;
			if (!m_T) return i;
			char section[128] = {}, next[128] = {};
			i.Playing = m_T->GetStatus(section, next, sizeof(section), &i.Position, &i.Bar, &i.Beat, &i.Loops);
			i.Section = section;
			i.Next = next;
			return i;
		}
		const MusicService* m_T;
	};

	// States, switches, entity parameters and the voices that play (the audio of LunexScriptingAPI.h sets them)
	//     if (audioInfo.GetState("Mood") == "Combat") ...
	class AudioInfoAPI {
	public:
		struct Voice { uint64_t ID = 0; std::string Name, Clip, Bus; float Time = 0.0f, Duration = 0.0f, Volume = 1.0f, Pitch = 1.0f, Distance = 0.0f; };
		AudioInfoAPI(const AudioService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		std::string GetState(const std::string& group) const        { char v[128] = {}; if (m_T) m_T->GetState(group.c_str(), v, sizeof(v)); return v; }
		std::string GetSwitch(const std::string& group, void* entity = nullptr) const { char v[128] = {}; if (m_T) m_T->GetSwitch(group.c_str(), entity ? entity : m_Self, v, sizeof(v)); return v; }
		float GetParameter(const std::string& name, void* entity = nullptr) const { return m_T ? m_T->GetParameter(name.c_str(), entity) : 0.0f; }
		// What a bus of the mixer is sounding now: peak of both channels, 0..1
		float GetBusLevel(const std::string& bus) const { float lr[2] = { 0.0f, 0.0f }; if (m_T) m_T->GetBusLevel(bus.c_str(), lr); return std::max(lr[0], lr[1]); }
		std::vector<Voice> GetVoices() const {
			std::vector<Voice> out;
			if (!m_T) return out;
			AudioVoiceDesc list[256];
			const int n = std::min(m_T->GetVoices(list, 256), 256);
			for (int i = 0; i < n; i++) out.push_back({ list[i].Voice, list[i].Name, list[i].Clip, list[i].Bus, list[i].Time, list[i].Duration, list[i].Volume, list[i].Pitch, list[i].Distance });
			return out;
		}

	private:
		const AudioService* m_T;
		void* m_Self;
	};

	// What this entity perceives (its Perception component)
	//     for (auto& p : perception.GetPerceived()) if (p.Seen) Chase(p.Entity);   perception.MakeNoise(position, 1.0f);
	class PerceptionAPI {
	public:
		struct Perceived { void* Entity = nullptr; bool Seen = false, Heard = false; Vec3 Position; float Age = 0.0f; };
		PerceptionAPI(const PerceptionService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		// Now or remembered, the most recent first
		std::vector<Perceived> GetPerceived(void* entity = nullptr) const {
			std::vector<Perceived> out;
			if (!m_T) return out;
			PerceivedInfo items[64];
			const int n = m_T->GetPerceived(Who(entity), items, 64);
			for (int i = 0; i < n && i < 64; i++)
				out.push_back({ items[i].Entity, items[i].Seen != 0, items[i].Heard != 0, Vec3(items[i].Position[0], items[i].Position[1], items[i].Position[2]), items[i].Age });
			return out;
		}
		bool Perceives(void* target, void* entity = nullptr) const  { for (const auto& p : GetPerceived(entity)) if (p.Entity == target) return true; return false; }
		bool Sees(void* target, void* entity = nullptr) const       { for (const auto& p : GetPerceived(entity)) if (p.Entity == target) return p.Seen; return false; }
		// Heard by those within their Hearing Range times `loudness`; `who` made it (null: this entity)
		void MakeNoise(const Vec3& at, float loudness = 1.0f, void* who = nullptr) { const float p[3] = { at.x, at.y, at.z }; if (m_T) m_T->MakeNoise(p, loudness, Who(who)); }
		// Right now, with its sight (range, angle, what hides)
		bool CanSee(void* target, void* entity = nullptr) const     { return m_T && m_T->CanSee(Who(entity), target); }
		void Forget(void* target = nullptr, void* entity = nullptr) { if (m_T) m_T->Forget(Who(entity), target); }

	private:
		void* Who(void* entity) const { return entity ? entity : m_Self; }
		const PerceptionService* m_T;
		void* m_Self;
	};

	// Shapes over the game to see what it is doing (not in a compiled game, unless it starts with --debug-draw)
	//     draw.Line(a, b);  draw.Sphere(center, 2.0f, Vec3(1, 0, 0), 3.0f);  draw.Text(head, "Alert");
	class DrawAPI {
	public:
		DrawAPI(const GameplayService* table = nullptr) : m_T(table) {}

		void Line(const Vec3& a, const Vec3& b, const Vec3& color = Vec3(1, 0.85f, 0.2f), float seconds = 0.0f)             { Shape(0, a, b, nullptr, color, seconds); }
		void Arrow(const Vec3& a, const Vec3& b, const Vec3& color = Vec3(1, 0.85f, 0.2f), float seconds = 0.0f)            { Shape(1, a, b, nullptr, color, seconds); }
		void Sphere(const Vec3& center, float radius, const Vec3& color = Vec3(1, 0.85f, 0.2f), float seconds = 0.0f)       { Shape(2, center, Vec3(radius, 0, 0), nullptr, color, seconds); }
		void Box(const Vec3& center, const Vec3& half, const Vec3& rotation = Vec3(0, 0, 0), const Vec3& color = Vec3(1, 0.85f, 0.2f), float seconds = 0.0f) { Shape(3, center, half, &rotation, color, seconds); }
		void Capsule(const Vec3& center, float radius, float height, const Vec3& color = Vec3(1, 0.85f, 0.2f), float seconds = 0.0f) { Shape(4, center, Vec3(radius, height, 0), nullptr, color, seconds); }
		void Point(const Vec3& at, const Vec3& color = Vec3(1, 0.85f, 0.2f), float seconds = 0.0f, float pixels = 7.0f)     { Shape(5, at, Vec3(pixels, 0, 0), nullptr, color, seconds); }
		void Text(const Vec3& at, const std::string& text, const Vec3& color = Vec3(1, 1, 1), float seconds = 0.0f) {
			const float p[3] = { at.x, at.y, at.z }, c[3] = { color.x, color.y, color.z };
			if (m_T) m_T->Label(p, text.c_str(), c, seconds);
		}

	private:
		void Shape(int shape, const Vec3& a, const Vec3& b, const Vec3* rotation, const Vec3& color, float seconds) {
			const float pa[3] = { a.x, a.y, a.z }, pb[3] = { b.x, b.y, b.z }, c[3] = { color.x, color.y, color.z };
			const float r[3] = { rotation ? rotation->x : 0.0f, rotation ? rotation->y : 0.0f, rotation ? rotation->z : 0.0f };
			if (m_T) m_T->Draw(shape, pa, pb, r, c, seconds);
		}
		const GameplayService* m_T;
	};

	// light.SetIntensity(2.0f), LightOf(lamp).SetColor(Vec3(1, 0.5f, 0.2f))...
	class LightAPI {
	public:
		enum class Type { Directional = 0, Point = 1, Spot = 2 };

		LightAPI(const LightService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		Type GetType() const                { return static_cast<Type>(m_T ? m_T->GetType(m_E) : 1); }
		Vec3 GetColor() const               { float c[3] = { 1, 1, 1 }; if (m_T) m_T->GetColor(m_E, c); return Vec3(c[0], c[1], c[2]); }
		void SetColor(const Vec3& c)        { const float v[3] = { c.x, c.y, c.z }; if (m_T) m_T->SetColor(m_E, v); }
		float GetIntensity() const          { return m_T ? m_T->GetIntensity(m_E) : 0.0f; }
		void SetIntensity(float v)          { if (m_T) m_T->SetIntensity(m_E, v); }
		float GetRange() const              { return m_T ? m_T->GetRange(m_E) : 0.0f; }
		void SetRange(float v)              { if (m_T) m_T->SetRange(m_E, v); }
		Vec2 GetCone() const                { float c[2] = { 0, 0 }; if (m_T) m_T->GetCone(m_E, c); return Vec2(c[0], c[1]); }   // inner, outer (degrees)
		void SetCone(float inner, float outer) { if (m_T) m_T->SetCone(m_E, inner, outer); }
		bool GetCastShadows() const         { return m_T && m_T->GetCastShadows(m_E); }
		void SetCastShadows(bool cast)      { if (m_T) m_T->SetCastShadows(m_E, cast); }

	private:
		const LightService* m_T;
		void* m_E;
	};

	// camera.SetFieldOfView(50.0f), CameraOf(other).MakePrimary()...
	class CameraAPI {
	public:
		CameraAPI(const CameraService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		float GetFieldOfView() const        { return m_T ? m_T->GetFieldOfView(m_E) : 0.0f; }
		void SetFieldOfView(float degrees)  { if (m_T) m_T->SetFieldOfView(m_E, degrees); }
		Vec2 GetClip() const                { float c[2] = { 0, 0 }; if (m_T) m_T->GetClip(m_E, c); return Vec2(c[0], c[1]); }   // near, far
		void SetClip(float nearClip, float farClip) { if (m_T) m_T->SetClip(m_E, nearClip, farClip); }
		bool IsOrthographic() const         { return m_T && m_T->IsOrthographic(m_E); }
		void SetOrthographic(bool ortho)    { if (m_T) m_T->SetOrthographic(m_E, ortho); }
		float GetOrthographicSize() const   { return m_T ? m_T->GetOrthographicSize(m_E) : 0.0f; }
		void SetOrthographicSize(float s)   { if (m_T) m_T->SetOrthographicSize(m_E, s); }
		bool IsPrimary() const              { return m_T && m_T->IsPrimary(m_E); }
		void MakePrimary()                  { if (m_T) m_T->MakePrimary(m_E); }
		void SetDepthOfField(bool enabled, float focusDistance = 10.0f, float fStop = 2.8f) { if (m_T) m_T->SetDepthOfField(m_E, enabled, focusDistance, fStop); }

	private:
		const CameraService* m_T;
		void* m_E;
	};

	// text.Set("Score: " + std::to_string(score)), TextOf(label).SetColor(...)
	class TextAPI {
	public:
		TextAPI(const TextService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		std::string Get() const             { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetText(m_E, b, n); }) : std::string(); }
		void Set(const std::string& utf8)   { if (m_T) m_T->SetText(m_E, utf8.c_str()); }
		void SetColor(const Vec3& rgb, float alpha = 1.0f) { const float c[4] = { rgb.x, rgb.y, rgb.z, alpha }; if (m_T) m_T->SetColor(m_E, c); }
		Vec3 GetColor() const               { float c[4] = { 1, 1, 1, 1 }; if (m_T) m_T->GetColor(m_E, c); return Vec3(c[0], c[1], c[2]); }
		float GetSize() const               { return m_T ? m_T->GetSize(m_E) : 0.0f; }
		void SetSize(float size)            { if (m_T) m_T->SetSize(m_E, size); }

	private:
		const TextService* m_T;
		void* m_E;
	};

	class SpriteAPI {
	public:
		SpriteAPI(const SpriteService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		void SetColor(const Vec3& rgb, float alpha = 1.0f) { const float c[4] = { rgb.x, rgb.y, rgb.z, alpha }; if (m_T) m_T->SetColor(m_E, c); }
		Vec3 GetColor() const               { float c[4] = { 1, 1, 1, 1 }; if (m_T) m_T->GetColor(m_E, c); return Vec3(c[0], c[1], c[2]); }
		float GetAlpha() const              { float c[4] = { 1, 1, 1, 1 }; if (m_T) m_T->GetColor(m_E, c); return c[3]; }
		float GetTiling() const             { return m_T ? m_T->GetTiling(m_E) : 1.0f; }
		void SetTiling(float tiling)        { if (m_T) m_T->SetTiling(m_E, tiling); }

	private:
		const SpriteService* m_T;
		void* m_E;
	};

	// ragdoll.SetActive(true) when the character falls, RagdollOf(enemy).Push(hitPoint, direction * 40.0f)...
	class DestructibleAPI {
	public:
		DestructibleAPI(const DestructionService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		bool IsBroken() const               { return m_T && m_T->IsBroken(m_E); }
		// Share of its pieces still in place: 1 whole, 0 nothing left standing
		float GetHolding() const            { return m_T ? m_T->Holding(m_E) : 0.0f; }
		// A hit (N s) at a point of the world: a bullet is 5 to 20, a hammer 60, a car hundreds
		bool Hit(const Vec3& point, const Vec3& impulse) {
			const float p[3] = { point.x, point.y, point.z }, i[3] = { impulse.x, impulse.y, impulse.z };
			return m_T && m_T->Hit(m_E, p, i);
		}
		bool Shatter()                      { return m_T && m_T->Shatter(m_E); }
		// Pushes every body around a point and breaks what can break. Returns how many it moved
		int Explode(const Vec3& center, float radius, float force, float upwards = 0.3f) {
			const float c[3] = { center.x, center.y, center.z };
			return m_T ? m_T->Explode(c, radius, force, upwards) : 0;
		}

	private:
		const DestructionService* m_T;
		void* m_E;
	};

	// if (water.IsUnder(position)) ..., water.Splash(point, 1.0f), WaterOf(river).SetSpeed(4.0f)
	class WaterAPI {
	public:
		struct Place {
			void* Entity = nullptr;
			Vec3 Surface, Normal, Velocity;   // straight over or under the point; m/s of the water
			float Under = 0.0f;               // metres from the point up to the surface: negative over it
			float Depth = 0.0f;
			explicit operator bool() const { return Entity != nullptr; }
		};
		WaterAPI(const WaterService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		// ---- The water of the scene ----
		// The one a point is in or over. False when there is none
		Place At(const Vec3& point) const {
			Place out;
			WaterService::Place p{};
			const float at[3] = { point.x, point.y, point.z };
			if (!m_T || !m_T->Find(at, &p)) return out;
			out.Entity = p.Entity;
			out.Surface = { p.Surface[0], p.Surface[1], p.Surface[2] };
			out.Normal = { p.Normal[0], p.Normal[1], p.Normal[2] };
			out.Velocity = { p.Velocity[0], p.Velocity[1], p.Velocity[2] };
			out.Under = p.Under;
			out.Depth = p.Depth;
			return out;
		}
		bool IsUnder(const Vec3& point) const { const Place p = At(point); return p && p.Under > 0.0f; }
		// ---- A character in it (of this entity) ----
		// 0 out of it, 1 all of it under
		float InWater() const { return m_T && m_T->CharacterInWater ? m_T->CharacterInWater(m_E, nullptr) : 0.0f; }
		bool IsSwimming() const { bool swims = false; if (m_T && m_T->CharacterInWater) m_T->CharacterInWater(m_E, &swims); return swims; }
		// Up or down, m/s, every frame, along with character.Move. When it is not asked for it floats up
		void Swim(float up) const { if (m_T && m_T->CharacterSwim) m_T->CharacterSwim(m_E, up); }
		// Raises it round a point, metres (negative: sinks it), and leaves foam (0..1)
		bool Splash(const Vec3& point, float radius = 0.5f, float height = 0.15f, float foam = 0.6f) {
			const float at[3] = { point.x, point.y, point.z };
			return m_T && m_T->Splash(at, radius, height, foam);
		}

		// ---- The Water component of an entity ----
		bool Exists() const              { return m_T && m_T->Has(m_E); }
		void SetSpeed(float speed)       { Set(WaterService::Speed, speed); }        // m/s: a river, or a jet as it comes out
		float GetSpeed() const           { return Get(WaterService::Speed); }
		void SetWaves(float metres)      { Set(WaterService::Waves, metres); }
		float GetWaves() const           { return Get(WaterService::Waves); }
		void SetWaveLength(float metres) { Set(WaterService::WaveLength, metres); }
		void SetWind(float degrees)      { Set(WaterService::Wind, degrees); }
		void SetClarity(float metres)    { Set(WaterService::Clarity, metres); }
		void SetTurbulence(float amount) { Set(WaterService::Turbulence, amount); }
		void SetRadius(float metres)     { Set(WaterService::Radius, metres); }      // of a jet; how thick a spill is
		// The tap of a jet or of a spill. What already came out goes on
		void SetFlowing(bool open)       { Set(WaterService::Flowing, open ? 1.0f : 0.0f); }
		bool IsFlowing() const           { return Get(WaterService::Flowing) > 0.5f; }
		void SetSound(float volume)      { Set(WaterService::Sound, volume); }      // 0 silent, 1 as it is
		void SetDensity(float density)   { Set(WaterService::Density, density); }
		void SetColor(const Vec3& color) { const float c[3] = { color.x, color.y, color.z }; if (m_T) m_T->SetColor(m_E, c); }

	private:
		void Set(int which, float value) { if (m_T) m_T->SetValue(m_E, which, value); }
		float Get(int which) const       { return m_T ? m_T->GetValue(m_E, which) : 0.0f; }
		const WaterService* m_T;
		void* m_E;
	};

	// How the image is drawn: style.Set("Amount", 0.7f), style.Enable("Shaders/Hurt.lushader"), style.SetLighting("Shaders/Night.lushader").
	// A shader is its path in the assets, or its file name without extension once it is in the Render Style
	class StyleAPI {
	public:
		StyleAPI(const StyleService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                { return m_T && m_T->Has(m_E); }
		void SetEnabled(bool on)           { if (m_T) m_T->SetEnabled(m_E, on); }                    // all of it
		bool SetLighting(const char* path) { return m_T && m_T->SetLighting(m_E, path); }            // "" the light of the engine
		// An effect over the image. The path of one that is not in it adds it at the end
		bool Enable(const char* shader, bool on = true) { return m_T && m_T->Enable(m_E, shader, on); }
		bool Disable(const char* shader)                { return Enable(shader, false); }
		bool IsEnabled(const char* shader) const        { return m_T && m_T->IsEnabled(m_E, shader); }

		// A value of its shaders, by the name of its uniform: of every one that has it, or only of `shader`
		bool Set(const char* name, float value, const char* shader = "")       { return Put(shader, name, value, value, value, value); }
		bool Set(const char* name, const Vec3& value, const char* shader = "") { return Put(shader, name, value.x, value.y, value.z, 1.0f); }
		float Get(const char* name, const char* shader = "") const             { float v[4] = {}; if (m_T) m_T->GetValue(m_E, shader, name, v); return v[0]; }
		Vec3 GetVector(const char* name, const char* shader = "") const        { float v[4] = {}; if (m_T) m_T->GetValue(m_E, shader, name, v); return { v[0], v[1], v[2] }; }
		bool SetImage(const char* name, const char* path, const char* shader = "") { return m_T && m_T->SetImage(m_E, shader, name, path); }

	private:
		bool Put(const char* shader, const char* name, float x, float y, float z, float w) { const float v[4] = { x, y, z, w }; return m_T && m_T->SetValue(m_E, shader, name, v); }
		const StyleService* m_T;
		void* m_E;
	};

	// softBody.Push(hitPoint, direction * 30.0f), softBody.SetInflation(1.4f)...
	class SoftBodyAPI {
	public:
		enum class Where { Nothing = 0, Bottom, Top, Around };
		SoftBodyAPI(const SoftBodyService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		// An impulse (N s) at a point of the world, shared by what is within `radius`
		bool Push(const Vec3& point, const Vec3& impulse, float radius = 0.1f) {
			const float p[3] = { point.x, point.y, point.z }, i[3] = { impulse.x, impulse.y, impulse.z };
			return m_T && m_T->Push(m_E, p, i, radius);
		}
		// Works on one that has just been instantiated
		bool SetVelocity(const Vec3& velocity) { const float v[3] = { velocity.x, velocity.y, velocity.z }; return m_T && m_T->SetVelocity(m_E, v, nullptr); }
		Vec3 GetVelocity() const            { float v[3] = { 0.0f, 0.0f, 0.0f }; if (m_T) m_T->GetVelocity(m_E, v); return { v[0], v[1], v[2] }; }
		// Times its volume at rest: it swells and lifts what is on it, or goes flat
		void SetInflation(float times)      { Set(SoftBodyService::Inflation, times); }
		float GetInflation() const          { return Get(SoftBodyService::Inflation); }
		void SetStiffness(float kPa)        { Set(SoftBodyService::Stiffness, kPa); }
		float GetStiffness() const          { return Get(SoftBodyService::Stiffness); }
		void SetDamping(float damping)      { Set(SoftBodyService::Damping, damping); }
		void SetFriction(float friction)    { Set(SoftBodyService::Friction, friction); }
		void SetGravityScale(float scale)   { Set(SoftBodyService::GravityScale, scale); }
		float GetMass() const               { return Get(SoftBodyService::Mass); }
		// What it takes up now, times the one at rest: less than 1 while something squeezes it
		float GetVolume() const             { return Get(SoftBodyService::Volume); }
		// To an entity (and one of its bones), as they are now; null: to its own place
		void Attach(Where where, void* to = nullptr, const char* bone = nullptr) { if (m_T) m_T->Attach(m_E, static_cast<int>(where), to, bone); }
		void Release()                      { Attach(Where::Nothing); }

	private:
		void Set(int which, float value)    { if (m_T) m_T->SetValue(m_E, which, value); }
		float Get(int which) const          { return m_T ? m_T->GetValue(m_E, which) : 0.0f; }
		const SoftBodyService* m_T;
		void* m_E;
	};

	// cable.Cut(0.5f), cable.TieEnd(crate), cable.SetLength(cable.GetLength() - 0.5f * dt)...
	class CableAPI {
	public:
		CableAPI(const CableService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		// Its beginning and its end to an entity, at a point in the space of that one; null: to its own entity
		void TieStart(void* to, const Vec3& point = {}) { const float p[3] = { point.x, point.y, point.z }; if (m_T) m_T->Tie(m_E, false, to, p); }
		void TieEnd(void* to, const Vec3& point = {})   { const float p[3] = { point.x, point.y, point.z }; if (m_T) m_T->Tie(m_E, true, to, p); }
		// Nothing holds its end any more
		void LetGo()                        { if (m_T) m_T->SetLoose(m_E, true); }
		// In two, at a part of its length (0 to 1): each hangs from its end, and what it held falls
		void Cut(float at = 0.5f)           { if (m_T) m_T->Cut(m_E, at); }
		bool IsCut() const                  { return m_T && m_T->IsCut(m_E); }
		// Where it is, at a part of its length
		Vec3 PointAt(float at) const        { float p[3] = { 0.0f, 0.0f, 0.0f }; if (m_T) m_T->Point(m_E, at, p); return { p[0], p[1], p[2] }; }
		// Winds it in or lets it out: a crane, a grappling hook
		void SetLength(float metres)        { if (m_T) m_T->SetLength(m_E, metres); }
		float GetLength() const             { return m_T ? m_T->GetLength(m_E) : 0.0f; }
		// Speed (m/s) for the rope near a point of the world
		void Push(const Vec3& point, const Vec3& speed, float radius = 0.3f) {
			const float p[3] = { point.x, point.y, point.z }, v[3] = { speed.x, speed.y, speed.z };
			if (m_T) m_T->Push(m_E, p, v, radius);
		}

	private:
		const CableService* m_T;
		void* m_E;
	};

	// fire.Start() lights the fire (or sets off the explosion) of this entity and of what hangs from it, fire.Stop()...
	class FireAPI {
	public:
		FireAPI(const FireService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		// From the beginning, with its particles: also for an explosion that already went off
		void Start()                        { if (m_T) m_T->Start(m_E); }
		// Nothing feeds it any more; what burns goes on until it is spent
		void Stop()                         { if (m_T) m_T->Stop(m_E); }
		// The gas of its domain is gone at once
		void Clear()                        { if (m_T) m_T->Clear(m_E); }
		bool IsFeeding() const              { return m_T && m_T->IsFeeding(m_E); }

		// ---- Its domain ----
		void SetBrightness(float value)     { Set(FireService::Brightness, value); }
		void SetLight(float value)          { Set(FireService::Light, value); }
		void SetSmokeDensity(float value)   { Set(FireService::SmokeDensity, value); }
		// Times the real one: 0.2 for slow motion
		void SetSpeed(float times)          { Set(FireService::Speed, times); }
		void SetWind(const Vec3& speed)     { Put(FireService::Wind, speed); }
		void SetTint(const Vec3& color)     { Put(FireService::Tint, color); }
		void SetSmokeColor(const Vec3& color) { Put(FireService::SmokeColor, color); }

		// ---- The source of this entity ----
		void SetFuel(float value)           { Set(FireService::Fuel, value); }
		float GetFuel() const               { return Get(FireService::Fuel); }
		void SetSmoke(float value)          { Set(FireService::Smoke, value); }
		void SetFlow(float value)           { Set(FireService::Flow, value); }
		// N s that it pushes bodies with each time it starts
		void SetForce(float value)          { Set(FireService::Force, value); }
		// How loud its fire, or its bang, is: 0 silent, 1 as it is
		void SetSound(float volume)         { Set(FireService::Sound, volume); }
		void SetVelocity(const Vec3& speed) { Put(FireService::Velocity, speed); }

	private:
		void Set(int which, float value)    { if (m_T) m_T->SetValue(m_E, which, value); }
		float Get(int which) const          { return m_T ? m_T->GetValue(m_E, which) : 0.0f; }
		void Put(int which, const Vec3& v)  { const float a[3] = { v.x, v.y, v.z }; if (m_T) m_T->SetVector(m_E, which, a); }
		const FireService* m_T;
		void* m_E;
	};

	class TerrainAPI {
	public:
		TerrainAPI(const TerrainService* table = nullptr) : m_T(table) {}

		// The height of the ground at a point (its Y in the world); `none` where there is no terrain
		float HeightAt(const Vec3& point, float none = 0.0f) const { Vec3 surface, normal; return At(point, surface, normal) ? surface.y : none; }
		// Its surface under or over a point, where it faces, and which terrain it is
		bool At(const Vec3& point, Vec3& surface, Vec3& normal, void** entity = nullptr) const {
			const float p[3] = { point.x, point.y, point.z };
			float s[3] = {}, n[3] = { 0.0f, 1.0f, 0.0f };
			const bool any = m_T && m_T->At(p, s, n, entity);
			surface = Vec3(s[0], s[1], s[2]);
			normal = Vec3(n[0], n[1], n[2]);
			return any;
		}
		// While the game runs. In a multiplayer game the server does it, on a terrain with a Network Object, and everybody
		// sees it. False: there is no terrain there, or another machine decides
		// A hole with its rim; a negative depth, a mound
		bool Dig(const Vec3& point, float radius, float depth) { const float p[3] = { point.x, point.y, point.z }; return m_T && m_T->Dig(p, radius, depth); }
		bool Smooth(const Vec3& point, float radius, float strength = 0.5f) { const float p[3] = { point.x, point.y, point.z }; return m_T && m_T->Smooth(p, radius, strength); }
		// Flat, at the height of the point
		bool Level(const Vec3& point, float radius) { const float p[3] = { point.x, point.y, point.z }; return m_T && m_T->Level(p, radius); }

	private:
		const TerrainService* m_T;
	};

	class LooseGroundAPI {
	public:
		LooseGroundAPI(const LooseGroundService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		// Metres of snow or sand under (or over) a point; 0: there is none
		float ThickAt(const Vec3& point) const { Vec3 surface; float thick = 0.0f, firm; return At(point, surface, thick, firm) ? thick : 0.0f; }
		// Its surface, its thickness, and the height at which it holds a person
		bool At(const Vec3& point, Vec3& surface, float& thick, float& firm) const {
			const float p[3] = { point.x, point.y, point.z };
			float s[3] = {};
			thick = firm = 0.0f;
			const bool any = m_T && m_T->At(p, s, &thick, &firm);
			surface = Vec3(s[0], s[1], s[2]);
			return any;
		}
		// A hole with its rim. Returns the cubic metres that came out
		float Dig(const Vec3& point, float radius, float depth) { const float p[3] = { point.x, point.y, point.z }; return m_T ? m_T->Dig(p, radius, depth) : 0.0f; }
		// Adds cubic metres (negative: takes them away), that slide until they stand
		bool Pour(const Vec3& point, float radius, float volume) { const float p[3] = { point.x, point.y, point.z }; return m_T && m_T->Pour(p, radius, volume); }
		// Of this entity: centimetres that fall on it each minute; negative, it melts
		void SetFalls(float centimetres) { if (m_T) m_T->SetFalls(m_E, centimetres); }

	private:
		const LooseGroundService* m_T;
		void* m_E;
	};

	// How a mark is left. What is not said: turned at random, forever, on whatever is still
	struct DecalMark {
		void* On = nullptr;            // what was hit, if it moves: the mark goes with it, and nothing else gets it
		float Length = 0.0f, Depth = 0.0f;   // metres; 0: as long as wide, and as deep as half of that
		float Turn = -1000.0f;         // degrees around the normal; not said: any
		float Life = 0.0f;             // seconds; 0: until there are more than 1024 marks
		float FadeOut = 1.0f;          // the last of those seconds
		Vec3 Color{ 1.0f, 1.0f, 1.0f };
		float Opacity = 1.0f;
		int Order = 0;                 // the higher ones over the others
	};

	class DecalsAPI {
	public:
		DecalsAPI(const DecalService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		// decals.Spawn("Materials/Decals/BulletHole.lumat", hit.Point, hit.Normal, 0.14f). Returns a number for Remove (0: no such material)
		uint32_t Spawn(const std::string& material, const Vec3& point, const Vec3& normal, float width, const DecalMark& how = {}) {
			if (!m_T) return 0;
			static uint32_t s_Seed = 1;
			s_Seed = s_Seed * 1664525u + 1013904223u;
			DecalService::Mark m{ material.c_str(), { point.x, point.y, point.z }, { normal.x, normal.y, normal.z },
				{ width, how.Depth > 0.0f ? how.Depth : width * 0.5f, how.Length > 0.0f ? how.Length : width }, { how.Color.x, how.Color.y, how.Color.z, how.Opacity },
				how.Turn > -999.0f ? how.Turn * 0.01745329f : static_cast<float>(s_Seed >> 8) * 3.745e-7f, how.Life, how.FadeOut, how.Order, how.On };
			return m_T->Spawn(&m);
		}
		void Remove(uint32_t mark)                       { if (m_T) m_T->Remove(mark); }
		void Clear()                                     { if (m_T) m_T->Clear(); }
		// Loads a material before the first mark that needs it (in Start)
		bool Prepare(const std::string& material)        { return m_T && m_T->Prepare(material.c_str()); }

		// The Decal component of this entity
		bool Exists() const                              { return m_T && m_T->Has(m_E); }
		void SetMaterial(const std::string& path)        { if (m_T) m_T->SetMaterial(m_E, path.c_str()); }
		void SetColor(const Vec3& color)                 { float c[4]; if (Tint(c)) { c[0] = color.x; c[1] = color.y; c[2] = color.z; m_T->SetTint(m_E, c); } }
		void SetOpacity(float opacity)                   { float c[4]; if (Tint(c)) { c[3] = opacity; m_T->SetTint(m_E, c); } }
		float GetOpacity() const                         { float c[4]; return Tint(c) ? c[3] : 0.0f; }

	private:
		bool Tint(float* c) const { if (!Exists()) return false; m_T->GetTint(m_E, c); return true; }
		const DecalService* m_T;
		void* m_E;
	};

	// postZone.SetWeight(hurt), postZone.Set("Saturation", 0.2f)
	class PostZoneAPI {
	public:
		PostZoneAPI(const PostZoneService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const             { return m_T && m_T->Has(m_E); }
		void SetEnabled(bool enabled)   { if (m_T) m_T->SetEnabled(m_E, enabled); }
		bool IsEnabled() const          { return m_T && m_T->IsEnabled(m_E); }
		void SetWeight(float weight)    { if (m_T) m_T->SetWeight(m_E, weight); }   // how much of it the image takes, 0 to 1
		float GetWeight() const         { return m_T ? m_T->GetWeight(m_E) : 0.0f; }
		// By the name in the project settings: Exposure, Saturation, BloomIntensity, EnableVignette (0 or 1)...
		bool Set(const char* setting, float value)       { return Put(setting, value, value, value); }
		bool Set(const char* setting, const Vec3& color) { return Put(setting, color.x, color.y, color.z); }
		bool Clear(const char* setting)                  { return m_T && m_T->Clear(m_E, setting); }

	private:
		bool Put(const char* setting, float x, float y, float z) { const float v[3] = { x, y, z }; return m_T && m_T->SetValue(m_E, setting, v); }
		const PostZoneService* m_T;
		void* m_E;
	};

	class ForcesAPI {
	public:
		ForcesAPI(const ForceService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		void SetEnabled(bool enabled)       { if (m_T) m_T->SetEnabled(m_E, enabled); }
		bool IsEnabled() const              { return m_T && m_T->IsEnabled(m_E); }
		// m/s of the air, or m/s2 of a push or a magnet
		void SetStrength(float value)       { Set(ForceService::Strength, value); }
		float GetStrength() const           { return m_T ? m_T->GetValue(m_E, ForceService::Strength) : 0.0f; }
		void SetFalloff(float value)        { Set(ForceService::Falloff, value); }
		void SetGusts(float share)          { Set(ForceService::Gusts, share); }
		void SetDetailSize(float metres)    { Set(ForceService::DetailSize, metres); }
		void SetPull(float speed)           { Set(ForceService::Pull, speed); }     // of a vortex
		void SetLift(float speed)           { Set(ForceService::Lift, speed); }
		void SetGrip(float times)           { Set(ForceService::Grip, times); }

		// ---- All the fields of the scene, at a point: for what moves itself (characters, bullets) ----
		Vec3 AirAt(const Vec3& point) const { Vec3 air, push; At(point, air, push); return air; }     // m/s
		Vec3 PushAt(const Vec3& point) const { Vec3 air, push; At(point, air, push); return push; }   // m/s2
		bool At(const Vec3& point, Vec3& air, Vec3& push) const {
			const float p[3] = { point.x, point.y, point.z };
			float a[3] = {}, f[3] = {};
			const bool any = m_T && m_T->At(p, a, f);
			air = Vec3(a[0], a[1], a[2]);
			push = Vec3(f[0], f[1], f[2]);
			return any;
		}

	private:
		void Set(int which, float value)    { if (m_T) m_T->SetValue(m_E, which, value); }
		const ForceService* m_T;
		void* m_E;
	};

	class RagdollAPI {
	public:
		RagdollAPI(const RagdollService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const                 { return m_T && m_T->Has(m_E); }
		bool IsActive() const               { return m_T && m_T->IsActive(m_E); }
		void SetActive(bool active)         { if (m_T) m_T->SetActive(m_E, active); }
		// An impulse (N s) on the limb nearest to a point of the world. Right after SetActive(true) it waits for the bodies
		bool Push(const Vec3& point, const Vec3& impulse) {
			const float p[3] = { point.x, point.y, point.z }, i[3] = { impulse.x, impulse.y, impulse.z };
			return m_T && m_T->Push(m_E, p, i);
		}
		// Where the hips are (move the entity there before SetActive(false), so it gets up where it fell)
		Vec3 GetRootPosition() const        { float v[3] = { 0, 0, 0 }; if (m_T) m_T->GetRootPosition(m_E, v); return Vec3(v[0], v[1], v[2]); }

	private:
		const RagdollService* m_T;
		void* m_E;
	};

	// animator.SetFloat("speed", v), animator.SetTrigger("jump"), animator.GetState() == "Run"...
	class AnimatorAPI {
	public:
		AnimatorAPI(const AnimatorService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const { return m_T && m_T->Has(m_E); }
		// Parameters of the animation graph (the transitions test them)
		void SetFloat(const char* name, float value) { if (m_T) m_T->SetParameter(m_E, name, value); }
		void SetInt(const char* name, int value)     { if (m_T) m_T->SetParameter(m_E, name, float(value)); }
		void SetBool(const char* name, bool value)   { if (m_T) m_T->SetParameter(m_E, name, value ? 1.0f : 0.0f); }
		void SetTrigger(const char* name)            { if (m_T) m_T->SetParameter(m_E, name, 1.0f); }   // stays set until a transition uses it
		void ResetTrigger(const char* name)          { if (m_T) m_T->SetParameter(m_E, name, 0.0f); }
		float GetFloat(const char* name) const       { return m_T ? m_T->GetParameter(m_E, name) : 0.0f; }
		int GetInt(const char* name) const           { return int(GetFloat(name)); }
		bool GetBool(const char* name) const         { return GetFloat(name) != 0.0f; }
		// The current state of a layer, and whether it is blending into it
		std::string GetState(int layer = 0) const {
			return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetState(m_E, layer, b, n); }) : std::string();
		}
		bool InTransition(int layer = 0) const       { return m_T && m_T->InTransition(m_E, layer); }
		float GetStateTime(int layer = 0) const      { return m_T ? m_T->GetStateTime(m_E, layer) : 0.0f; }
		// A notify of the playing state fired this frame (footsteps, hit frames...), a state's enter /
		// exit event, or "MontageBlendingOut" / "MontageEnded"
		bool HasEvent(const char* name) const        { return m_T && m_T->HasEvent(m_E, name); }
		// The current state of a state machine by its name ("Locomotion")
		std::string GetState(const char* machine) const {
			return Has(&AnimatorService::GetMachineState) ? ServiceText::Read([&](char* b, int n) { return m_T->GetMachineState(m_E, machine, b, n); }) : std::string();
		}
		void SetVector(const char* name, float x, float y, float z) { const float v[3] = { x, y, z }; if (Has(&AnimatorService::SetVector)) m_T->SetVector(m_E, name, v); }
		// A clip over the graph's Slot node (e.g. an attack on "UpperBody"); it blends out at its end
		bool PlayMontage(const char* clip, const char* slot = "DefaultSlot", float rate = 1.0f, float blendIn = 0.2f, float blendOut = 0.2f,
			float start = 0.0f, bool loop = false) {
			return Has(&AnimatorService::PlayMontage) && m_T->PlayMontage(m_E, clip, slot, rate, blendIn, blendOut, start, loop);
		}
		void StopMontage(const char* slot = "", float blendOut = -1.0f) { if (Has(&AnimatorService::StopMontage)) m_T->StopMontage(m_E, slot, blendOut); }
		bool IsMontagePlaying(const char* slot = "") const { return Has(&AnimatorService::IsMontagePlaying) && m_T->IsMontagePlaying(m_E, slot); }
		// A curve of the playing clips (an action's custom property)
		float GetCurve(const char* name) const { return Has(&AnimatorService::GetCurve) ? m_T->GetCurve(m_E, name) : 0.0f; }
		// The root motion of this frame (world), when the Animator extracts it
		bool GetRootMotion(float& x, float& y, float& z, float& yaw) const {
			float v[3] = { 0, 0, 0 };
			if (!Has(&AnimatorService::GetRootMotion) || !m_T->GetRootMotion(m_E, v, &yaw)) return false;
			x = v[0]; y = v[1]; z = v[2];
			return true;
		}
		// Where a bone (or any node of the model) is in the world, with the last pose: attach
		// props, aim from the hand, place effects ("mixamorig:RightHand")
		Vec3 GetBonePosition(const char* bone) const {
			float m[16];
			if (!GetBoneMatrix(bone, m)) return Vec3(0, 0, 0);
			return Vec3(m[12], m[13], m[14]);
		}
		bool GetBoneMatrix(const char* bone, float* out16) const {
			return Has(&AnimatorService::GetBoneMatrix) && out16 && m_T->GetBoneMatrix(m_E, bone ? bone : "", out16);
		}
		// A montage cut in sections: "Start@0; Loop@0.8>Loop; End@2.1>" (name@seconds; after a
		// section comes the next in time, ">Name" jumps, ">" ends the montage). Then JumpToSection("End")
		// when the loop should stop, or SetNextSection("Loop", "End") to leave it at the end of a loop
		bool PlayMontageSections(const char* clip, const char* sections, const char* startSection = "", const char* slot = "DefaultSlot",
			float rate = 1.0f, float blendIn = 0.2f, float blendOut = 0.2f) {
			return Has(&AnimatorService::PlayMontageSections) && m_T->PlayMontageSections(m_E, clip, sections, startSection, slot, rate, blendIn, blendOut);
		}
		bool JumpToSection(const char* section, const char* slot = "") { return Has(&AnimatorService::JumpToSection) && m_T->JumpToSection(m_E, section, slot); }
		bool SetNextSection(const char* section, const char* next, const char* slot = "") {
			return Has(&AnimatorService::SetNextSection) && m_T->SetNextSection(m_E, section, next, slot);
		}
		std::string GetSection(const char* slot = "") const {
			return Has(&AnimatorService::GetSection) ? ServiceText::Read([&](char* b, int n) { return m_T->GetSection(m_E, slot, b, n); }) : std::string();
		}
		// Stops drawing a bone and all that hangs from it (a head that is gone, a lost arm): the skin
		// closes on the joint. It still moves, and GetBonePosition still says where it would be
		bool HideBone(const char* bone, bool hide = true) { return Has(&AnimatorService::HideBone) && m_T->HideBone(m_E, bone, hide); }
		void ShowAllBones() { if (Has(&AnimatorService::ShowAllBones)) m_T->ShowAllBones(m_E); }
		// `what` goes with a bone of this one from now on, in the pose of each frame (a Bone Attachment component): in
		// the bone's space, or, without them, from where it is now. Release: it stays where it is
		bool Attach(void* what, const char* bone, const Vec3& offset, const Vec3& rotation = Vec3(0, 0, 0)) {
			const float o[3] = { offset.x, offset.y, offset.z }, r[3] = { rotation.x, rotation.y, rotation.z };
			return Has(&AnimatorService::Attach) && m_T->Attach(what, m_E, bone, o, r);
		}
		bool Attach(void* what, const char* bone) { return Has(&AnimatorService::Attach) && m_T->Attach(what, m_E, bone, nullptr, nullptr); }
		void Release(void* what) { if (Has(&AnimatorService::Release)) m_T->Release(what); }
		// Of all it plays. 1: as it was made
		void SetSpeed(float speed) { if (Has(&AnimatorService::SetSpeed)) m_T->SetSpeed(m_E, speed); }
		float GetSpeed() const { return Has(&AnimatorService::GetSpeed) ? m_T->GetSpeed(m_E) : 1.0f; }

	private:
		// Fields added after the first version: older engines have a smaller table
		template<typename F> bool Has(F AnimatorService::* field) const {
			return m_T && reinterpret_cast<const char*>(&(m_T->*field)) + sizeof(F) <= reinterpret_cast<const char*>(m_T) + m_T->Size && m_T->*field;
		}
		const AnimatorService* m_T;
		void* m_E;
	};

	// rig.SetProperty("ik_fk", 1.0f), rig.GetBonePosition("hand.L")...
	class RigAPI {
	public:
		RigAPI(const RigService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const { return m_T && m_T->Has(m_E); }
		// Custom properties of the rig (of a bone when bone is given), read by its drivers
		void SetProperty(const char* name, float value, const char* bone = "") { if (m_T) m_T->SetProperty(m_E, name, bone ? bone : "", value); }
		float GetProperty(const char* name, const char* bone = "") const   { return m_T ? m_T->GetProperty(m_E, name, bone ? bone : "") : 0.0f; }
		void SetFrameRate(float fps)    { if (m_T) m_T->SetFrameRate(m_E, fps); }
		void SetEnabled(bool enabled)   { if (m_T) m_T->SetEnabled(m_E, enabled); }
		// Where a bone is in the world (its head), with the pose of the last frame
		Vec3 GetBonePosition(const char* bone) const {
			float m[16];
			if (!GetBoneMatrix(bone, m)) return Vec3(0, 0, 0);
			return Vec3(m[12], m[13], m[14]);
		}
		// Its world matrix (column major, the Y axis points to the tail)
		bool GetBoneMatrix(const char* bone, float* out16) const { return m_T && out16 && m_T->GetBoneMatrix(m_E, bone ? bone : "", out16); }

	private:
		const RigService* m_T;
		void* m_E;
	};

	// gamepad.IsDown(Gamepad::A), gamepad.LeftX()... in Update
	class GamepadAPI {
	public:
		enum Button { A = 0, B, X, Y, LeftBumper, RightBumper, Back, Start, Guide, LeftStick, RightStick, Up, Right, Down, Left };

		GamepadAPI(const GamepadService* table = nullptr) : m_T(table) {}

		bool IsConnected(int pad = -1) const         { return m_T && m_T->IsConnected(pad); }
		bool IsDown(Button button, int pad = -1) const { return m_T && m_T->IsDown(button, pad); }
		// Sticks: -1..1, right and up are positive. Triggers: 0..1
		float LeftX(int pad = -1) const         { return Axis(0, pad); }
		float LeftY(int pad = -1) const         { return Axis(1, pad); }
		float RightX(int pad = -1) const        { return Axis(2, pad); }
		float RightY(int pad = -1) const        { return Axis(3, pad); }
		float LeftTrigger(int pad = -1) const   { return Axis(4, pad); }
		float RightTrigger(int pad = -1) const  { return Axis(5, pad); }

	private:
		float Axis(int axis, int pad) const { return m_T ? m_T->GetAxis(axis, pad) : 0.0f; }
		const GamepadService* m_T;
	};

	// shapes.Set("Smile", 1.0f), shapes.Get("Blink")...
	class ShapeKeysAPI {
	public:
		ShapeKeysAPI(const ShapeKeyService* table = nullptr, void* entity = nullptr) : m_T(table), m_E(entity) {}

		bool Exists() const { return m_T && m_T->Has(m_E); }
		// The value of a key (kept in its slider range when mixed). A driver or an animated key
		// overwrites it every frame, as in Blender
		bool Set(const char* key, float value) { return m_T && key && m_T->Set(m_E, key, value); }
		float Get(const char* key) const        { return m_T && key ? m_T->Get(m_E, key) : 0.0f; }
		void SetMute(const char* key, bool mute) { if (m_T && key) m_T->SetMute(m_E, key, mute); }
		int Count() const                       { return m_T ? m_T->Count(m_E) : 0; }
		// Name of key `index` (0 .. Count()-1) into out; its length
		int GetName(int index, char* out, int outSize) const { return m_T ? m_T->GetName(m_E, index, out, outSize) : 0; }

	private:
		const ShapeKeyService* m_T;
		void* m_E;
	};

	// world.SetFogDensity(0.05f), world.SetSkyStrength(0.2f)...
	class WorldAPI {
	public:
		struct Fog {
			bool Enabled = false;
			Vec3 Color = Vec3(0.85f, 0.88f, 0.92f);
			float Density = 0.02f, Anisotropy = 0.4f;
			Vec3 Absorption = Vec3(0, 0, 0), Emission = Vec3(1, 1, 1);
			float EmissionStrength = 0.0f, Height = 0.0f, Falloff = 0.15f, Distance = 300.0f;
		};

		WorldAPI(const WorldService* table = nullptr) : m_T(table) {}

		Fog GetFog() const {
			Fog f;
			if (!m_T) return f;
			FogValues v{};
			m_T->GetFog(&v);
			f.Enabled = v.Enabled != 0;
			f.Color = Vec3(v.Color[0], v.Color[1], v.Color[2]);
			f.Density = v.Density; f.Anisotropy = v.Anisotropy;
			f.Absorption = Vec3(v.Absorption[0], v.Absorption[1], v.Absorption[2]);
			f.Emission = Vec3(v.Emission[0], v.Emission[1], v.Emission[2]);
			f.EmissionStrength = v.EmissionStrength; f.Height = v.Height; f.Falloff = v.Falloff; f.Distance = v.Distance;
			return f;
		}
		void SetFog(const Fog& f) {
			if (!m_T) return;
			const FogValues v = { f.Enabled ? 1 : 0, { f.Color.x, f.Color.y, f.Color.z }, f.Density, f.Anisotropy,
				{ f.Absorption.x, f.Absorption.y, f.Absorption.z }, { f.Emission.x, f.Emission.y, f.Emission.z },
				f.EmissionStrength, f.Height, f.Falloff, f.Distance };
			m_T->SetFog(&v);
		}
		void SetFogEnabled(bool enabled)    { Fog f = GetFog(); f.Enabled = enabled; SetFog(f); }
		void SetFogDensity(float density)   { Fog f = GetFog(); f.Density = density; f.Enabled = true; SetFog(f); }
		void SetFogColor(const Vec3& color) { Fog f = GetFog(); f.Color = color; SetFog(f); }

		float GetSkyStrength() const        { return m_T ? m_T->GetSkyStrength() : 1.0f; }
		void SetSkyStrength(float s)        { if (m_T) m_T->SetSkyStrength(s); }
		float GetSkyRotation() const        { return m_T ? m_T->GetSkyRotation() : 0.0f; }
		void SetSkyRotation(float degrees)  { if (m_T) m_T->SetSkyRotation(degrees); }
		Vec3 GetSkyColor() const            { float c[3] = { 0, 0, 0 }; if (m_T) m_T->GetSkyColor(c); return Vec3(c[0], c[1], c[2]); }
		void SetSkyColor(const Vec3& c)     { const float v[3] = { c.x, c.y, c.z }; if (m_T) m_T->SetSkyColor(v); }

		// The Day Night Sky: the hour (0 to 24, the sun is highest at 12) and how many minutes a day
		// lasts (0: the hour stands still). GetSunDirection: toward the sun, y below 0 at night
		float GetTimeOfDay() const          { return m_T ? m_T->GetTimeOfDay() : 12.0f; }
		void SetTimeOfDay(float hour)       { if (m_T) m_T->SetTimeOfDay(hour); }
		float GetDayLength() const          { return m_T ? m_T->GetDayLength() : 0.0f; }
		void SetDayLength(float minutes)    { if (m_T) m_T->SetDayLength(minutes); }
		Vec3 GetSunDirection() const        { float d[3] = { 0, 1, 0 }; if (m_T) m_T->GetSunDirection(d); return Vec3(d[0], d[1], d[2]); }
		bool IsNight() const                { return GetSunDirection().y < 0.0f; }
		CloudValues GetClouds() const       { CloudValues c; if (m_T) m_T->GetClouds(&c); return c; }
		void SetClouds(const CloudValues& c) { if (m_T) m_T->SetClouds(&c); }
		CloudLook GetCloudLook() const      { CloudLook c; if (m_T) m_T->GetCloudLook(&c); return c; }
		void SetCloudLook(const CloudLook& c) { if (m_T) m_T->SetCloudLook(&c); }
		// The storm of the clouds, and one lightning that ends at a point, whatever the storm does. The thunder comes by itself,
		// as late as it is far. They need the Volumetric Clouds of the World (Vulkan)
		StormValues GetStorm() const        { StormValues s; if (m_T) m_T->GetStorm(&s); return s; }
		void SetStorm(const StormValues& s) { if (m_T) m_T->SetStorm(&s); }
		void StrikeLightning(const Vec3& at, float power = 1.0f) { const float p[3] = { at.x, at.y, at.z }; if (m_T) m_T->StrikeLightning(p, power); }

	private:
		const WorldService* m_T;
	};

	// The game's numbers, edited as a grid in the editor (Create > Data Table):
	//     DataTable weapons = data.Open("Data/Weapons.ludata");
	//     float damage = weapons["Pistol"].GetFloat("Damage");
	//     for (const DataRow& w : weapons.Rows()) shop.Add(w.Name(), w.GetInt("Price"));
	// Read where it is used, not once in Start, and a change in the editor is seen while playing.
	class DataRow {
	public:
		DataRow(const DataService* table = nullptr, int id = -1, std::string name = {}) : m_T(table), m_Table(id), m_Name(std::move(name)) {}

		const std::string& Name() const { return m_Name; }
		bool Exists() const { return m_T && m_T->Has(m_Table, m_Name.c_str(), nullptr); }
		bool Has(const std::string& column) const { return m_T && m_T->Has(m_Table, m_Name.c_str(), column.c_str()); }
		// `fallback`: when there is no such row or column (it is said in the console), or it holds text
		float GetFloat(const std::string& column, float fallback = 0.0f) const { float v[4]; return Read(column, v) >= 1 ? v[0] : fallback; }
		int GetInt(const std::string& column, int fallback = 0) const { float v[4]; return Read(column, v) >= 1 ? static_cast<int>(v[0]) : fallback; }
		bool GetBool(const std::string& column, bool fallback = false) const { float v[4]; return Read(column, v) >= 1 ? v[0] != 0.0f : fallback; }
		// Vectors, and the red, green and blue of colors
		Vec3 GetVec3(const std::string& column, const Vec3& fallback = Vec3()) const { float v[4]; return Read(column, v) >= 3 ? Vec3(v[0], v[1], v[2]) : fallback; }
		// Any cell as it is written: texts, and the paths of assets
		std::string GetText(const std::string& column) const {
			if (!m_T) return {};
			return ServiceText::Read([&](char* b, int n) { return m_T->GetText(m_Table, m_Name.c_str(), column.c_str(), b, n); });
		}

	private:
		int Read(const std::string& column, float* v) const { return m_T ? m_T->Get(m_Table, m_Name.c_str(), column.c_str(), v) : -1; }
		const DataService* m_T;
		int m_Table;
		std::string m_Name;
	};

	class DataTable {
	public:
		DataTable(const DataService* table = nullptr, int id = -1) : m_T(table), m_Table(id) {}

		explicit operator bool() const { return m_T && m_Table >= 0; }
		DataRow operator[](const std::string& row) const { return DataRow(m_T, m_Table, row); }
		int RowCount() const { return m_T ? m_T->RowCount(m_Table) : 0; }
		DataRow Row(int index) const { return DataRow(m_T, m_Table, m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetRowName(m_Table, index, b, n); }) : std::string()); }
		std::vector<DataRow> Rows() const { std::vector<DataRow> all; for (int i = 0, n = RowCount(); i < n; i++) all.push_back(Row(i)); return all; }
		std::vector<std::string> Columns() const {
			std::vector<std::string> all;
			for (int i = 0, n = m_T ? m_T->ColumnCount(m_Table) : 0; i < n; i++) all.push_back(ServiceText::Read([&](char* b, int size) { return m_T->GetColumnName(m_Table, i, b, size); }));
			return all;
		}
		// Another number after every change: for what is worked out from the table once
		uint32_t Version() const { return m_T ? m_T->GetVersion(m_Table) : 0; }

	private:
		const DataService* m_T;
		int m_Table;
	};

	class DataAPI {
	public:
		DataAPI(const DataService* table = nullptr) : m_T(table) {}
		DataTable Open(const std::string& path) const { return DataTable(m_T, m_T ? m_T->Open(path.c_str()) : -1); }

	private:
		const DataService* m_T;
	};

	// What the frames cost, as the Stats panel of the editor shows it:
	//     for (auto& s : profiler.GetSections()) debug.Log(s.Name + std::string(" ") + std::to_string(s.CpuMs));
	class ProfilerAPI {
	public:
		using Section = ProfilerSection;
		using Frame = ProfilerFrame;
		ProfilerAPI(const ProfilerService* table = nullptr) : m_T(table) {}
		std::vector<Section> GetSections() const {
			std::vector<Section> out(static_cast<size_t>(m_T ? m_T->GetSections(nullptr, 0) : 0));
			if (!out.empty()) m_T->GetSections(out.data(), static_cast<int>(out.size()));
			return out;
		}
		Frame GetFrame() const                                      { Frame f{}; if (m_T) m_T->GetFrame(&f); return f; }
		// All of it as a .csv file (section, depth, CPU ms, GPU ms). A relative path is in the save folder of the game
		bool Write(const std::string& path) const                   { return m_T && m_T->Write(path.c_str()); }

	private:
		const ProfilerService* m_T;
	};

	// settings.SetFloat("PostProcessPreferences.Exposure", 1.5f), settings.GetBool("PostProcessPreferences.EnableBloom")...
	class SettingsAPI {
	public:
		SettingsAPI(const SettingsService* table = nullptr) : m_T(table) {}

		bool Has(const std::string& path) const { float v[4]; return m_T && m_T->Get(path.c_str(), v) >= 0; }
		float GetFloat(const std::string& path, float fallback = 0.0f) const { float v[4]; return m_T && m_T->Get(path.c_str(), v) >= 1 ? v[0] : fallback; }
		int GetInt(const std::string& path, int fallback = 0) const          { return static_cast<int>(GetFloat(path, static_cast<float>(fallback))); }
		bool GetBool(const std::string& path, bool fallback = false) const   { return GetFloat(path, fallback ? 1.0f : 0.0f) != 0.0f; }
		Vec3 GetVec3(const std::string& path) const { float v[4] = { 0, 0, 0, 0 }; if (m_T) m_T->Get(path.c_str(), v); return Vec3(v[0], v[1], v[2]); }
		std::string GetText(const std::string& path) const { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetText(path.c_str(), b, n); }) : std::string(); }

		bool SetFloat(const std::string& path, float value) { return m_T && m_T->Set(path.c_str(), &value, 1); }
		bool SetInt(const std::string& path, int value)     { return SetFloat(path, static_cast<float>(value)); }
		bool SetBool(const std::string& path, bool value)   { return SetFloat(path, value ? 1.0f : 0.0f); }
		bool SetVec3(const std::string& path, const Vec3& v) { const float n[3] = { v.x, v.y, v.z }; return m_T && m_T->Set(path.c_str(), n, 3); }
		bool SetText(const std::string& path, const std::string& text) { return m_T && m_T->SetText(path.c_str(), text.c_str()); }

		// ---- Options of the player ----
		// Saved apart from the save slots; the next run of the game starts with them. Any option that can
		// be set, and "User.<anything>" for the game's own: settings.SetFloat("User.MouseSensitivity", 0.5f)
		bool Save(const std::string& path) { return m_T && m_T->Save(path.c_str()); }
		bool Save(std::initializer_list<const char*> paths) { bool all = true; for (const char* path : paths) all = Save(std::string(path)) && all; return all; }
		bool Reset(const std::string& path) { return m_T && m_T->Reset(path.c_str()); }
		// Every saved option back to what the game came with
		void ResetAll() { if (m_T) m_T->ResetAll(); }

		// ---- The window ----
		// In the editor the values are kept but no window changes: CanChangeWindow() is false
		struct Resolution { int Width, Height; };
		bool CanChangeWindow() const { return GetBool("Window.Available"); }
		bool SetFullscreen(bool on) { return SetInt("Window.Mode", on ? 1 : 0); }
		bool IsFullscreen() const { return GetText("Window.Mode") == "Fullscreen"; }
		// In a window its size (smaller if the screen has no room); in full screen the screen's mode of that size
		bool SetResolution(int width, int height) { return SetInt("Window.Width", width) && SetInt("Window.Height", height); }
		Resolution GetResolution() const { return { GetInt("Window.Width"), GetInt("Window.Height") }; }
		Resolution GetDesktopResolution() const { return { GetInt("Window.DesktopWidth"), GetInt("Window.DesktopHeight") }; }
		// What the screen can show, smallest first
		std::vector<Resolution> GetResolutions() const {
			std::vector<Resolution> all;
			const std::string text = GetText("Window.Resolutions");
			for (size_t at = 0; at < text.size();) {
				size_t end = text.find(' ', at);
				if (end == std::string::npos) end = text.size();
				const size_t cross = text.find('x', at);
				if (cross != std::string::npos && cross < end) all.push_back({ std::atoi(text.c_str() + at), std::atoi(text.c_str() + cross + 1) });
				at = end + 1;
			}
			return all;
		}
		bool SetVSync(bool on) { return SetBool("Window.VSync", on); }
		bool GetVSync() const { return GetBool("Window.VSync"); }
		// Frames per second, 0: no limit
		bool SetFrameRateLimit(int fps) { return SetInt("Window.FrameRateLimit", fps); }
		int GetFrameRateLimit() const { return GetInt("Window.FrameRateLimit"); }

		// The engine that draws the game: settings.UsePathTracer() / settings.UseRasterizer()
		bool SetRenderEngine(const std::string& engine) { return SetText("Render.Engine", engine); }   // "Rasterizer", "PathTracer"
		std::string GetRenderEngine() const { return GetText("Render.Engine"); }
		bool UsePathTracer()  { return SetRenderEngine("PathTracer"); }
		bool UseRasterizer()  { return SetRenderEngine("Rasterizer"); }
		bool IsPathTracing() const { return GetRenderEngine() == "PathTracer"; }

		// DLSS Frame Generation (compiled games, NVIDIA RTX 40 or newer): an AI frame between every two
		// rendered ones. The project has to allow it (Project Settings > Anti-Aliasing > Frame Generation)
		bool SetFrameGeneration(bool on) { return SetInt("PostProcessPreferences.FrameGeneration", on ? 1 : 2); }
		bool IsFrameGenerationAvailable() const { return GetBool("Render.FrameGenerationAvailable"); }
		bool IsFrameGenerationOn() const { return IsFrameGenerationAvailable() && GetInt("PostProcessPreferences.FrameGeneration") == 1; }
		// Frames on screen per second (rendered + generated)
		float GetPresentedFps() const { return GetFloat("Render.PresentedFps"); }

		// The build that runs: "Editor" (Play in the editor), "Development" or "Shipping" (a compiled
		// game), and its build profile and platform. Cheats and debug keys: if (!settings.IsShipping())
		std::string GetBuildConfiguration() const { return GetText("Build.Configuration"); }
		std::string GetBuildProfile() const { return GetText("Build.Profile"); }
		std::string GetPlatform() const { return GetText("Build.Platform"); }
		bool IsShipping() const { return GetBool("Build.IsShipping"); }
		bool IsEditor() const { return Has("Build.IsGame") && !GetBool("Build.IsGame"); }

	private:
		const SettingsService* m_T;
	};

	// ========================================================================
	// "Lunex.Network": multiplayer (Network/NetSession.h of the engine)
	// ========================================================================

	struct NetworkGameDesc {
		char Session[64]; char Scene[128]; char Address[64];
		uint16_t Port, Players, MaxPlayers;
		bool Online;               // listed by the master server (else found on the LAN)
	};

	struct NetworkService {
		uint32_t Size;
		bool  (*Host)(int port);
		bool  (*Join)(const char* address, int port);
		void  (*Leave)();
		int   (*GetRole)();                                   // 0 offline, 1 server, 2 client
		int   (*GetState)();                                  // 0 offline, 1 connecting, 2 connected
		uint32_t (*LocalPlayer)();
		int   (*GetPlayers)(uint32_t* ids, int max);          // how many there are
		int   (*GetPlayerName)(uint32_t player, char* out, int outSize);
		float (*GetPing)(uint32_t player);
		void* (*Spawn)(const char* prefab, const float* position, const float* rotationDegrees, uint32_t owner);
		bool  (*Despawn)(void* entity);
		uint32_t (*GetOwner)(void* entity);
		bool  (*SetOwner)(void* entity, uint32_t owner);
		bool  (*HasAuthority)(void* entity);
		bool  (*IsOwner)(void* entity);
		void* (*FindPlayerObject)(uint32_t player);
		bool  (*SetVar)(void* entity, const char* name, const float* numbers, int count, const char* text);
		int   (*GetVar)(void* entity, const char* name, float* out4, char* text, int textSize);   // numbers it has (0: text, -1: none)
		void  (*SendEvent)(void* entity, const char* name, float value, const char* text, int target);
		bool  (*LoadScene)(const char* scene);
		int   (*GetError)(char* out, int outSize);
		void  (*GetStats)(float* out6);                       // sent KB/s, received KB/s, ping ms, objects, dropped packets, players
		// Lobby
		void  (*SetReady)(bool ready);
		bool  (*IsReady)(uint32_t player);
		bool  (*AllReady)();
		bool  (*SetPlayerProperty)(uint32_t player, const char* key, const char* value);
		int   (*GetPlayerProperty)(uint32_t player, const char* key, char* out, int outSize);
		bool  (*SetSessionProperty)(const char* key, const char* value);
		int   (*GetSessionProperty)(const char* key, char* out, int outSize);
		// Finding games
		void  (*Configure)(const char* sessionName, int maxPlayers, bool isPublic, const char* masterServer);
		bool  (*FindGames)(float seconds);
		bool  (*IsSearching)();
		int   (*GetFoundGames)(NetworkGameDesc* out, int max);  // how many there are
		bool  (*JoinFoundGame)(int index);
		uint32_t (*GetCorrections)();
		// An explosion on every machine; the past of a player for the queries of the server
		void  (*Explode)(const float* center, float radius, float force, float upwards);
		float (*BeginRewind)(uint32_t player);
		void  (*EndRewind)();
	};

	// net.Host(7777), net.Join("192.168.1.20"), net.Spawn("Prefabs/Player.luprefab", where, player)...
	// The server decides: scripts run on every machine, so what changes the game goes behind
	// if (net.HasAuthority(Self())) or net.IsServer(). Offline every machine has authority.
	class NetworkAPI {
	public:
		enum Target : int { All = -1, Server = -2, Others = -3 };   // or a player number

		NetworkAPI(const NetworkService* table = nullptr, void* self = nullptr) : m_T(table), m_Self(self) {}

		bool Host(int port = 7777)                                  { return m_T && m_T->Host(port); }
		bool Join(const std::string& address, int port = 7777)    { return m_T && m_T->Join(address.c_str(), port); }
		void Leave()                                                { if (m_T) m_T->Leave(); }
		bool IsServer() const      { return m_T && m_T->GetRole() == 1; }
		bool IsClient() const      { return m_T && m_T->GetRole() == 2; }
		bool IsOnline() const      { return m_T && m_T->GetRole() != 0; }
		bool IsConnected() const   { return m_T && m_T->GetState() == 2; }
		uint32_t LocalPlayer() const { return m_T ? m_T->LocalPlayer() : 0; }
		std::vector<uint32_t> GetPlayers() const {
			if (!m_T) return {};
			std::vector<uint32_t> ids(64);
			const int n = m_T->GetPlayers(ids.data(), static_cast<int>(ids.size()));
			ids.resize(static_cast<size_t>(std::min(n, 64)));
			return ids;
		}
		std::string GetPlayerName(uint32_t player) const { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetPlayerName(player, b, n); }) : std::string(); }
		float GetPing(uint32_t player = 1) const { return m_T ? m_T->GetPing(player) : 0.0f; }
		std::string GetError() const { return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetError(b, n); }) : std::string(); }

		// Server: for everyone (owner: a player, 0 the server); client: asks the server (returns null)
		void* Spawn(const std::string& prefab, const Vec3& position, const Vec3& rotationDegrees = Vec3(0.0f), uint32_t owner = 0) {
			const float p[3] = { position.x, position.y, position.z }, r[3] = { rotationDegrees.x, rotationDegrees.y, rotationDegrees.z };
			return m_T ? m_T->Spawn(prefab.c_str(), p, r, owner) : nullptr;
		}
		bool Despawn(void* entity)                  { return m_T && m_T->Despawn(entity); }
		uint32_t GetOwner(void* entity = nullptr) const { return m_T ? m_T->GetOwner(entity ? entity : m_Self) : 0; }
		bool SetOwner(void* entity, uint32_t owner) { return m_T && m_T->SetOwner(entity, owner); }
		// This machine decides about it: the server, or its owner with Client Authority
		bool HasAuthority(void* entity = nullptr) const { return !m_T || m_T->HasAuthority(entity ? entity : m_Self); }
		bool IsOwner(void* entity = nullptr) const      { return !m_T || m_T->IsOwner(entity ? entity : m_Self); }
		// Their character: what they own and move (Client Authority) before the rest, the first spawned
		void* FindPlayerObject(uint32_t player) const   { return m_T ? m_T->FindPlayerObject(player) : nullptr; }

		// Network variables (Network Object): set with authority, everyone reads them
		bool SetFloat(const std::string& name, float value, void* entity = nullptr) { return m_T && m_T->SetVar(entity ? entity : m_Self, name.c_str(), &value, 1, ""); }
		bool SetVec3(const std::string& name, const Vec3& v, void* entity = nullptr) { const float n[3] = { v.x, v.y, v.z }; return m_T && m_T->SetVar(entity ? entity : m_Self, name.c_str(), n, 3, ""); }
		bool SetText(const std::string& name, const std::string& text, void* entity = nullptr) { return m_T && m_T->SetVar(entity ? entity : m_Self, name.c_str(), nullptr, 0, text.c_str()); }
		float GetFloat(const std::string& name, float fallback = 0.0f, void* entity = nullptr) const {
			float v[4] = {}; char t[4];
			return m_T && m_T->GetVar(entity ? entity : m_Self, name.c_str(), v, t, sizeof(t)) >= 1 ? v[0] : fallback;
		}
		Vec3 GetVec3(const std::string& name, void* entity = nullptr) const {
			float v[4] = {}; char t[4];
			if (m_T) m_T->GetVar(entity ? entity : m_Self, name.c_str(), v, t, sizeof(t));
			return Vec3(v[0], v[1], v[2]);
		}
		std::string GetText(const std::string& name, void* entity = nullptr) const {
			if (!m_T) return {};
			float v[4];
			char t[512] = {};
			return m_T->GetVar(entity ? entity : m_Self, name.c_str(), v, t, sizeof(t)) == 0 ? std::string(t) : std::string();
		}
		bool HasVar(const std::string& name, void* entity = nullptr) const {
			float v[4]; char t[4];
			return m_T && m_T->GetVar(entity ? entity : m_Self, name.c_str(), v, t, sizeof(t)) >= 0;
		}

		// To scripts (OnNetworkEvent) and blueprints (On Network Event) of other machines:
		// target All, Server, Others or a player; entity: to that one, null: to every entity
		void SendEvent(const std::string& name, float value = 0.0f, const std::string& text = "", int target = All, void* entity = nullptr) {
			if (m_T) m_T->SendEvent(entity, name.c_str(), value, text.c_str(), target);
		}
		// Server: every player goes to this scene
		bool LoadScene(const std::string& scene) { return m_T && m_T->LoadScene(scene.c_str()); }

		// ---- Lobby: ready, properties of each player (its own: anyone; others': the server) and of the session (the server) ----
		void SetReady(bool ready = true)                    { if (m_T) m_T->SetReady(ready); }
		bool IsReady(uint32_t player) const                 { return m_T && m_T->IsReady(player); }
		bool AllReady() const                               { return m_T && m_T->AllReady(); }
		bool SetPlayerProperty(const std::string& key, const std::string& value, uint32_t player = 0) {
			return m_T && m_T->SetPlayerProperty(player ? player : LocalPlayer(), key.c_str(), value.c_str());
		}
		std::string GetPlayerProperty(uint32_t player, const std::string& key) const {
			return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetPlayerProperty(player, key.c_str(), b, n); }) : std::string();
		}
		bool SetSessionProperty(const std::string& key, const std::string& value) { return m_T && m_T->SetSessionProperty(key.c_str(), value.c_str()); }
		std::string GetSessionProperty(const std::string& key) const {
			return m_T ? ServiceText::Read([&](char* b, int n) { return m_T->GetSessionProperty(key.c_str(), b, n); }) : std::string();
		}

		// ---- Finding games: the LAN and, with a master server, the internet ----
		// Before Host: how the game is listed (masterServer "address:port", empty: LAN only)
		void Configure(const std::string& sessionName, int maxPlayers = 8, bool isPublic = true, const std::string& masterServer = "") {
			if (m_T) m_T->Configure(sessionName.c_str(), maxPlayers, isPublic, masterServer.c_str());
		}
		struct Game { std::string Session, Scene, Address; uint16_t Port = 0, Players = 0, MaxPlayers = 0; bool Online = false; };
		bool FindGames(float seconds = 2.0f)  { return m_T && m_T->FindGames(seconds); }
		bool IsSearching() const              { return m_T && m_T->IsSearching(); }
		std::vector<Game> GetFoundGames() const {
			std::vector<Game> out;
			if (!m_T) return out;
			NetworkGameDesc d[32] = {};
			const int n = std::min(m_T->GetFoundGames(d, 32), 32);
			for (int i = 0; i < n; ++i) out.push_back({ d[i].Session, d[i].Scene, d[i].Address, d[i].Port, d[i].Players, d[i].MaxPlayers, d[i].Online });
			return out;
		}
		bool JoinFoundGame(int index)         { return m_T && m_T->JoinFoundGame(index); }
		// Moves of this machine's objects the server refused (Max Speed) and put back
		uint32_t GetCorrections() const       { return m_T ? m_T->GetCorrections() : 0; }

		// With authority: bodies, destructibles, soft bodies, water and snow, on every machine
		void Explode(const Vec3& center, float radius, float force, float upwards = 0.0f) {
			const float c[3] = { center.x, center.y, center.z };
			if (Has(&NetworkService::Explode)) m_T->Explode(c, radius, force, upwards);
		}
		// Server: the shared objects back to where that player saw them when it shot (its ping and the
		// interpolation), while this lives. auto past = net.Rewind(shooter); if (Raycast(...)) ...
		class Past {
		public:
			Past(const NetworkService* table, uint32_t player) : m_T(table), Seconds(table ? table->BeginRewind(player) : 0.0f) {}
			~Past() { if (m_T) m_T->EndRewind(); }
			Past(const Past&) = delete;
			Past& operator=(const Past&) = delete;
		private:
			const NetworkService* m_T;
		public:
			const float Seconds;
		};
		Past Rewind(uint32_t player) const { return Past(Has(&NetworkService::BeginRewind) ? m_T : nullptr, player); }

		struct Stats { float SentKBs = 0, ReceivedKBs = 0, PingMs = 0; int Objects = 0, Dropped = 0, Players = 0; };
		Stats GetStats() const {
			Stats s;
			if (!m_T) return s;
			float v[6] = {};
			m_T->GetStats(v);
			s.SentKBs = v[0]; s.ReceivedKBs = v[1]; s.PingMs = v[2];
			s.Objects = static_cast<int>(v[3]); s.Dropped = static_cast<int>(v[4]); s.Players = static_cast<int>(v[5]);
			return s;
		}

	private:
		// Fields added after the first version: older engines have a smaller table
		template<typename F> bool Has(F NetworkService::* field) const {
			return m_T && reinterpret_cast<const char*>(&(m_T->*field)) + sizeof(F) <= reinterpret_cast<const char*>(m_T) + m_T->Size && m_T->*field;
		}
		const NetworkService* m_T;
		void* m_Self;
	};

}
