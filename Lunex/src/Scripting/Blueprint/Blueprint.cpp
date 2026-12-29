#include "stpch.h"
#include "Blueprint.h"
#include "Scene/Systems/GasSystem.h"
#include "BlueprintExec.h"

#include "Gameplay/GameEvents.h"
#include "Input/KeyNames.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <fstream>
#include <glm/gtc/constants.hpp>

namespace Lunex::Blueprint {

	using namespace Graph;
	using namespace Detail;

	namespace Detail {
		std::unordered_map<std::string, RunFn>& Impls() {
			static std::unordered_map<std::string, RunFn> impls;
			return impls;
		}

		std::vector<uint64_t>& PendingDestroy() { static std::vector<uint64_t> list; return list; }

		MaterialInstance* UniqueMaterial(Entity e) {
			if (!e || !e.HasComponent<MaterialComponent>()) return nullptr;
			auto& mc = e.GetComponent<MaterialComponent>();
			if (!mc.Instance) return nullptr;
			if (mc.Instance.use_count() > 1) mc.Instance = mc.Instance->Clone();
			return mc.Instance.get();
		}

		RigidBodyComponent* Body(Entity e) {
			if (!e || !e.HasComponent<Rigidbody3DComponent>()) return nullptr;
			return static_cast<RigidBodyComponent*>(e.GetComponent<Rigidbody3DComponent>().RuntimeBody);
		}

		Entity FindByName(Scene& scene, const std::string& name) {
			auto view = scene.GetAllEntitiesWith<TagComponent>();
			for (auto h : view) if (view.get<TagComponent>(h).Tag == name) return Entity(h, &scene);
			return {};
		}

		int KeyCodeOf(const Node& n) {
			const int code = KeyNames::Find(Prop(n, "Key", "Space"));
			return code >= 0 ? code : 32;
		}
		bool KeyDown(int code) { return Input::IsKeyPressed(static_cast<KeyCode>(code)); }

		NodeTypeInfo& Define(NodeRegistry& r, const char* type, const char* title, const char* category, float width, std::function<void(Node&)> build, RunFn run) {
			NodeTypeInfo info;
			info.TypeName = type; info.Title = title; info.Category = category; info.Width = width;
			info.Build = std::move(build);
			r.Register(info);
			Impls()[type] = std::move(run);
			return const_cast<NodeTypeInfo&>(*r.Get(type));
		}

		NodeTypeInfo& DefineAction(NodeRegistry& r, const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) {
			return Define(r, type, title, category, width,
				[inputs = std::move(inputs), outputs = std::move(outputs)](Node& n) {
					n.Inputs = { FlowIn() };
					n.Inputs.insert(n.Inputs.end(), inputs.begin(), inputs.end());
					n.Outputs = { FlowOut() };
					n.Outputs.insert(n.Outputs.end(), outputs.begin(), outputs.end());
				},
				[run = std::move(run)](Exec& x, const Node& n, const std::string&) { run(x, n); x.Then(n); });
		}

		NodeTypeInfo& DefinePure(NodeRegistry& r, const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) {
			return Define(r, type, title, category, width,
				[inputs = std::move(inputs), outputs = std::move(outputs)](Node& n) { n.Inputs = inputs; n.Outputs = outputs; },
				[run = std::move(run)](Exec& x, const Node& n, const std::string&) { run(x, n); });
		}
	}

	// ============================================================================
	// REGISTRY
	// ============================================================================

