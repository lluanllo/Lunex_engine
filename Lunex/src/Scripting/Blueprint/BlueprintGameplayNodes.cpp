#include "stpch.h"
#include "BlueprintExec.h"

#include "Gameplay/DebugDraw.h"
#include "Gameplay/GameEvents.h"
#include "Gameplay/GameplayTags.h"
#include "Gameplay/Interaction.h"
#include "Physics/PhysicsQuery.h"

// Blueprint nodes about the game around the entity: triggers, casts and overlaps with filters, collision
// layers, gameplay tags, interaction and debug drawing

namespace Lunex::Blueprint::Detail {

	namespace {
		using PhysicsQuery::Shape;

		glm::quat Rotation(const glm::vec3& degrees) { return glm::quat(glm::radians(degrees)); }

		void AddFilterPins(Node& n) {
			n.Inputs.push_back(Str("Layers"));
			n.Inputs.push_back(Str("Tag"));
			n.Inputs.push_back(P("Ignore Self", PinType::Bool, glm::vec4(1.0f)));
			n.Inputs.push_back(P("Triggers", PinType::Bool));
			n.Inputs.push_back(PF("Draw", 0.0f, 0.0f, 10.0f));
		}

		PhysicsQuery::Filter FilterOf(Exec& x, const Node& n) {
			PhysicsQuery::Filter f;
			f.Layers = PhysicsLayers::MaskOf(x.S(n, "Layers"));
			f.Tag = x.S(n, "Tag");
			if (x.B(n, "Ignore Self")) f.Ignore = x.Self;
			f.Triggers = x.B(n, "Triggers");
			f.Draw = x.F(n, "Draw");
			return f;
		}

		const std::vector<std::string>& ShapeNames() { static const std::vector<std::string> names = { "Ray", "Sphere", "Box", "Capsule" }; return names; }

		Shape ShapeOf(Exec& x, const Node& n) {
			const std::string kind = Prop(n, "Shape", "Sphere");
			const glm::vec3 size = x.V3(n, "Size");
			if (kind == "Box") return Shape::Box(size, Rotation(x.V3(n, "Rotation")));
			if (kind == "Capsule") return Shape::Capsule(size.x, size.y, Rotation(x.V3(n, "Rotation")));
			return kind == "Ray" ? Shape{} : Shape::Sphere(size.x);
		}

		void SetHit(Exec& x, const Node& n, const PhysicsQuery::Hit& hit) {
			x.SetE(n, "Entity", hit.Target);
			x.SetV(n, "Point", hit.Point);
			x.SetV(n, "Normal", hit.Normal);
			x.SetF(n, "Hit Distance", hit.Distance);
		}

		// Runs "Each" once for every one of them, then "Completed"
		template<typename Items, typename Fn>
		void ForEach(Exec& x, const Node& n, const Items& items, Fn set) {
			x.SetF(n, "Count", static_cast<float>(items.size()));
			x.Break = false;
			for (const auto& item : items) {
				if (x.Budget <= 0 || x.Break) break;
				set(item);
				x.Then(n, "Each");
			}
			x.Break = false;
			x.Then(n, "Completed");
		}

		constexpr const char* kSizeHelp = "Size: Sphere, radius in X. Box, half of each side. Capsule, radius in X and height in Y. "
			"Layers and Tag: several separated by commas, empty for all. Draw: seconds that the query stays on screen";
	}

	void RegisterGameplayNodes(NodeRegistry& r) {
		auto def = [&](const char* type, const char* title, const char* category, float width, std::function<void(Node&)> build, RunFn run) -> NodeTypeInfo& {
			return Define(r, type, title, category, width, std::move(build), std::move(run));
		};
		auto action = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefineAction(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};
		auto pure = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefinePure(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};

		// ================ EVENTS ================
		def("BP.OnTrigger", "On Trigger", "Events", 170.0f,
			[](Node& n) { n.Outputs = { FlowOut("Enter"), FlowOut("Exit"), P("Other", PinType::Entity), P("Other Name", PinType::String) }; },
			[](Exec& x, const Node& n, const std::string& entered) { x.Then(n, entered == "Exit" ? "Exit" : "Enter"); }).Description = "Something enters or leaves a trigger (Rigidbody 3D > Is Trigger); on both of them";
		def("BP.OnInteract", "On Interact", "Events", 170.0f,
			[](Node& n) { n.Outputs = { FlowOut(), P("Who", PinType::Entity) }; },
			[](Exec& x, const Node& n, const std::string&) { x.Then(n); }).Description = "Somebody used this entity (it has an Interactable)";
		def("BP.OnInteractFocus", "On Interact Focus", "Events", 180.0f,
			[](Node& n) { n.Outputs = { FlowOut("Focused"), FlowOut("Unfocused"), P("Who", PinType::Entity) }; },
			[](Exec& x, const Node& n, const std::string& entered) { x.Then(n, entered == "Unfocused" ? "Unfocused" : "Focused"); }).Description = "This entity becomes, or stops being, the one that the player would use";

		// ================ PHYSICS ================
		NodeTypeInfo& cast = def("BP.ShapeCast", "Shape Cast", "Physics", 210.0f,
			[](Node& n) {
				n.Inputs = { FlowIn(), P("From", PinType::Vec3), P("Direction", PinType::Vec3, glm::vec4(0, 0, -1, 0)), PF("Distance", 10.0f), P("Size", PinType::Vec3, glm::vec4(0.5f)), P("Rotation", PinType::Vec3) };
				AddFilterPins(n);
				n.Outputs = { FlowOut("Hit"), FlowOut("Miss"), P("Entity", PinType::Entity), P("Point", PinType::Vec3), P("Normal", PinType::Vec3), P("Hit Distance", PinType::Float) };
				n.Properties["Shape"] = "Sphere";
			},
			[](Exec& x, const Node& n, const std::string&) {
				const auto hits = PhysicsQuery::Cast(*x.SceneRef, ShapeOf(x, n), x.V3(n, "From"), x.V3(n, "Direction"), x.F(n, "Distance"), FilterOf(x, n));
				if (hits.empty()) { x.SetE(n, "Entity", {}); x.Then(n, "Miss"); return; }
				SetHit(x, n, hits[0]);
				x.Then(n, "Hit");
			});
		cast.Enums = { { "Shape", ShapeNames() } };
		cast.Description = std::string("The first thing that a ray or a moving shape meets. ") + kSizeHelp;

		NodeTypeInfo& castAll = def("BP.ShapeCastAll", "Shape Cast All", "Physics", 210.0f,
			[](Node& n) {
				n.Inputs = { FlowIn(), P("From", PinType::Vec3), P("Direction", PinType::Vec3, glm::vec4(0, 0, -1, 0)), PF("Distance", 10.0f), P("Size", PinType::Vec3, glm::vec4(0.5f)), P("Rotation", PinType::Vec3) };
				AddFilterPins(n);
				n.Outputs = { FlowOut("Each"), FlowOut("Completed"), P("Entity", PinType::Entity), P("Point", PinType::Vec3), P("Normal", PinType::Vec3), P("Hit Distance", PinType::Float), P("Count", PinType::Float) };
				n.Properties["Shape"] = "Ray";
			},
			[](Exec& x, const Node& n, const std::string&) {
				ForEach(x, n, PhysicsQuery::Cast(*x.SceneRef, ShapeOf(x, n), x.V3(n, "From"), x.V3(n, "Direction"), x.F(n, "Distance"), FilterOf(x, n), true),
					[&](const PhysicsQuery::Hit& hit) { SetHit(x, n, hit); });
			});
		castAll.Enums = { { "Shape", ShapeNames() } };
		castAll.Description = std::string("Everything on the way, the closest first. ") + kSizeHelp;

		NodeTypeInfo& overlap = def("BP.Overlap", "Overlap", "Physics", 210.0f,
			[](Node& n) {
				n.Inputs = { FlowIn(), P("Center", PinType::Vec3), P("Size", PinType::Vec3, glm::vec4(2.0f)), P("Rotation", PinType::Vec3) };
				AddFilterPins(n);
				n.Outputs = { FlowOut("Each"), FlowOut("Completed"), P("Entity", PinType::Entity), P("Point", PinType::Vec3), P("Count", PinType::Float) };
				n.Properties["Shape"] = "Sphere";
			},
			[](Exec& x, const Node& n, const std::string&) {
				ForEach(x, n, PhysicsQuery::Overlap(*x.SceneRef, ShapeOf(x, n), x.V3(n, "Center"), FilterOf(x, n)),
					[&](const PhysicsQuery::Hit& hit) { x.SetE(n, "Entity", hit.Target); x.SetV(n, "Point", hit.Point); });
			});
		overlap.Enums = { { "Shape", { "Sphere", "Box", "Capsule" } } };
		overlap.Description = std::string("Everything inside a shape (an explosion, an area of sight). ") + kSizeHelp;

		action("BP.SetLayer", "Set Collision Layer", "Physics", 190.0f, { Target(), Str("Layer", "Default") }, {},
			[](Exec& x, const Node& n) { PhysicsLayers::Set(x.E(n), PhysicsLayers::Find(x.S(n, "Layer"))); }).Description = "Of its Rigidbody 3D or Character Controller. The names are in Project Settings > Physics";
		pure("BP.GetLayer", "Get Collision Layer", "Physics", 190.0f, { Target() }, { P("Layer", PinType::String) },
			[](Exec& x, const Node& n) { x.SetS(n, "Layer", PhysicsLayers::Name(PhysicsLayers::Of(x.E(n)))); });

		// ================ GAMEPLAY TAGS ================
		pure("BP.HasGameplayTag", "Has Gameplay Tag", "Gameplay", 180.0f, { Target(), Str("Tag", "Enemy") }, { P("Has", PinType::Bool) },
			[](Exec& x, const Node& n) { x.SetB(n, "Has", GameplayTags::Has(x.E(n), x.S(n, "Tag"))); }).Description = "\"Enemy\" is also true for \"Enemy.Flying\". Several separated by commas: any of them";
		action("BP.AddGameplayTag", "Add Gameplay Tag", "Gameplay", 180.0f, { Target(), Str("Tag", "Stunned") }, {}, [](Exec& x, const Node& n) { GameplayTags::Add(x.E(n), x.S(n, "Tag")); });
		action("BP.RemoveGameplayTag", "Remove Gameplay Tag", "Gameplay", 190.0f, { Target(), Str("Tag", "Stunned") }, {}, [](Exec& x, const Node& n) { GameplayTags::Remove(x.E(n), x.S(n, "Tag")); });
		def("BP.ForEachTagged", "For Each With Tag", "Gameplay", 180.0f,
			[](Node& n) { n.Inputs = { FlowIn(), Str("Tag", "Enemy") }; n.Outputs = { FlowOut("Each"), FlowOut("Completed"), P("Entity", PinType::Entity), P("Count", PinType::Float) }; },
			[](Exec& x, const Node& n, const std::string&) {
				ForEach(x, n, GameplayTags::Find(*x.SceneRef, x.S(n, "Tag")), [&](Entity e) { x.SetE(n, "Entity", x.SceneRef->IsEntityValid(e) ? e : Entity{}); });
			});
		pure("BP.NearestTagged", "Nearest With Tag", "Gameplay", 180.0f, { Target(), Str("Tag", "Enemy"), PF("Radius", 0.0f) }, { P("Entity", PinType::Entity), P("Found", PinType::Bool), P("Distance", PinType::Float) },
			[](Exec& x, const Node& n) {
				Entity from = x.E(n);
				if (!from) { x.SetE(n, "Entity", {}); x.SetB(n, "Found", false); return; }
				const glm::vec3 at = glm::vec3(x.SceneRef->GetWorldTransform(from)[3]);
				Entity e = GameplayTags::Nearest(*x.SceneRef, x.S(n, "Tag"), at, x.F(n, "Radius"), from);
				x.SetE(n, "Entity", e);
				x.SetB(n, "Found", static_cast<bool>(e));
				x.SetF(n, "Distance", e ? glm::distance(at, glm::vec3(x.SceneRef->GetWorldTransform(e)[3])) : 0.0f);
			}).Description = "The closest entity to the target with that tag. Radius 0: however far";

		// ================ INTERACTION ================
		pure("BP.GetInteractFocus", "Get Interact Focus", "Gameplay", 180.0f, { Target() }, { P("Entity", PinType::Entity), P("Found", PinType::Bool), P("Progress", PinType::Float) },
			[](Exec& x, const Node& n) {
				const auto* c = Get<InteractorComponent>(x.E(n));
				Entity e = c && c->Focused ? x.SceneRef->GetEntityByUUID(UUID(c->Focused)) : Entity{};
				x.SetE(n, "Entity", e);
				x.SetB(n, "Found", static_cast<bool>(e));
				x.SetF(n, "Progress", c ? c->Progress : 0.0f);
			}).Description = "What an Interactor would use now";
		action("BP.InteractWith", "Interact With", "Gameplay", 170.0f, { Target(), P("With", PinType::Entity) }, { P("Done", PinType::Bool) },
			[](Exec& x, const Node& n) { x.SetB(n, "Done", Interaction::Use(*x.SceneRef, x.E(n), x.E(n, "With"))); }).Description = "The target uses an Interactable now, whatever the distance";
		action("BP.SetInteractable", "Set Interactable", "Gameplay", 170.0f, { Target(), P("Enabled", PinType::Bool, glm::vec4(1.0f)), Str("Prompt") }, {},
			[](Exec& x, const Node& n) {
				if (auto* c = Get<InteractableComponent>(x.E(n))) { c->Enabled = x.B(n, "Enabled"); if (const std::string prompt = x.S(n, "Prompt"); !prompt.empty()) c->Prompt = prompt; }
			}).Description = "Prompt empty: the one it has";

		// ================ DEBUG ================
		const Pin color = P("Color", PinType::Color, glm::vec4(1.0f, 0.85f, 0.2f, 1.0f)), seconds = PF("Seconds", 0.0f, 0.0f, 60.0f);
		action("BP.DebugLine", "Draw Debug Line", "Debug", 180.0f, { P("From", PinType::Vec3), P("To", PinType::Vec3), P("Arrow", PinType::Bool), color, seconds }, {},
			[](Exec& x, const Node& n) { (x.B(n, "Arrow") ? DebugDraw::Arrow : DebugDraw::Line)(x.V3(n, "From"), x.V3(n, "To"), glm::vec3(x.C(n, "Color")), x.F(n, "Seconds")); }).Description = "Over the game while playing. Seconds 0: this frame only";
		action("BP.DebugSphere", "Draw Debug Sphere", "Debug", 180.0f, { P("Center", PinType::Vec3), PF("Radius", 0.5f), color, seconds }, {},
			[](Exec& x, const Node& n) { DebugDraw::Sphere(x.V3(n, "Center"), x.F(n, "Radius"), glm::vec3(x.C(n, "Color")), x.F(n, "Seconds")); });
		action("BP.DebugBox", "Draw Debug Box", "Debug", 180.0f, { P("Center", PinType::Vec3), P("Half Size", PinType::Vec3, glm::vec4(0.5f)), P("Rotation", PinType::Vec3), color, seconds }, {},
			[](Exec& x, const Node& n) { DebugDraw::Box(x.V3(n, "Center"), x.V3(n, "Half Size"), Rotation(x.V3(n, "Rotation")), glm::vec3(x.C(n, "Color")), x.F(n, "Seconds")); });
		action("BP.DebugText", "Draw Debug Text", "Debug", 180.0f, { P("At", PinType::Vec3), Str("Text", "Text"), color, seconds }, {},
			[](Exec& x, const Node& n) { DebugDraw::Text(x.V3(n, "At"), x.S(n, "Text"), glm::vec3(x.C(n, "Color")), x.F(n, "Seconds")); });
	}

}