	const NodeRegistry& GetRegistry() {
		static NodeRegistry registry = [] {
			NodeRegistry r;
			auto def = [&](const char* type, const char* title, const char* category, float width,
				std::function<void(Node&)> build, RunFn run) -> NodeTypeInfo& { return Define(r, type, title, category, width, std::move(build), std::move(run)); };
			const std::vector<std::string>& keyNames = KeyNames::All();

			// ---------------- Events ----------------
			def("BP.OnStart", "On Start", "Events", 150.0f,
				[](Node& n) { n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) { x.Then(n); }).Description = "Runs once when Play starts";
			def("BP.OnUpdate", "On Update", "Events", 160.0f,
				[](Node& n) { n.Outputs = { FlowOut(), P("Delta Time", PinType::Float) }; },
				[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Delta Time", x.DeltaTime); x.Then(n); }).Description = "Runs every frame";
			def("BP.OnKeyPressed", "On Key Pressed", "Events", 160.0f,
				[](Node& n) { n.Outputs = { FlowOut() }; n.Properties["Key"] = "Space"; },
				[](Exec& x, const Node& n, const std::string&) { x.Then(n); }).Enums = { { "Key", keyNames } };
			def("BP.OnKeyReleased", "On Key Released", "Events", 160.0f,
				[](Node& n) { n.Outputs = { FlowOut() }; n.Properties["Key"] = "Space"; },
				[](Exec& x, const Node& n, const std::string&) { x.Then(n); }).Enums = { { "Key", keyNames } };
			def("BP.OnTimer", "On Timer", "Events", 160.0f,
				[](Node& n) { n.Outputs = { FlowOut() }; n.Inputs = { P("Interval", PinType::Float, glm::vec4(1.0f)) }; },
				[](Exec& x, const Node& n, const std::string&) { x.Then(n); }).Description = "Runs every Interval seconds";

			// ---------------- Flow ----------------
			def("BP.Branch", "Branch", "Flow", 150.0f,
				[](Node& n) { n.Inputs = { FlowIn(), P("Condition", PinType::Bool) }; n.Outputs = { FlowOut("True"), FlowOut("False") }; },
				[](Exec& x, const Node& n, const std::string&) { x.Then(n, x.B(n, "Condition") ? "True" : "False"); });
			def("BP.Sequence", "Sequence", "Flow", 140.0f,
				[](Node& n) { n.Inputs = { FlowIn() }; n.Outputs = { FlowOut("Then 0"), FlowOut("Then 1"), FlowOut("Then 2") }; },
				[](Exec& x, const Node& n, const std::string&) { x.Then(n, "Then 0"); x.Then(n, "Then 1"); x.Then(n, "Then 2"); });
			def("BP.ForLoop", "For Loop", "Flow", 160.0f,
				[](Node& n) {
					n.Inputs = { FlowIn(), P("First", PinType::Int), P("Last", PinType::Int, glm::vec4(9.0f)) };
					n.Outputs = { FlowOut("Loop Body"), P("Index", PinType::Int), FlowOut("Completed") };
				},
				[](Exec& x, const Node& n, const std::string&) {
					const int first = x.I(n, "First"), last = x.I(n, "Last");
					x.Break = false;
					for (int i = first; i <= last && x.Budget > 0 && !x.Break; i++) { x.SetF(n, "Index", static_cast<float>(i)); x.Then(n, "Loop Body"); }
					x.Break = false;
					x.Then(n, "Completed");
				});
			def("BP.Delay", "Delay", "Flow", 150.0f,
				[](Node& n) { n.Inputs = { FlowIn(), P("Duration", PinType::Float, glm::vec4(1.0f)) }; n.Outputs = { FlowOut("Completed") }; },
				[](Exec& x, const Node& n, const std::string& entered) {
					if (entered == "__resume") { x.Then(n, "Completed"); return; }
					x.Inst.Delays.push_back({ n.NodeID, std::max(0.0f, x.F(n, "Duration")), "__resume" });
				}).Description = "Continues after Duration seconds";
			def("BP.DoOnce", "Do Once", "Flow", 140.0f,
				[](Node& n) { n.Inputs = { FlowIn(), FlowIn("Reset") }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string& entered) {
					bool& done = x.Inst.Flags[n.NodeID];
					if (entered == "Reset") { done = false; return; }
					if (!done) { done = true; x.Then(n); }
				});

			// ---------------- Transform ----------------
			def("BP.Self", "Self", "Transform", 120.0f,
				[](Node& n) { n.Outputs = { P("Entity", PinType::Entity) }; },
				[](Exec& x, const Node& n, const std::string&) { Value v; v.Entity = static_cast<uint64_t>(x.Self.GetUUID()); x.Set(n, "Entity", v); });
			def("BP.FindEntity", "Find Entity", "Transform", 170.0f,
				[](Node& n) { n.Inputs = { Str("Name", "Player") }; n.Outputs = { P("Entity", PinType::Entity), P("Found", PinType::Bool) }; },
				[](Exec& x, const Node& n, const std::string&) {
					const Entity e = FindByName(*x.SceneRef, x.S(n, "Name"));
					x.SetE(n, "Entity", e);
					x.SetB(n, "Found", static_cast<bool>(e));
				});
			auto transformGet = [&](const char* type, const char* title, const char* out, int which) {
				def(type, title, "Transform", 160.0f,
					[out](Node& n) { n.Inputs = { Target() }; n.Outputs = { P(out, PinType::Vec3) }; },
					[out, which](Exec& x, const Node& n, const std::string&) {
						Entity e = x.E(n);
						if (!e) return;
						auto& tc = e.GetComponent<TransformComponent>();
						x.SetV(n, out, which == 0 ? tc.Translation : which == 1 ? glm::degrees(tc.Rotation) : tc.Scale);
					});
			};
			transformGet("BP.GetPosition", "Get Position", "Position", 0);
			transformGet("BP.GetRotation", "Get Rotation", "Rotation", 1);
			transformGet("BP.GetScale", "Get Scale", "Scale", 2);
			auto transformSet = [&](const char* type, const char* title, const char* in, int which, bool relative) {
				def(type, title, "Transform", 170.0f,
					[in, which](Node& n) { n.Inputs = { FlowIn(), Target(), P(in, PinType::Vec3, which == 2 ? glm::vec4(1.0f) : glm::vec4(0.0f)) }; n.Outputs = { FlowOut() }; },
					[in, which, relative](Exec& x, const Node& n, const std::string&) {
						if (Entity e = x.E(n)) {
							auto& tc = e.GetComponent<TransformComponent>();
							glm::vec3 v = x.V3(n, in);
							glm::vec3& field = which == 0 ? tc.Translation : which == 1 ? tc.Rotation : tc.Scale;
							if (which == 1) v = glm::radians(v);
							field = relative ? field + v : v;
						}
						x.Then(n);
					});
			};
			transformSet("BP.SetPosition", "Set Position", "Position", 0, false);
			transformSet("BP.Translate", "Translate", "Delta", 0, true);
			transformSet("BP.SetRotation", "Set Rotation", "Rotation", 1, false);
			transformSet("BP.Rotate", "Rotate", "Delta", 1, true);
			transformSet("BP.SetScale", "Set Scale", "Scale", 2, false);

			// ---------------- Physics ----------------
			auto physicsAction = [&](const char* type, const char* title, const char* in, int which) {
				def(type, title, "Physics", 170.0f,
					[in](Node& n) { n.Inputs = { FlowIn(), Target(), P(in, PinType::Vec3) }; n.Outputs = { FlowOut() }; },
					[in, which](Exec& x, const Node& n, const std::string&) {
						if (RigidBodyComponent* body = Body(x.E(n))) {
							const glm::vec3 v = x.V3(n, in);
							body->Activate();
							if (which == 0) body->ApplyCentralForce(v);
							else if (which == 1) body->ApplyCentralImpulse(v);
							else body->SetLinearVelocity(v);
						}
						else if (Entity e = x.E(n); which > 0 && e && e.HasComponent<Rigidbody3DComponent>() && e.GetComponent<Rigidbody3DComponent>().WaitsForBody()) {
							auto& waits = e.GetComponent<Rigidbody3DComponent>();
							const glm::vec3 v = x.V3(n, in);
							waits.StartVelocity = which == 1 ? waits.StartVelocity + v / std::max(waits.Mass, 1e-3f) : v;
						}
						x.Then(n);
					});
			};
			physicsAction("BP.AddForce", "Add Force", "Force", 0);
			physicsAction("BP.AddImpulse", "Add Impulse", "Impulse", 1);
			physicsAction("BP.SetVelocity", "Set Velocity", "Velocity", 2);
			def("BP.GetVelocity", "Get Velocity", "Physics", 160.0f,
				[](Node& n) { n.Inputs = { Target() }; n.Outputs = { P("Velocity", PinType::Vec3) }; },
				[](Exec& x, const Node& n, const std::string&) {
					RigidBodyComponent* body = Body(x.E(n));
					x.SetV(n, "Velocity", body ? body->GetLinearVelocity() : glm::vec3(0.0f));
				});

			// ---------------- Material ----------------
			def("BP.SetMaterialColor", "Set Material Color", "Material", 190.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), P("Color", PinType::Color, glm::vec4(1.0f)) }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) { if (auto* m = UniqueMaterial(x.E(n))) m->SetAlbedo(x.C(n, "Color"), true); x.Then(n); });
			def("BP.SetMaterialFloat", "Set Material Value", "Material", 200.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), P("Value", PinType::Float, glm::vec4(0.5f)) }; n.Outputs = { FlowOut() }; n.Properties["Property"] = "Roughness"; },
				[](Exec& x, const Node& n, const std::string&) {
					if (auto* m = UniqueMaterial(x.E(n))) {
						const float v = x.F(n, "Value");
						const std::string p = Prop(n, "Property", "Roughness");
						if (p == "Roughness") m->SetRoughness(v, true);
						else if (p == "Metallic") m->SetMetallic(v, true);
						else if (p == "Specular") m->SetSpecular(v, true);
						else if (p == "Emission Intensity") m->SetEmissionIntensity(v, true);
						else if (p == "Normal Intensity") m->SetNormalIntensity(v, true);
					}
					x.Then(n);
				}).Enums = { { "Property", { "Roughness", "Metallic", "Specular", "Emission Intensity", "Normal Intensity" } } };
			def("BP.SetMaterialParameter", "Set Material Parameter", "Material", 210.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Name", "Wetness"), P("Value", PinType::Float, glm::vec4(1.0f)) }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) { if (auto* m = UniqueMaterial(x.E(n))) m->SetGraphParameter(x.S(n, "Name"), glm::vec4(x.F(n, "Value"))); x.Then(n); })
				.Description = "Changes a named Value node of a node-graph material on this entity";
			def("BP.SetMaterialParameterColor", "Set Material Parameter Color", "Material", 230.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Name", "Tint"), P("Color", PinType::Color, glm::vec4(1.0f)) }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) { if (auto* m = UniqueMaterial(x.E(n))) m->SetGraphParameter(x.S(n, "Name"), x.C(n, "Color")); x.Then(n); });
			def("BP.ResetMaterial", "Reset Material", "Material", 160.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target() }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) { if (auto* m = UniqueMaterial(x.E(n))) m->ResetOverrides(); x.Then(n); });

			// ---------------- Particles ----------------
			// The emitter of the entity, or those its geometry nodes make
			auto particles = [](Entity e, auto&& run) {
				if (!e) return;
				if (e.HasComponent<ParticleSystemComponent>()) run(e.GetComponent<ParticleSystemComponent>());
				else if (e.HasComponent<GeometryNodesComponent>()) run(e.GetComponent<GeometryNodesComponent>().State.Particles);
			};
			def("BP.EmitParticles", "Emit Particles", "Particles", 170.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), P("Count", PinType::Int, glm::vec4(10.0f)) }; n.Outputs = { FlowOut() }; },
				[particles](Exec& x, const Node& n, const std::string&) { particles(x.E(n), [&](auto& ps) { ps.Emit(x.I(n, "Count")); }); x.Then(n); });
			def("BP.PlayParticles", "Play Particles", "Particles", 160.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target() }; n.Outputs = { FlowOut() }; },
				[particles](Exec& x, const Node& n, const std::string&) { particles(x.E(n), [](auto& ps) { ps.Play(); }); x.Then(n); });
			def("BP.StopParticles", "Stop Particles", "Particles", 160.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target() }; n.Outputs = { FlowOut() }; },
				[particles](Exec& x, const Node& n, const std::string&) { particles(x.E(n), [](auto& ps) { ps.Stop(); }); x.Then(n); });
			def("BP.SetParticleRate", "Set Particle Rate", "Particles", 170.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), P("Rate", PinType::Float, glm::vec4(20.0f)) }; n.Outputs = { FlowOut() }; },
				[particles](Exec& x, const Node& n, const std::string&) { particles(x.E(n), [&](auto& ps) { ps.SetRate(x.F(n, "Rate")); }); x.Then(n); });

			// (the fire of an entity and of what hangs from it, with its particles)
			def("BP.StartFire", "Start Fire", "Particles", 170.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target() }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) { if (Entity e = x.E(n)) GasSystem::Start(*x.SceneRef, e); x.Then(n); });
			def("BP.StopFire", "Stop Fire", "Particles", 170.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target() }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) { if (Entity e = x.E(n)) GasSystem::Stop(*x.SceneRef, e); x.Then(n); });

			// ---------------- Animation ----------------
			def("BP.PlayAnimation", "Play Animation", "Animation", 170.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), P("Clip", PinType::Int, glm::vec4(-1.0f)) }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) {
					Entity e = x.E(n);
					if (e && e.HasComponent<AnimatorComponent>()) e.GetComponent<AnimatorComponent>().Play(x.I(n, "Clip"));
					x.Then(n);
				}).Description = "Clip -1 keeps the current clip";
			def("BP.StopAnimation", "Stop Animation", "Animation", 160.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target() }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) {
					Entity e = x.E(n);
					if (e && e.HasComponent<AnimatorComponent>()) e.GetComponent<AnimatorComponent>().Stop();
					x.Then(n);
				});

			// Animation graph: parameters its transitions test, its states and notifies
			auto animatorOf = [](Entity e) -> AnimatorComponent* { return e && e.HasComponent<AnimatorComponent>() ? &e.GetComponent<AnimatorComponent>() : nullptr; };
			def("BP.SetAnimFloat", "Set Anim Parameter", "Animation", 190.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Name", "speed"), P("Value", PinType::Float) }; n.Outputs = { FlowOut() }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) a->SetParameter(x.S(n, "Name"), x.F(n, "Value"));
					x.Then(n);
				}).Description = "A Float, Int or Bool parameter of the Animator's graph (bools: 0 / 1)";
			def("BP.SetAnimBool", "Set Anim Bool", "Animation", 180.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Name", "grounded"), P("Value", PinType::Bool) }; n.Outputs = { FlowOut() }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) a->SetParameter(x.S(n, "Name"), x.B(n, "Value") ? 1.0f : 0.0f);
					x.Then(n);
				});
			def("BP.FireAnimTrigger", "Fire Anim Trigger", "Animation", 180.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Name", "jump") }; n.Outputs = { FlowOut() }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) a->SetParameter(x.S(n, "Name"), 1.0f);
					x.Then(n);
				}).Description = "Stays set until a transition uses it";
			def("BP.GetAnimParameter", "Get Anim Parameter", "Animation", 180.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Name", "speed") }; n.Outputs = { P("Value", PinType::Float) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					x.SetF(n, "Value", a ? a->GetParameter(x.S(n, "Name")) : 0.0f);
				});
			def("BP.GetAnimState", "Get Anim State", "Animation", 170.0f,
				[](Node& n) { n.Inputs = { Target(), P("Layer", PinType::Int) }; n.Outputs = { P("State", PinType::String), P("Blending", PinType::Bool) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					const int layer = x.I(n, "Layer");
					const bool has = a && a->GraphRun.Instance;
					x.SetS(n, "State", has ? a->GraphRun.Instance->CurrentStateName(layer) : std::string());
					x.SetB(n, "Blending", has && a->GraphRun.Instance->InTransition(layer));
				});
			def("BP.AnimEvent", "Anim Event", "Animation", 160.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Name", "footstep") }; n.Outputs = { P("Fired", PinType::Bool) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					x.SetB(n, "Fired", a && a->HasEvent(x.S(n, "Name")));
				}).Description = "True on the frame a notify, a state event or a montage event (MontageEnded) fires";
			def("BP.GetAnimMachineState", "Get State Machine State", "Animation", 200.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Machine", "Locomotion") }; n.Outputs = { P("State", PinType::String) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					x.SetS(n, "State", a && a->GraphRun.Instance ? a->GraphRun.Instance->CurrentStateName(x.S(n, "Machine")) : std::string());
				}).Description = "The current state of a State Machine node, by its name";
			def("BP.SetAnimVector", "Set Anim Vector", "Animation", 190.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Name", "look_target"), P("Value", PinType::Vec3) }; n.Outputs = { FlowOut() }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) a->SetVectorParameter(x.S(n, "Name"), x.V3(n, "Value"));
					x.Then(n);
				}).Description = "A Vector parameter (IK and Look At targets)";
			def("BP.PlayMontage", "Play Montage", "Animation", 200.0f,
				[](Node& n) {
					Pin rate = P("Rate", PinType::Float); rate.DefaultValue = glm::vec4(1.0f);
					Pin in = P("Blend In", PinType::Float); in.DefaultValue = glm::vec4(0.2f);
					Pin out = P("Blend Out", PinType::Float); out.DefaultValue = glm::vec4(0.2f);
					n.Inputs = { FlowIn(), Target(), Str("Clip", "Attack"), Str("Slot", "DefaultSlot"), rate, in, out, P("Loop", PinType::Bool),
						Str("Sections"), Str("Start Section") };
					n.Outputs = { FlowOut() };
				},
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) {
						Anim::MontageSettings m;
						m.Slot = x.S(n, "Slot");
						m.Rate = x.F(n, "Rate"); m.BlendIn = x.F(n, "Blend In"); m.BlendOut = x.F(n, "Blend Out"); m.Loop = x.B(n, "Loop");
						m.Sections = x.S(n, "Sections");
						m.StartSection = x.S(n, "Start Section");
						a->PlayMontage(x.S(n, "Clip"), m);
					}
					x.Then(n);
				}).Description = "Plays a clip over the graph's Slot node; it blends out at its end (event MontageEnded). "
					"Sections: \"Start@0; Loop@0.8>Loop; End@2.1>\" (name@seconds, >Next jumps, > ends there)";
			def("BP.MontageJumpToSection", "Montage Jump To Section", "Animation", 210.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Section", "End"), Str("Slot") }; n.Outputs = { FlowOut() }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) a->JumpToSection(x.S(n, "Section"), x.S(n, "Slot"));
					x.Then(n);
				}).Description = "The playing montage goes to the start of a section (event Section:Name)";
			def("BP.MontageSetNextSection", "Montage Set Next Section", "Animation", 210.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Section", "Loop"), Str("Next", "End"), Str("Slot") }; n.Outputs = { FlowOut() }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) a->SetNextSection(x.S(n, "Section"), x.S(n, "Next"), x.S(n, "Slot"));
					x.Then(n);
				}).Description = "What plays after a section (Next empty: the montage ends there)";
			def("BP.MontageSection", "Montage Section", "Animation", 180.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Slot") }; n.Outputs = { P("Section", PinType::String) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					x.SetS(n, "Section", a ? a->CurrentSection(x.S(n, "Slot")) : std::string());
				});
			def("BP.StopMontage", "Stop Montage", "Animation", 180.0f,
				[](Node& n) { Pin out = P("Blend Out", PinType::Float); out.DefaultValue = glm::vec4(0.2f); n.Inputs = { FlowIn(), Target(), Str("Slot"), out }; n.Outputs = { FlowOut() }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					if (AnimatorComponent* a = animatorOf(x.E(n))) a->StopMontage(x.S(n, "Slot"), x.F(n, "Blend Out"));
					x.Then(n);
				}).Description = "Slot empty: every montage";
			def("BP.IsMontagePlaying", "Is Montage Playing", "Animation", 180.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Slot") }; n.Outputs = { P("Playing", PinType::Bool) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					x.SetB(n, "Playing", a && a->IsMontagePlaying(x.S(n, "Slot")));
				});
			def("BP.GetAnimCurve", "Get Anim Curve", "Animation", 170.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Name", "curve") }; n.Outputs = { P("Value", PinType::Float) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					x.SetF(n, "Value", a && a->GraphRun.Instance ? a->GraphRun.Instance->GetCurve(x.S(n, "Name")) : 0.0f);
				}).Description = "A curve of the playing clips (an action's custom property)";
			def("BP.GetRootMotion", "Get Root Motion", "Animation", 170.0f,
				[](Node& n) { n.Inputs = { Target() }; n.Outputs = { P("Delta", PinType::Vec3), P("Yaw", PinType::Float) }; },
				[animatorOf](Exec& x, const Node& n, const std::string&) {
					AnimatorComponent* a = animatorOf(x.E(n));
					x.SetV(n, "Delta", a ? a->RootMotionDelta : glm::vec3(0.0f));
					x.SetF(n, "Yaw", a ? a->RootMotionYaw : 0.0f);
				}).Description = "This frame's motion of the root bone (world), when the Animator extracts root motion";

			// Rig: custom properties feed its drivers (an IK/FK switch, a facial slider...)
			auto rigOf = [](Entity e) -> RigComponent* { return e && e.HasComponent<RigComponent>() ? &e.GetComponent<RigComponent>() : nullptr; };
			def("BP.SetRigProperty", "Set Rig Property", "Animation", 180.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Name", "prop"), Str("Bone"), P("Value", PinType::Float) }; n.Outputs = { FlowOut() }; },
				[rigOf](Exec& x, const Node& n, const std::string&) {
					if (RigComponent* r = rigOf(x.E(n))) r->SetProperty(x.S(n, "Name"), x.F(n, "Value"), x.S(n, "Bone"));
					x.Then(n);
				}).Description = "Bone empty: a property of the object";
			def("BP.GetRigProperty", "Get Rig Property", "Animation", 170.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Name", "prop"), Str("Bone") }; n.Outputs = { P("Value", PinType::Float) }; },
				[rigOf](Exec& x, const Node& n, const std::string&) {
					RigComponent* r = rigOf(x.E(n));
					x.SetF(n, "Value", r ? r->GetProperty(x.S(n, "Name"), x.S(n, "Bone")) : 0.0f);
				});
			// Shape keys: a value by name (a driver or an animated key overwrites it every frame)
			auto shapesOf = [](Entity e) -> ShapeKeysComponent* { return e && e.HasComponent<ShapeKeysComponent>() ? &e.GetComponent<ShapeKeysComponent>() : nullptr; };
			def("BP.SetShapeKey", "Set Shape Key", "Animation", 170.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Target(), Str("Key", "Smile"), P("Value", PinType::Float) }; n.Outputs = { FlowOut() }; },
				[shapesOf](Exec& x, const Node& n, const std::string&) {
					if (ShapeKeysComponent* s = shapesOf(x.E(n))) s->SetValue(x.S(n, "Key"), x.F(n, "Value"));
					x.Then(n);
				}).Description = "Value of a shape key of the model (its slider range still applies)";
			def("BP.GetShapeKey", "Get Shape Key", "Animation", 160.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Key", "Smile") }; n.Outputs = { P("Value", PinType::Float) }; },
				[shapesOf](Exec& x, const Node& n, const std::string&) {
					ShapeKeysComponent* s = shapesOf(x.E(n));
					x.SetF(n, "Value", s ? s->GetValue(x.S(n, "Key")) : 0.0f);
				});
			def("BP.GetBonePosition", "Get Bone Position", "Animation", 170.0f,
				[](Node& n) { n.Inputs = { Target(), Str("Bone") }; n.Outputs = { P("Position", PinType::Vec3) }; },
				[rigOf](Exec& x, const Node& n, const std::string&) {
					glm::vec3 p(0.0f);
					if (RigComponent* r = rigOf(x.E(n)); r && r->Instance && r->Instance->Arm) {
						const int i = r->Instance->Arm->Find(x.S(n, "Bone"));
						if (i >= 0 && i < (int)r->Instance->PoseData.Channels.size())
							p = glm::vec3(r->Instance->WorldMatrix() * r->Instance->PoseData.Channels[i].PoseMatrix[3]);
					}
					x.SetV(n, "Position", p);
				}).Description = "World position of a bone of the Rig, with the pose of the last frame";

			// ---------------- Input ----------------
			def("BP.IsKeyDown", "Is Key Down", "Input Devices", 150.0f,
				[](Node& n) { n.Outputs = { P("Down", PinType::Bool) }; n.Properties["Key"] = "Space"; },
				[](Exec& x, const Node& n, const std::string&) { x.SetB(n, "Down", KeyDown(KeyCodeOf(n))); }).Enums = { { "Key", keyNames } };
			def("BP.InputAxis", "Input Axis", "Input Devices", 150.0f,
				[](Node& n) { n.Outputs = { P("Value", PinType::Float) }; n.Properties["Axis"] = "Horizontal"; },
				[](Exec& x, const Node& n, const std::string&) {
					const bool h = Prop(n, "Axis", "Horizontal") == "Horizontal";
					const float pos = (KeyDown(h ? 'D' : 'W') || KeyDown(h ? 262 : 265)) ? 1.0f : 0.0f;
					const float neg = (KeyDown(h ? 'A' : 'S') || KeyDown(h ? 263 : 264)) ? 1.0f : 0.0f;
					x.SetF(n, "Value", pos - neg);
				}).Enums = { { "Axis", { "Horizontal", "Vertical" } } };

			// ---------------- Math ----------------
			def("BP.Float", "Float", "Math", 130.0f,
				[](Node& n) { n.Inputs = { P("Value", PinType::Float) }; n.Outputs = { P("Out", PinType::Float) }; },
				[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Out", x.F(n, "Value")); });
			def("BP.Vector", "Vector", "Math", 150.0f,
				[](Node& n) { n.Inputs = { P("Value", PinType::Vec3) }; n.Outputs = { P("Out", PinType::Vec3) }; },
				[](Exec& x, const Node& n, const std::string&) { x.SetV(n, "Out", x.V3(n, "Value")); });
			def("BP.Compare", "Compare", "Math", 150.0f,
				[](Node& n) { n.Inputs = { P("A", PinType::Float), P("B", PinType::Float) }; n.Outputs = { P("Result", PinType::Bool) }; n.Properties["Operation"] = ">"; },
				[](Exec& x, const Node& n, const std::string&) {
					const float a = x.F(n, "A"), b = x.F(n, "B");
					const std::string op = Prop(n, "Operation", ">");
					bool r = op == ">" ? a > b : op == "<" ? a < b : op == ">=" ? a >= b : op == "<=" ? a <= b : op == "==" ? std::abs(a - b) < 1e-5f : std::abs(a - b) >= 1e-5f;
					x.SetB(n, "Result", r);
				}).Enums = { { "Operation", { ">", "<", ">=", "<=", "==", "!=" } } };
			def("BP.BoolOp", "Boolean", "Math", 140.0f,
				[](Node& n) { n.Inputs = { P("A", PinType::Bool), P("B", PinType::Bool) }; n.Outputs = { P("Result", PinType::Bool) }; n.Properties["Operation"] = "And"; },
				[](Exec& x, const Node& n, const std::string&) {
					const bool a = x.B(n, "A"), b = x.B(n, "B");
					const std::string op = Prop(n, "Operation", "And");
					x.SetB(n, "Result", op == "And" ? (a && b) : op == "Or" ? (a || b) : op == "Xor" ? (a != b) : !a);
				}).Enums = { { "Operation", { "And", "Or", "Xor", "Not" } } };
			def("BP.MakeVector", "Make Vector", "Math", 140.0f,
				[](Node& n) { n.Inputs = { P("X", PinType::Float), P("Y", PinType::Float), P("Z", PinType::Float) }; n.Outputs = { P("Vector", PinType::Vec3) }; },
				[](Exec& x, const Node& n, const std::string&) { x.SetV(n, "Vector", glm::vec3(x.F(n, "X"), x.F(n, "Y"), x.F(n, "Z"))); });
			def("BP.BreakVector", "Break Vector", "Math", 140.0f,
				[](Node& n) { n.Inputs = { P("Vector", PinType::Vec3) }; n.Outputs = { P("X", PinType::Float), P("Y", PinType::Float), P("Z", PinType::Float) }; },
				[](Exec& x, const Node& n, const std::string&) { const glm::vec3 v = x.V3(n, "Vector"); x.SetF(n, "X", v.x); x.SetF(n, "Y", v.y); x.SetF(n, "Z", v.z); });
			def("BP.Lerp", "Lerp", "Math", 140.0f,
				[](Node& n) { n.Inputs = { P("A", PinType::Float), P("B", PinType::Float, glm::vec4(1.0f)), P("T", PinType::Float, glm::vec4(0.5f)) }; n.Outputs = { P("Result", PinType::Float) }; },
				[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Result", glm::mix(x.F(n, "A"), x.F(n, "B"), x.F(n, "T"))); });
			def("BP.Random", "Random Range", "Math", 150.0f,
				[](Node& n) { n.Inputs = { P("Min", PinType::Float), P("Max", PinType::Float, glm::vec4(1.0f)) }; n.Outputs = { P("Value", PinType::Float) }; },
				[](Exec& x, const Node& n, const std::string&) {
					static uint32_t s = 0x1234567u;
					s ^= s << 13; s ^= s >> 17; s ^= s << 5;
					x.SetF(n, "Value", glm::mix(x.F(n, "Min"), x.F(n, "Max"), static_cast<float>(s & 0xFFFFFF) / 16777215.0f));
				});
			def("BP.Time", "Time", "Math", 120.0f,
				[](Node& n) { n.Outputs = { P("Seconds", PinType::Float) }; },
				[](Exec& x, const Node& n, const std::string&) { x.SetF(n, "Seconds", x.Inst.Variables["__time"].V.x); });

			// ---------------- Debug ----------------
			def("BP.Print", "Print", "Debug", 180.0f,
				[](Node& n) { n.Inputs = { FlowIn(), Str("Text", "Hello"), P("Value", PinType::Float) }; n.Outputs = { FlowOut() }; },
				[](Exec& x, const Node& n, const std::string&) {
					if (x.Linked(n, "Value")) LNX_LOG_INFO("[Blueprint] {0} {1}", x.S(n, "Text"), x.F(n, "Value"));
					else LNX_LOG_INFO("[Blueprint] {0}", x.S(n, "Text"));
					x.Then(n);
				});
			RegisterMathNodes(r);
			RegisterEngineNodes(r);
			RegisterGameplayNodes(r);
			RegisterAINodes(r);
			RegisterSequenceNodes(r);
			RegisterNavigationNodes(r);
			RegisterNetworkNodes(r);
			RegisterRenderingNodes(r);
			RegisterWorldNodes(r);
			return r;
		}();
		return registry;
	}

	std::shared_ptr<NodeGraph> CreateDefault() {
		auto g = std::make_shared<NodeGraph>(&GetRegistry());
		g->AddNode("BP.OnStart", { 0.0f, 0.0f });
		const ID print = g->AddNode("BP.Print", { 260.0f, 0.0f })->NodeID;
		g->FindNode(print)->FindInput("Text")->StringValue = "Blueprint started";
		g->Connect(g->FindNodeByType("BP.OnStart")->FindOutput("Then")->PinID, g->FindNode(print)->FindInput("In")->PinID);
		g->AddNode("BP.OnUpdate", { 0.0f, 200.0f });
		return g;
	}

	// ============================================================================
	// ASSET
	// ============================================================================

	std::string BlueprintAsset::FileText() const {
		if (!Graph) return {};
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Blueprint" << YAML::Value << Name;
		out << YAML::Key << "Variables" << YAML::Value << YAML::BeginSeq;
		for (const Variable& v : Variables)
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << v.Name << YAML::Key << "Type" << YAML::Value << v.Type << YAML::Key << "Default" << YAML::Value << v.Default
				<< YAML::Key << "Exposed" << YAML::Value << v.Exposed << YAML::EndMap;
		out << YAML::EndSeq;
		out << YAML::Key << "Graph" << YAML::Value;
		Graph->Serialize(out);
		out << YAML::EndMap;
		return out.c_str();
	}

	bool BlueprintAsset::Save() const {
		if (!Graph) return false;
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path);
		if (!file) return false;
		file << FileText();
		return true;
	}

	Ref<BlueprintAsset> BlueprintAsset::Load(const std::filesystem::path& path) {
		YAML::Node data;
		try { data = YAML::LoadFile(path.string()); }
		catch (const std::exception& e) {
			LNX_LOG_ERROR("Blueprint: cannot load {0}: {1}", path.string(), e.what());
			return nullptr;
		}
		auto asset = CreateRef<BlueprintAsset>();
		asset->Path = path;
		asset->Name = path.stem().string();   // the one inside is old in a copied or renamed file
		for (const auto& v : data["Variables"])
			asset->Variables.push_back({ v["Name"].as<std::string>(""), v["Type"].as<std::string>("Float"), v["Default"].as<std::string>(""), v["Exposed"].as<bool>(false) });
		asset->Graph = std::make_shared<NodeGraph>(&GetRegistry());
		if (data["Graph"]) asset->Graph->Deserialize(data["Graph"]);
		// Older files: Get Variable had a number and a vector socket, without a type
		for (auto& n : asset->Graph->GetNodes()) {
			if (n.TypeName != "BP.GetVariable") continue;
			const Pin* value = n.FindOutput("Value");
			const Pin* vector = n.FindOutput("Vector");
			if (value && vector && Prop(n, "Type", "Float") == "Float" && asset->Graph->GetTargets(value->PinID).empty() && !asset->Graph->GetTargets(vector->PinID).empty())
				n.Properties["Type"] = "Vector";
		}
		std::error_code ec;
		asset->m_LoadedTime = std::filesystem::last_write_time(path, ec);
		return asset;
	}

	Ref<BlueprintAsset> BlueprintAsset::GetOrLoad(const std::filesystem::path& path) {
		static std::unordered_map<std::string, Ref<BlueprintAsset>> cache;
		const std::string key = std::filesystem::weakly_canonical(path).string();
		std::error_code ec;
		const auto time = std::filesystem::last_write_time(path, ec);
		auto it = cache.find(key);
		if (it != cache.end() && it->second && (ec || it->second->m_LoadedTime == time)) return it->second;
		auto asset = Load(path);
		if (asset) cache[key] = asset;
		return asset;
	}

	Ref<BlueprintAsset> BlueprintAsset::CreateNew(const std::filesystem::path& path) {
		auto asset = CreateRef<BlueprintAsset>();
		asset->Path = path;
		asset->Name = path.stem().string();
		asset->Graph = CreateDefault();
		asset->Save();
		std::error_code ec;
		asset->m_LoadedTime = std::filesystem::last_write_time(path, ec);
		return asset;
	}

	Value ParseValue(const std::string& type, const std::string& text) {
		Value v;
		if (type == "String") { v.S = text; return v; }
		if (type == "Entity") { v.Entity = std::strtoull(text.c_str(), nullptr, 10); return v; }
		if (type == "Bool") { v.V = glm::vec4(text == "1" || text == "true" ? 1.0f : 0.0f); return v; }
		// ("1 0 0" and "1, 0, 0")
		std::string numbers = text;
		std::replace(numbers.begin(), numbers.end(), ',', ' ');
		const int n = std::sscanf(numbers.c_str(), "%f %f %f %f", &v.V.x, &v.V.y, &v.V.z, &v.V.w);
		if (n == 1) v.V = glm::vec4(v.V.x);
		if (n == 3 && type == "Color") v.V.w = 1.0f;
		return v;
	}

	std::string FormatValue(PinType type, const Value& v, Scene* scene) {
		char b[160];
		switch (type) {
			case PinType::Bool: return v.V.x != 0.0f ? "true" : "false";
			case PinType::Int: snprintf(b, sizeof(b), "%d", static_cast<int>(std::round(v.V.x))); return b;
			case PinType::Vec2: snprintf(b, sizeof(b), "%.2f, %.2f", v.V.x, v.V.y); return b;
			case PinType::Vec3: snprintf(b, sizeof(b), "%.2f, %.2f, %.2f", v.V.x, v.V.y, v.V.z); return b;
			case PinType::Color: snprintf(b, sizeof(b), "%.2f, %.2f, %.2f, %.2f", v.V.x, v.V.y, v.V.z, v.V.w); return b;
			case PinType::String: return "\"" + (v.S.size() > 28 ? v.S.substr(0, 28) + "..." : v.S) + "\"";
			case PinType::Entity: {
				if (!v.Entity) return "none";
				Entity e = scene ? scene->GetEntityByUUID(UUID(v.Entity)) : Entity{};
				return e ? e.GetName() : "#" + std::to_string(v.Entity);
			}
			default: snprintf(b, sizeof(b), "%.4g", v.V.x); return b;
		}
	}

	// ============================================================================
	// INSTANCE
	// ============================================================================

	static std::vector<Instance*>& Running() { static std::vector<Instance*> list; return list; }

	Instance::Instance(Ref<BlueprintAsset> asset) : m_Asset(std::move(asset)) { Running().push_back(this); }
	Instance::~Instance() { std::erase(Running(), this); }

	std::vector<Instance*> Instance::FindRunning(const std::filesystem::path& path) {
		std::vector<Instance*> found;
		std::error_code ec;
		for (Instance* i : Running()) if (i->m_Asset && std::filesystem::equivalent(i->m_Asset->Path, path, ec)) found.push_back(i);
		return found;
	}

	Instance::Owner Instance::OwnerOf(ID node) {
		Index();
		auto it = m_Owners.find(node);
		return it != m_Owners.end() ? it->second : Owner{ m_Asset->Graph.get(), nullptr };
	}

	const Node* Instance::FindNode(ID node) { return m_Asset->Graph->FindNodeDeep(node); }

	void Instance::Index() {
		const NodeGraph* root = m_Asset->Graph.get();
		if (m_Indexed && m_IndexedVersion == root->GetVersion()) return;
		m_Indexed = true;
		m_IndexedVersion = root->GetVersion();
		m_Owners.clear();
		m_Events.clear();
		m_UsesCollisions = false;
		std::function<void(const NodeGraph&, const Node*)> visit = [&](const NodeGraph& g, const Node* group) {
			for (const Node& n : g.GetNodes()) {
				m_Owners[n.NodeID] = { &g, group };
				if (n.TypeName.rfind("BP.On", 0) == 0) m_Events.push_back(&n);
				if (n.TypeName == "BP.OnCollision" || n.TypeName == "BP.OnTrigger") m_UsesCollisions = true;
				if (n.IsGroup() && n.Subgraph) visit(*n.Subgraph, &n);
			}
		};
		visit(*root, nullptr);
	}

	bool Instance::UsesCollisions() { if (!m_Asset || !m_Asset->Graph) return false; Index(); return m_UsesCollisions; }

	void Instance::Fire(Scene* scene, Entity self, const Node& node, float deltaTime, const std::string& entered) {
		Exec x(scene, self, *this, deltaTime);
		x.Run(node, entered);
	}

	void Instance::Start(Scene* scene, Entity self) {
		if (!m_Asset || !m_Asset->Graph) return;
		Variables.clear(); Lists.clear(); Timers.clear(); Flags.clear(); Counters.clear(); Delays.clear(); Tweens.clear(); Outputs.clear(); RunTimes.clear(); FlowTimes.clear();
		Owner_ = self ? static_cast<uint64_t>(self.GetUUID()) : 0;
		for (const auto& v : m_Asset->Variables) Variables[v.Name] = ParseValue(v.Type, v.Default);
		if (self && self.HasComponent<BlueprintComponent>())
			for (const auto& [name, text] : self.GetComponent<BlueprintComponent>().Values)
				for (const auto& v : m_Asset->Variables) if (v.Name == name) Variables[name] = ParseValue(v.Type, text);
		Index();
		const auto events = m_Events;
		for (const Node* n : events) if (n->TypeName == "BP.OnStart") Fire(scene, self, *n, 0.0f);
	}

	void Instance::Stop(Scene* scene, Entity self) {
		if (!m_Asset || !m_Asset->Graph) return;
		Index();
		const auto events = m_Events;
		for (const Node* n : events) if (n->TypeName == "BP.OnEnd") Fire(scene, self, *n, 0.0f);
	}

	void Instance::FireCustom(Scene* scene, Entity self, const std::string& name, const Value& value, Entity sender) {
		static int s_Depth = 0;   // events that call each other
		if (!m_Asset || !m_Asset->Graph || s_Depth > 24) return;
		s_Depth++;
		Index();
		const auto events = m_Events;
		for (const Node* n : events) {
			if (n->TypeName != "BP.OnCustomEvent" || Prop(*n, "Name") != name) continue;
			Exec x(scene, self, *this, 0.0f);
			x.Set(*n, "Value", value);
			x.Set(*n, "Vector", value);
			x.SetS(*n, "Text", value.S);
			x.SetE(*n, "Sender", sender);
			x.Run(*n, "");
		}
		s_Depth--;
	}

	void Instance::FireEvent(Scene* scene, Entity self, const GameEvent& event) {
		using Kind = GameEvent::Kind;
		if (!m_Asset || !m_Asset->Graph || event.What == Kind::Message) return;
		Index();
		const bool trigger = event.What == Kind::TriggerEnter || event.What == Kind::TriggerExit;
		const bool touch = trigger || event.What == Kind::CollisionEnter || event.What == Kind::CollisionExit;
		const bool begins = event.What == Kind::CollisionEnter || event.What == Kind::TriggerEnter;
		Entity other = event.Other;
		const auto events = m_Events;
		for (const Node* n : events) {
			const char* entered = nullptr;
			if (n->TypeName == "BP.OnCollision" && touch) entered = begins ? "Begin" : "End";
			else if (n->TypeName == "BP.OnTrigger" && trigger) entered = begins ? "Enter" : "Exit";
			else if (n->TypeName == "BP.OnInteract" && event.What == Kind::Interact) entered = "Then";
			else if (n->TypeName == "BP.OnInteractFocus" && (event.What == Kind::InteractFocus || event.What == Kind::InteractUnfocus)) entered = event.What == Kind::InteractFocus ? "Focused" : "Unfocused";
			else if (n->TypeName == "BP.OnBehaviorTask" && (event.What == Kind::TaskStart || event.What == Kind::TaskStop) && (Prop(*n, "Name").empty() || Prop(*n, "Name") == event.Name))
				entered = event.What == Kind::TaskStart ? "Started" : "Stopped";
			else if (n->TypeName == "BP.OnSequenceFinished" && event.What == Kind::SequenceEnd && (Prop(*n, "Name").empty() || Prop(*n, "Name") == event.Name)) entered = "Then";
			else if (n->TypeName == "BP.OnPerceived" && event.What == Kind::Perceived && (Prop(*n, "Sense").empty() || Prop(*n, "Sense") == "Any" || Prop(*n, "Sense") == event.Name)) entered = "Then";
			else if (n->TypeName == "BP.OnForgotten" && event.What == Kind::Forgotten) entered = "Then";
			else if (event.What >= Kind::NetworkMessage) {
				if (n->TypeName == "BP.OnNetworkEvent" && event.What == Kind::NetworkMessage && (Prop(*n, "Name").empty() || Prop(*n, "Name") == event.Name)) entered = "Then";
				else if (n->TypeName == "BP.OnPlayerJoined" && event.What == Kind::PlayerJoined) entered = "Then";
				else if (n->TypeName == "BP.OnPlayerLeft" && event.What == Kind::PlayerLeft) entered = "Then";
				else if (n->TypeName == "BP.OnLobbyChanged" && event.What == Kind::PlayerUpdated) entered = "Then";
				else if (n->TypeName == "BP.OnNetworkStatus" && event.What == Kind::NetworkStatus && (Prop(*n, "Status").empty() || Prop(*n, "Status") == "Any" || Prop(*n, "Status") == event.Name)) entered = "Then";
				if (!entered) continue;
				Exec x(scene, self, *this, 0.0f);
				const bool message = event.What == Kind::NetworkMessage, status = event.What == Kind::NetworkStatus;
				x.SetS(*n, status ? "Status" : "Name", event.Name);
				x.SetS(*n, status ? "Reason" : "Text", event.Text);
				x.SetF(*n, message ? "Value" : "Player", event.Value.x);
				x.SetF(*n, "Sender", event.Value.y);
				x.Run(*n, entered);
				continue;
			}
			if (!entered) continue;
			Exec x(scene, self, *this, 0.0f);
			x.SetE(*n, touch ? "Other" : "Who", other);
			x.SetS(*n, event.What == Kind::SequenceEnd ? "Name" : event.What == Kind::Perceived ? "Sense" : "Task", event.Name);
			if (event.What == Kind::Perceived || event.What == Kind::Forgotten) x.SetV(*n, "Where", event.Point);
			if (touch) {
				x.SetV(*n, "Point", event.Point);
				x.SetV(*n, "Normal", event.Normal);
				x.SetS(*n, "Other Name", other && other.HasComponent<TagComponent>() ? other.GetComponent<TagComponent>().Tag : std::string());
			}
			x.Run(*n, entered);
		}
	}

	namespace {
		// Event nodes that something fires (FireEvent, Fire): the rest check their own condition every frame
		bool FiredByEvents(const std::string& type) {
			static const std::unordered_set<std::string> fired = {
				"BP.OnStart", "BP.OnEnd", "BP.OnCustomEvent", "BP.OnCollision", "BP.OnTrigger", "BP.OnInteract", "BP.OnInteractFocus",
				"BP.OnBehaviorTask", "BP.OnSequenceFinished", "BP.OnPerceived", "BP.OnForgotten",
				"BP.OnNetworkEvent", "BP.OnPlayerJoined", "BP.OnPlayerLeft", "BP.OnNetworkStatus", "BP.OnLobbyChanged" };
			return fired.count(type) > 0;
		}
	}

	void Instance::Update(Scene* scene, Entity self, float dt) {
		if (!m_Asset || !m_Asset->Graph) return;
		Variables["__time"].V.x += dt;
		Index();

		const auto events = m_Events;
		for (const Node* event : events) {
			const Node& n = *event;
			if (n.TypeName == "BP.OnUpdate") Fire(scene, self, n, dt);
			else if (n.TypeName == "BP.OnKeyPressed" || n.TypeName == "BP.OnKeyReleased") {
				const bool down = KeyDown(KeyCodeOf(n));
				bool& was = Flags[n.NodeID];
				const bool fire = n.TypeName == "BP.OnKeyPressed" ? (down && !was) : (!down && was);
				was = down;
				if (fire) Fire(scene, self, n, dt);
			}
			else if (n.TypeName == "BP.OnTimer") {
				Exec x(scene, self, *this, dt);
				const float interval = std::max(0.01f, x.F(n, "Interval"));
				float& t = Timers[n.NodeID];
				t += dt;
				if (t >= interval) { t -= interval; Fire(scene, self, n, dt); }
			}
			else if (!FiredByEvents(n.TypeName)) {
				// The rest check their own condition every frame
				Fire(scene, self, n, dt, "__poll");
			}
		}

		// Tweens
		if (!Tweens.empty()) {
			const auto running = Tweens;   // (a node can start or stop others)
			for (const auto& [id, state] : running) if (const Node* n = FindNode(id)) Fire(scene, self, *n, dt, "__tick");
		}
		// Latent Delay nodes
		if (!Delays.empty()) {
			std::vector<PendingDelay> ready;
			for (auto it = Delays.begin(); it != Delays.end();) {
				it->Remaining -= dt;
				if (it->Remaining <= 0.0f) { ready.push_back(*it); it = Delays.erase(it); }
				else ++it;
			}
			for (const auto& d : ready) if (const Node* n = FindNode(d.Node)) Fire(scene, self, *n, dt, d.Entered);
		}
	}

} // namespace Lunex::Blueprint
