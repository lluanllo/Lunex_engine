#include "stpch.h"
#include "DestructionSystem.h"

#include "Asset/Prefab.h"
#include "Gameplay/GameEvents.h"
#include "Physics/Destruction/FracturePattern.h"
#include "Physics/Destruction/PieceGraph.h"
#include "Physics/BodyOwner.h"
#include "Physics/Physics.h"
#include "Physics/PhysicsLayers.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex {

	namespace {
		constexpr float kClosingSpeed = 0.6f;       // m/s: slower than this is leaning, not hitting
		constexpr float kSlow = 0.5f, kSlowTurn = 1.0f;   // m/s and radians/s: hardly moves
		constexpr float kDamping = 0.02f, kTurnDamping = 0.1f;
		constexpr float kFade = 0.6f;               // seconds a piece takes to vanish
		constexpr float kFarBelow = 200.0f;         // metres under where it was: out of the world

		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		btTransform Bt(const glm::vec3& p, const glm::quat& q) { return btTransform( btQuaternion(q.x, q.y, q.z, q.w), Bt(p) ); }
		glm::mat4 Glm(const btTransform& t) {
			const btQuaternion q = t.getRotation();
			return glm::translate(glm::mat4(1.0f), Glm(t.getOrigin())) * glm::mat4_cast(glm::quat(q.w(), q.x(), q.y(), q.z()));
		}

		// Pieces that are one body
		struct Group {
			std::vector<int> Pieces;
			glm::vec3 Center{ 0.0f };            // of its mass, in the space of the object
			bool Fixed = false;
			std::unique_ptr<btCompoundShape> Shape;   // null: a single piece, the shape of the pattern
			std::unique_ptr<btDefaultMotionState> Motion;
			std::unique_ptr<btRigidBody> Body;
			float Still = 0.0f, Stays = 0.0f;    // seconds lying, and those it will be left there
			float Slow = 0.0f, Watched = 0.0f;   // seconds in the same place, and since that was looked at
			btTransform Checked = btTransform::getIdentity();
			float Fade = -1.0f;                  // >= 0: vanishing
			btTransform Drawn = btTransform::getIdentity();
		};

		glm::mat4 Rigid(const TransformComponent& pose) { return glm::translate(glm::mat4(1.0f), pose.Translation) * glm::mat4_cast(glm::quat(pose.Rotation)); }
	}

	struct DestructionRuntime {
		std::shared_ptr<FracturePattern> Pattern;
		PieceGraph Graph;
		bool HasGraph = false;
		bool Open = false;                 // its own bodies stand for the object
		bool Apart = false;                // something separated: drawn in pieces
		bool Moves = false;                // it was a dynamic body
		bool Weigh = false;                // links were cut: the weight goes another way now
		bool Changed = true;
		bool Damaged = false;              // some link was cut
		glm::vec3 LastPoint{ 0.0f }, LastImpulse{ 0.0f };
		float LastRadius = 0.0f;
		float Density = 0.0f;
		float Bears = 0.0f;                // Pa each link carries; 0: anything
		int Layer = 0;
		float Friction = 0.7f, Restitution = 0.1f;
		glm::mat4 Rest{ 1.0f };            // the space of the pieces when it broke
		glm::vec3 Scale{ 1.0f };
		std::vector<uint8_t> Anchored;
		std::vector<std::unique_ptr<Group>> Groups;   // (null: retired). By the user index 2 of its body
		std::vector<int> GroupOf;                     // of each piece; -1: gone
		int Main = -1;                     // the group that the entity follows
		std::shared_ptr<MeshPieces> Drawn;
		float Exploded = -1.0f;            // how far apart `Drawn` shows them (editing)
		float SinceEffect = 1000.0f;
		float Calm = 0.0f;                 // seconds since almost all of it lies still

		void Remove(btDiscreteDynamicsWorld& world, std::unique_ptr<Group>& group, std::vector<const btRigidBody*>* gone) {
			if (!group) return;
			if (group->Body) {
				if (gone) gone->push_back(group->Body.get());
				world.removeRigidBody(group->Body.get());
			}
			group.reset();
		}
		void Close(btDiscreteDynamicsWorld* world) {
			for (auto& group : Groups) {
				if (world) Remove(*world, group, nullptr);
				else group.reset();
			}
			Groups.clear();
			Open = Apart = false;
			Drawn.reset();
		}
		void NeedGraph() {
			if (HasGraph) return;
			Pattern->Wait();
			Graph = PieceGraph(Pattern->Fracture());
			HasGraph = true;
		}
		bool IsCurrent(const FracturePattern::Key& key) const { return Pattern && Pattern->GetKey() == key; }
	};

	struct DestructionSystem::Contact {
		glm::vec3 Point{ 0.0f };           // in the world
		glm::vec3 Impulse{ 0.0f };         // on the object
		int GroupIndex = -1, Piece = -1;   // -1: the nearest one
		btRigidBody* Own = nullptr;        // its body, and what hit it
		btRigidBody* Other = nullptr;
		Speed OwnBefore, OtherBefore;
		float Radius = 0.0f;               // > 0: an explosion, and Impulse.x is for each square metre
		bool Everything = false;
	};

	// ========================================================================
	// LIFE
	// ========================================================================

	void DestructionSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		if (m_Context->Registry) m_Context->Registry->on_destroy<DestructibleComponent>().connect<&DestructionSystem::OnRemoved>(this);
	}

	void DestructionSystem::OnDetach() {
		OnRuntimeStop();
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<DestructibleComponent>().disconnect<&DestructionSystem::OnRemoved>(this);
		m_Context = nullptr;
		m_Patterns.clear();
	}

	btDiscreteDynamicsWorld* DestructionSystem::World() const {
		if (!m_Running) return nullptr;
		PhysicsWorld* world = PhysicsCore::Get().GetWorld();
		return world ? world->GetDynamicsWorld() : nullptr;
	}

	void DestructionSystem::OnRemoved(entt::registry& registry, entt::entity e) {
		auto& component = registry.get<DestructibleComponent>(e);
		if (component.Runtime) component.Runtime->Close(World());
		if (auto* mesh = registry.try_get<MeshComponent>(e)) mesh->Pieces.reset();
	}

	PreloadStep DestructionSystem::OnPreload() {
		bool waiting = false;
		for (auto e : m_Context->Registry->view<DestructibleComponent>()) {
			const DestructionRuntime* rt = Prepare(e, m_Context->Registry->get<DestructibleComponent>(e));
			waiting |= rt && !rt->Pattern->Ready();
		}
		return waiting ? PreloadStep::Waiting : PreloadStep::Done;
	}

	void DestructionSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !IsPhysicsActiveInMode(mode)) return;
		auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>();
		if (!physics) return;
		physics->EnsureStarted(mode);
		physics->AddTick(this);
		m_Running = true;
		auto view = m_Context->Registry->view<DestructibleComponent>();
		for (auto e : view) Prepare(e, view.get<DestructibleComponent>(e));   // (all of them at once)
	}

	void DestructionSystem::OnRuntimeStop() {
		if (!m_Running) return;
		// (the world is gone already when the physics system stopped first: WorldClosing took the bodies out)
		if (btDiscreteDynamicsWorld* world = World()) WorldClosing(*world);
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->RemoveTick(this);
		m_Running = false;
		m_Events.clear();
		m_Before.clear();
	}

	void DestructionSystem::WorldClosing(btDiscreteDynamicsWorld& world) {
		if (!m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<DestructibleComponent>()) {
			auto& component = m_Context->Registry->get<DestructibleComponent>(e);
			if (component.Runtime) component.Runtime->Close(&world);
			component.Runtime.reset();
			if (auto* mesh = m_Context->Registry->try_get<MeshComponent>(e)) mesh->Pieces.reset();
		}
	}

	DestructionRuntime* DestructionSystem::Prepare(entt::entity e, DestructibleComponent& component) {
		auto* mesh = m_Context->Registry->try_get<MeshComponent>(e);
		if (!mesh || !mesh->MeshModel || mesh->MeshModel->GetMeshes().empty()) return nullptr;
		if (component.Runtime && (component.Runtime->Open || component.Runtime->HasGraph)) return component.Runtime.get();   // (already hit: the pieces it has)
		FracturePattern::Key key{ mesh->MeshModel, m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene }).Scale, component.Settings() };
		if (component.Runtime && component.Runtime->IsCurrent(key)) return component.Runtime.get();

		std::shared_ptr<FracturePattern> pattern;
		std::erase_if(m_Patterns, [](const auto& p) { return p.expired(); });
		for (const auto& made : m_Patterns)
			if (auto p = made.lock(); p && p->GetKey() == key) pattern = p;
		if (!pattern) {
			// (editing, a slider asks for a new one every frame: one at a time)
			if (!m_Running && component.Runtime && !component.Runtime->Pattern->Ready()) return component.Runtime.get();
			pattern = std::make_shared<FracturePattern>(std::move(key));
			m_Patterns.push_back(pattern);
		}
		auto runtime = std::make_shared<DestructionRuntime>();
		runtime->Pattern = std::move(pattern);
		component.Runtime = std::move(runtime);
		return component.Runtime.get();
	}

	// ========================================================================
	// EVERY FRAME
	// ========================================================================

	void DestructionSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		const bool playing = m_Running && IsPhysicsActiveInMode(mode);
		btDiscreteDynamicsWorld* world = playing ? World() : nullptr;
		bool warmed = false;

		for (auto e : registry.view<DestructibleComponent>()) {
			auto& component = registry.get<DestructibleComponent>(e);
			if (!world) { Preview(e, component); continue; }
			DestructionRuntime* rt = Prepare(e, component);
			if (!rt) continue;
			rt->SinceEffect += ts;
			// The meshes of its pieces, before the hit that needs them: one object in each frame
			if (!warmed && rt->Pattern->Ready() && !rt->Pattern->HasModel()) { rt->Pattern->PiecesModel(); warmed = true; }
			// Without a body of its own its pieces are its collider, from the first moment
			if (!rt->Open && !registry.all_of<Rigidbody3DComponent>(e) && rt->Pattern->Ready()) Open(e, component, *world);
			if (rt->Open) { Retire(component, *world, ts); Show(e, component, false); }
		}

		std::vector<Event> events;
		events.swap(m_Events);
		Scene& scene = *m_Context->OwningScene;
		for (const Event& event : events) {
			if (!event.Effect.empty()) Prefab::Spawn(scene, event.Effect, event.Point);
			if (!registry.valid(event.Of)) continue;
			GameEvent told;
			told.What = GameEvent::Kind::Message;
			told.Name = "Broken";
			told.Value.x = static_cast<float>(event.Loosened);
			told.Point = event.Point;
			GameEvents::Send(scene, { event.Of, &scene }, told);
		}
	}

	// The scene that is being edited: the pieces it will have, for who looks at them
	void DestructionSystem::Preview(entt::entity e, DestructibleComponent& component) {
		auto* mesh = m_Context->Registry->try_get<MeshComponent>(e);
		const bool wanted = component.Inspected || component.Explode > 0.0f;
		component.Inspected = false;
		if (!mesh || !wanted) {
			if (mesh) mesh->Pieces.reset();
			return;
		}
		DestructionRuntime* rt = Prepare(e, component);
		if (!rt || !rt->Pattern->Ready()) return;
		if (component.Explode <= 0.0f || rt->Pattern->Fracture().Pieces.empty()) { mesh->Pieces.reset(); return; }
		const TransformComponent pose = m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene });
		rt->Rest = Rigid(pose);
		rt->Scale = pose.Scale;
		if (!rt->Drawn) rt->Drawn = std::make_shared<MeshPieces>();
		const auto& pieces = rt->Pattern->Fracture().Pieces;
		glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
		for (const auto& piece : pieces) { lo = glm::min(lo, piece.Min); hi = glm::max(hi, piece.Max); }
		const glm::vec3 middle = (lo + hi) * 0.5f;
		MeshPieces& drawn = *rt->Drawn;
		drawn.Palette.resize(pieces.size());
		const glm::mat4 scale = glm::scale(glm::mat4(1.0f), rt->Scale);
		for (size_t i = 0; i < pieces.size(); i++)
			drawn.Palette[i] = glm::translate(glm::mat4(1.0f), (pieces[i].Center - middle) * component.Explode) * scale;
		const glm::vec3 grown = (hi - lo) * (0.5f * (1.0f + component.Explode));
		drawn.Transform = rt->Rest;
		Mesh::TransformAABB(rt->Rest, middle - grown, middle + grown, drawn.Min, drawn.Max);
		if (rt->Exploded != component.Explode) { rt->Exploded = component.Explode; drawn.Version++; }
		rt->Changed = false;
		Show(e, component, true);
	}

	// Gives the mesh its pieces: which model, with which materials
	void DestructionSystem::Show(entt::entity e, DestructibleComponent& component, bool preview) {
		DestructionRuntime& rt = *component.Runtime;
		auto* mesh = m_Context->Registry->try_get<MeshComponent>(e);
		if (!mesh) return;
		if (!preview) {
			if (!rt.Apart) return;
			if (!rt.Drawn) rt.Drawn = std::make_shared<MeshPieces>();
			MeshPieces& drawn = *rt.Drawn;
			if (rt.Moves && rt.Main >= 0 && rt.Groups[rt.Main]) {
				// The entity goes with its largest part
				const Group& main = *rt.Groups[rt.Main];
				btTransform at;
				main.Motion->getWorldTransform(at);
				const btQuaternion q = at.getRotation();
				const btVector3 origin = at * Bt(-main.Center);
				m_Context->OwningScene->SetWorldPose({ e, m_Context->OwningScene }, Glm(origin), glm::quat(q.w(), q.x(), q.y(), q.z()));
				rt.Rest = Glm(btTransform(q, origin));
			}
			bool moved = rt.Changed;
			for (auto& group : rt.Groups) {
				if (!group) continue;
				btTransform at;
				group->Motion->getWorldTransform(at);
				if (group->Fade >= 0.0f || !(at == group->Drawn)) { group->Drawn = at; moved = true; }
			}
			if (moved) {
				rt.Changed = false;
				drawn.Transform = rt.Rest;
				drawn.Version++;
				// (a piece that is gone: nowhere)
				drawn.Palette.assign(rt.GroupOf.size(), glm::scale(glm::mat4(1.0f), glm::vec3(0.0f)));
				drawn.Min = glm::vec3(std::numeric_limits<float>::max());
				drawn.Max = -drawn.Min;
				const glm::mat4 back = glm::inverse(rt.Rest), scale = glm::scale(glm::mat4(1.0f), rt.Scale);
				for (const auto& group : rt.Groups) {
					if (!group) continue;
					glm::mat4 at = back * Glm(group->Drawn);
					if (group->Fade >= 0.0f) at = glm::scale(at, glm::vec3(std::max(1.0f - group->Fade / kFade, 0.001f)));
					at = at * glm::translate(glm::mat4(1.0f), -group->Center) * scale;
					for (int piece : group->Pieces) drawn.Palette[piece] = at;
					btVector3 lo, hi;
					group->Body->getCollisionShape()->getAabb(group->Drawn, lo, hi);
					drawn.Min = glm::min(drawn.Min, Glm(lo));
					drawn.Max = glm::max(drawn.Max, Glm(hi));
				}
				if (drawn.Min.x > drawn.Max.x) drawn.Min = drawn.Max = glm::vec3(rt.Rest[3]);
			}
		}
		MeshPieces& drawn = *rt.Drawn;
		if (!drawn.Shown) drawn.Shown = rt.Pattern->PiecesModel();
		// A material for each submesh of the source, and the one of the cut faces. (Looked at every frame: they may change)
		const auto* material = m_Context->Registry->try_get<MaterialComponent>(e);
		const bool own = material && !material->IsDefaultMaterial();
		const size_t sources = mesh->MeshModel ? mesh->MeshModel->GetMeshes().size() : 0;
		mesh->Pieces.reset();   // (GetSubmeshMaterial below: of the source)
		drawn.Materials.assign(sources + 1, nullptr);
		if (mesh->DrawsSubmeshMaterials(own)) for (size_t i = 0; i < sources; i++) drawn.Materials[i] = mesh->GetSubmeshMaterial(static_cast<uint32_t>(i));
		if (!component.InsideMaterial.empty()) {
			const std::filesystem::path path = Project::ResolveAssetPath(component.InsideMaterial);
			auto& registry = MaterialRegistry::Get();
			drawn.Materials[sources] = registry.GetMaterialByPath(path);
			if (!drawn.Materials[sources] && std::filesystem::exists(path)) drawn.Materials[sources] = registry.LoadMaterial(path);
		}
		if (!drawn.Materials[sources] && sources) drawn.Materials[sources] = drawn.Materials[0];
		mesh->Pieces = rt.Drawn;
	}

	// Pieces that lie still for long, or fell out of the world, go
	void DestructionSystem::Retire(DestructibleComponent& component, btDiscreteDynamicsWorld& world, float dt) {
		DestructionRuntime& rt = *component.Runtime;
		for (size_t i = 0; i < rt.Groups.size(); i++) {
			auto& group = rt.Groups[i];
			if (!group || group->Fixed || (rt.Moves && static_cast<int>(i) == rt.Main && group->Pieces.size() * 3 > rt.GroupOf.size())) continue;
			const bool away = group->Body->getWorldTransform().getOrigin().y() < rt.Rest[3].y - kFarBelow;
			if (group->Fade < 0.0f) {
				const bool still = !group->Body->isActive() || group->Body->getLinearVelocity().length2() < 0.01f;
				group->Still = still ? group->Still + dt : 0.0f;
				if (component.Lifetime > 0.0f && group->Still > component.Lifetime * group->Stays) group->Fade = 0.0f;
			}
			else group->Fade += dt;
			if (group->Fade >= kFade || away) {
				for (int piece : group->Pieces) rt.GroupOf[piece] = -1;
				rt.Remove(world, group, nullptr);
				rt.Changed = true;
			}
		}
	}

	void DestructionSystem::Announce(entt::entity e, const DestructibleComponent& component, const glm::vec3& point, int loosened) {
		// (what falls breaks again and again: a few effects say it all)
		const bool effect = component.Runtime->SinceEffect > 0.12f;
		if (effect) component.Runtime->SinceEffect = 0.0f;
		m_Events.push_back({ e, effect ? component.Effect : std::string(), point, loosened });
	}

	// ========================================================================
	// HITS
	// ========================================================================

	void DestructionSystem::BeforeStep(btDiscreteDynamicsWorld& world, float) {
		const auto& objects = world.getCollisionObjectArray();
		m_Before.resize(static_cast<size_t>(objects.size()));
		for (int i = 0; i < objects.size(); i++)
			if (const btRigidBody* body = btRigidBody::upcast(objects[i])) m_Before[i] = { Glm(body->getLinearVelocity()), Glm(body->getAngularVelocity()) };
	}

	void DestructionSystem::AfterStep(btDiscreteDynamicsWorld& world, float step) {
		auto& registry = *m_Context->Registry;
		Settle(step);
		m_Gone.clear();
		struct Found { entt::entity Of; Contact What; };
		std::vector<Found> hits;
		btDispatcher* dispatcher = world.getDispatcher();
		const auto before = [this](const btRigidBody& body) {
			const size_t i = static_cast<size_t>(body.getWorldArrayIndex());
			return i < m_Before.size() ? m_Before[i] : Speed{};
		};
		for (int m = 0; m < dispatcher->getNumManifolds(); m++) {
			const btPersistentManifold* manifold = dispatcher->getManifoldByIndexInternal(m);
			if (manifold->getNumContacts() == 0 || (!manifold->getBody0()->isActive() && !manifold->getBody1()->isActive())) continue;
			btRigidBody* bodies[2] = { const_cast<btRigidBody*>(btRigidBody::upcast(manifold->getBody0())), const_cast<btRigidBody*>(btRigidBody::upcast(manifold->getBody1())) };
			if (!bodies[0] || !bodies[1]) continue;
			float impulse = 0.0f, strongest = -1.0f;
			btVector3 point(0, 0, 0), normal(0, 1, 0);
			int index[2] = { -1, -1 };
			for (int c = 0; c < manifold->getNumContacts(); c++) {
				const btManifoldPoint& contact = manifold->getContactPoint(c);
				impulse += contact.getAppliedImpulse();
				if (contact.getAppliedImpulse() <= strongest) continue;
				strongest = contact.getAppliedImpulse();
				point = contact.getPositionWorldOnB();
				normal = contact.m_normalWorldOnB;   // towards the first body
				index[0] = contact.m_index0;
				index[1] = contact.m_index1;
			}
			if (impulse <= 0.0f) continue;
			const Speed speeds[2] = { before(*bodies[0]), before(*bodies[1]) };
			const auto speedAt = [&](int side) { return speeds[side].Linear + glm::cross(speeds[side].Angular, Glm(point - bodies[side]->getCenterOfMassPosition())); };
			if (glm::dot(speedAt(1) - speedAt(0), Glm(normal)) < kClosingSpeed) continue;
			DestructibleComponent* parts[2] = {};
			for (int side = 0; side < 2; side++)
				if (const entt::entity owner = BodyOwner::Of(bodies[side]); owner != entt::null && registry.valid(owner)) parts[side] = registry.try_get<DestructibleComponent>(owner);
			if (!parts[0] && !parts[1]) continue;

			for (int side = 0; side < 2; side++) {
				if (!parts[side]) continue;
				Contact hit;
				hit.Point = Glm(point);
				hit.Impulse = Glm(normal) * (side == 0 ? impulse : -impulse);
				hit.Own = bodies[side];
				hit.Other = bodies[1 - side];
				hit.OwnBefore = speeds[side];
				hit.OtherBefore = speeds[1 - side];
				if (BodyOwner::IsPiece(bodies[side])) {
					hit.GroupIndex = bodies[side]->getUserIndex2();
					hit.Piece = index[side];   // of the group: the child of its shape
				}
				hits.push_back({ BodyOwner::Of(bodies[side]), hit });
			}
		}
		const auto gone = [this](const btRigidBody* body) { return std::find(m_Gone.begin(), m_Gone.end(), body) != m_Gone.end(); };
		for (Found& hit : hits) {
			if (gone(hit.What.Own)) continue;
			if (gone(hit.What.Other)) hit.What.Other = nullptr;
			Strike(hit.Of, hit.What);
		}

		// What lost part of its support: the weight breaks more of it, a round in each substep
		for (auto e : registry.view<DestructibleComponent>()) {
			auto& component = registry.get<DestructibleComponent>(e);
			DestructionRuntime* rt = component.Runtime.get();
			if (!rt || !rt->Open || !rt->Weigh || component.Follows) continue;
			const float gravity = world.getGravity().length();
			rt->Weigh = rt->Graph.CutOverloaded(rt->Anchored, rt->Density * gravity, rt->Bears) > 0;
			if (rt->Weigh) Separate(e, component, nullptr, 0.0f);
		}
	}

	// A heap only sleeps when all of it is still, and among hundreds of pieces one always trembles: those that hardly
	// move are held back more and more
	void DestructionSystem::Settle(float step) {
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<DestructibleComponent>()) {
			DestructionRuntime* rt = registry.get<DestructibleComponent>(e).Runtime.get();
			if (!rt || !rt->Open) continue;
			int loose = 0, resting = 0;
			for (const auto& group : rt->Groups) if (group && !group->Fixed && group->Body) { loose++; resting += BodyOwner::IsSettledPiece(group->Body.get()) || !group->Body->isActive(); }
			if (!loose) continue;
			const bool last = resting * 20 >= loose * 19;   // (the few that are left do not keep the rest awake)
			rt->Calm = last ? rt->Calm + step : 0.0f;
			for (auto& group : rt->Groups) {
				if (!group || group->Fixed || !group->Body || !group->Body->isActive()) continue;
				btRigidBody& body = *group->Body;
				if (rt->Calm > 1.0f && body.getLinearVelocity().length2() < 4.0f) {
					// All of it lies there: it stops, and sleeps in the next step unless something else in the heap is awake
					body.setLinearVelocity(btVector3(0, 0, 0));
					body.setAngularVelocity(btVector3(0, 0, 0));
					body.setActivationState(WANTS_DEACTIVATION);
				}
				// (by where it is, not by its speed: what trembles goes nowhere)
				const btTransform& at = body.getWorldTransform();
				const bool thrown = body.getLinearVelocity().length2() > 6.0f;
				if (!thrown && (group->Watched += step) < 0.4f) continue;
				const float moved = at.getOrigin().distance2(group->Checked.getOrigin());
				const bool stays = !thrown && (last ? moved < 0.1f * 0.1f : moved < 0.025f * 0.025f && std::abs(at.getRotation().dot(group->Checked.getRotation())) > 0.998f);
				group->Slow = stays ? group->Slow + group->Watched : 0.0f;
				group->Watched = 0.0f;
				group->Checked = at;
				const bool settled = group->Slow > 0.0f;
				if (settled == BodyOwner::IsSettledPiece(&body)) continue;
				BodyOwner::SetSettled(body, settled);
				body.setDamping(settled ? 0.99f : kDamping, settled ? 0.99f : kTurnDamping);
				body.setSleepingThresholds(settled ? 4.0f : kSlow, settled ? 15.0f : kSlowTurn);
			}
		}
	}

	// True: it cut or wore out something
	bool DestructionSystem::Strike(entt::entity e, const Contact& contact) {
		auto& component = m_Context->Registry->get<DestructibleComponent>(e);
		if (component.Follows) return false;
		DestructionRuntime* rt = Prepare(e, component);
		if (!rt) return false;
		if (rt->Open && contact.GroupIndex >= 0 && (contact.GroupIndex >= static_cast<int>(rt->Groups.size()) || !rt->Groups[contact.GroupIndex]
			|| rt->Groups[contact.GroupIndex]->Pieces.size() < 2)) return false;   // a piece alone: nothing left to break
		const float strength = std::max(component.Strength, 0.01f);
		const float impulse = glm::length(contact.Impulse);
		if (rt->HasGraph && contact.Radius <= 0.0f && !contact.Everything && impulse < strength * rt->Graph.AverageArea() * 0.1f) return false;
		rt->NeedGraph();
		if (rt->Graph.PieceCount() == 0) return false;

		// Where it was hit, in the space of the pieces
		glm::mat4 space;
		glm::vec3 center(0.0f);
		const Group* group = rt->Open && contact.GroupIndex >= 0 && contact.GroupIndex < static_cast<int>(rt->Groups.size()) ? rt->Groups[contact.GroupIndex].get() : nullptr;
		if (group) { space = Glm(group->Body->getWorldTransform()); center = group->Center; }
		else if (rt->Open) space = rt->Rest;
		else space = Rigid(m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene }));
		const glm::vec3 point = glm::vec3(glm::inverse(space) * glm::vec4(contact.Point, 1.0f)) + center;

		PieceGraph::Outcome outcome;
		if (contact.Everything) { rt->Graph.CutAll(); outcome.Cut = 1; }
		else if (contact.Radius > 0.0f) outcome = rt->Graph.Blast(point, contact.Radius, impulse, strength, component.WearsOut);
		else {
			int start = -1;
			if (group && contact.Piece >= 0 && contact.Piece < static_cast<int>(group->Pieces.size())) start = group->Pieces[contact.Piece];
			else {
				float nearest = std::numeric_limits<float>::max();
				const auto& pieces = rt->Pattern->Fracture().Pieces;
				const auto look = [&](int i) {
					const float d = glm::distance(glm::clamp(point, pieces[i].Min, pieces[i].Max), point) * 4.0f + glm::distance(pieces[i].Center, point);
					if (d < nearest) { nearest = d; start = i; }
				};
				if (group) for (int i : group->Pieces) look(i);
				else for (size_t i = 0; i < pieces.size(); i++) if (!rt->Open || rt->GroupOf[i] >= 0) look(static_cast<int>(i));
			}
			outcome = rt->Graph.Hit(start, point, impulse, strength, component.WearsOut);
		}
		if (outcome.Cut > 0) {
			rt->Weigh = rt->Damaged = true;
			rt->LastPoint = contact.Point;
			rt->LastImpulse = contact.Impulse;
			rt->LastRadius = contact.Everything ? 0.0f : contact.Radius;
			Separate(e, component, &contact, outcome.Used);
		}
		return outcome.Cut > 0 || component.WearsOut;
	}

	// Links were cut: whatever is left alone becomes a body
	void DestructionSystem::Separate(entt::entity e, DestructibleComponent& component, const Contact* contact, float used) {
		btDiscreteDynamicsWorld* world = World();
		if (!world) return;
		DestructionRuntime& rt = *component.Runtime;
		if (!rt.Open) {
			std::vector<int> group;
			if (rt.Graph.Groups(group) < 2) return;   // it still holds
		}
		if (contact && contact->Own && contact->Own->getInvMass() > 0.0f) {
			// The part of the hit that broke nothing did not stop it
			const float kept = 1.0f - std::clamp(used / std::max(glm::length(contact->Impulse), 1e-6f), 0.0f, 1.0f);
			contact->Own->setLinearVelocity(Bt(glm::mix(Glm(contact->Own->getLinearVelocity()), contact->OwnBefore.Linear, kept)));
			contact->Own->setAngularVelocity(Bt(glm::mix(Glm(contact->Own->getAngularVelocity()), contact->OwnBefore.Angular, kept)));
		}
		if (!rt.Open) Open(e, component, *world);
		std::vector<int> loosened;
		Regroup(e, component, *world, &loosened);
		if (loosened.empty()) return;
		rt.Apart = rt.Changed = true;

		int pieces = 0;
		float mass = 0.0f;
		for (int g : loosened) { pieces += static_cast<int>(rt.Groups[g]->Pieces.size()); mass += 1.0f / std::max(rt.Groups[g]->Body->getInvMass(), 1e-9f); }
		glm::vec3 where = contact ? contact->Point : Glm(rt.Groups[loosened[0]]->Body->getCenterOfMassPosition());
		if (contact && contact->Radius <= 0.0f && !contact->Everything) {
			const float impulse = glm::length(contact->Impulse);
			const float left = 1.0f - std::clamp(used / std::max(impulse, 1e-6f), 0.0f, 1.0f);
			if (contact->Other) {
				// What hit it goes on through the hole with what breaking it left of its speed
				if (contact->Other->getInvMass() > 0.0f) {
					contact->Other->setLinearVelocity(Bt(glm::mix(Glm(contact->Other->getLinearVelocity()), contact->OtherBefore.Linear, left)));
					contact->Other->setAngularVelocity(Bt(glm::mix(Glm(contact->Other->getAngularVelocity()), contact->OtherBefore.Angular, left)));
				}
			}
			else {
				// A hit with nothing behind it (a shot): the pieces take it, near ones more
				for (int g : loosened) {
					btRigidBody& body = *rt.Groups[g]->Body;
					const float close = 1.0f / (1.0f + glm::distance(Glm(body.getCenterOfMassPosition()), contact->Point) * 2.0f);
					glm::vec3 speed = contact->Impulse * (std::max(left, 0.25f) * close / std::max(mass, 1e-3f));
					if (const float fast = glm::length(speed); fast > 15.0f) speed *= 15.0f / fast;
					body.setLinearVelocity(body.getLinearVelocity() + Bt(speed));
				}
			}
		}
		Announce(e, component, where, pieces);
	}

	bool DestructionSystem::Hit(Entity entity, const glm::vec3& point, const glm::vec3& impulse) {
		if (!World() || !entity || !entity.HasComponent<DestructibleComponent>()) return false;
		Contact contact;
		contact.Point = point;
		contact.Impulse = impulse;
		auto& component = entity.GetComponent<DestructibleComponent>();
		if (DestructionRuntime* rt = component.Runtime.get(); rt && rt->Open) {
			// The group under that point: the pieces may be far from where they were
			float nearest = std::numeric_limits<float>::max();
			for (size_t g = 0; g < rt->Groups.size(); g++) {
				if (!rt->Groups[g]) continue;
				btVector3 lo, hi;
				rt->Groups[g]->Body->getAabb(lo, hi);
				const float d = glm::distance(glm::clamp(point, Glm(lo), Glm(hi)), point) + 0.01f * glm::distance(Glm(lo + hi) * 0.5f, point);
				if (d < nearest) { nearest = d; contact.GroupIndex = static_cast<int>(g); }
			}
			if (contact.GroupIndex >= 0)
				if (btRigidBody& body = *rt->Groups[contact.GroupIndex]->Body; body.getInvMass() > 0.0f) {
					body.activate();
					body.applyImpulse(Bt(impulse), Bt(point) - body.getCenterOfMassPosition());
				}
		}
		Strike(static_cast<entt::entity>(entity), contact);
		return true;
	}

	bool DestructionSystem::GetDamage(Entity entity, Damage& out) const {
		if (!entity || !entity.HasComponent<DestructibleComponent>()) return false;
		const DestructionRuntime* rt = entity.GetComponent<DestructibleComponent>().Runtime.get();
		if (!rt || !rt->Damaged || !rt->HasGraph) return false;
		const auto& links = rt->Graph.Links();
		out.Cut.assign((links.size() + 7) / 8, 0);
		for (size_t i = 0; i < links.size(); i++) if (links[i].Health <= 0.0f) out.Cut[i / 8] |= static_cast<uint8_t>(1u << (i % 8));
		out.Point = rt->LastPoint;
		out.Impulse = rt->LastImpulse;
		out.Radius = rt->LastRadius;
		return true;
	}

	void DestructionSystem::SetDamage(Entity entity, const Damage& damage) {
		if (!World() || !entity || !entity.HasComponent<DestructibleComponent>()) return;
		const auto e = static_cast<entt::entity>(entity);
		auto& component = entity.GetComponent<DestructibleComponent>();
		DestructionRuntime* rt = Prepare(e, component);
		if (!rt) return;
		rt->NeedGraph();
		if (rt->Graph.Cut(damage.Cut) == 0) return;
		rt->Damaged = true;
		Contact contact;
		contact.Point = damage.Point;
		contact.Impulse = damage.Impulse;
		contact.Radius = damage.Radius;
		Separate(e, component, &contact, 0.0f);
	}

	bool DestructionSystem::Shatter(Entity entity) {
		if (!World() || !entity || !entity.HasComponent<DestructibleComponent>()) return false;
		Contact contact;
		contact.Everything = true;
		contact.Point = m_Context->OwningScene->GetWorldPose(entity).Translation;
		return Strike(static_cast<entt::entity>(entity), contact);
	}

	int DestructionSystem::Blast(const glm::vec3& center, float radius, float impulse, float upwards) {
		btDiscreteDynamicsWorld* world = World();
		if (!world || radius <= 0.0f) return 0;
		auto& registry = *m_Context->Registry;
		int moved = 0;
		for (auto e : registry.view<DestructibleComponent>()) {
			auto& component = registry.get<DestructibleComponent>(e);
			DestructionRuntime* rt = Prepare(e, component);
			if (!rt) continue;
			Contact contact;
			contact.Point = center;
			contact.Impulse = glm::vec3(impulse, 0.0f, 0.0f);
			contact.Radius = radius;
			if (rt->Open) {
				// Every group where it is now: the links are only cut inside one
				for (size_t g = 0, count = rt->Groups.size(); g < count; g++) {
					if (!rt->Groups[g] || (rt->Groups[g]->Pieces.size() < 2)) continue;
					btVector3 lo, hi;
					rt->Groups[g]->Body->getAabb(lo, hi);
					if (glm::distance(glm::clamp(center, Glm(lo), Glm(hi)), center) >= radius) continue;
					contact.GroupIndex = static_cast<int>(g);
					Strike(e, contact);
				}
			}
			else {
				rt->Pattern->Wait();
				glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo), worldLo, worldHi;
				for (const auto& piece : rt->Pattern->Fracture().Pieces) { lo = glm::min(lo, piece.Min); hi = glm::max(hi, piece.Max); }
				Mesh::TransformAABB(Rigid(m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene })), lo, hi, worldLo, worldHi);
				if (glm::distance(glm::clamp(center, worldLo, worldHi), center) >= radius) continue;
				Strike(e, contact);
			}
			if (!rt->Open) continue;
			for (auto& group : rt->Groups) {
				if (!group || group->Fixed) continue;
				btRigidBody& body = *group->Body;
				glm::vec3 away = Glm(body.getCenterOfMassPosition()) - center;
				const float distance = glm::length(away);
				if (distance >= radius) continue;
				away = distance > 1e-4f ? away / distance : glm::vec3(0, 1, 0);
				away.y += upwards;
				// The pressure on the face it shows
				btVector3 lo, hi;
				body.getAabb(lo, hi);
				const glm::vec3 size = Glm(hi - lo);
				const float face = std::pow(std::max(size.x * size.y * size.z, 1e-9f), 2.0f / 3.0f) * 0.5f;
				glm::vec3 speed = away * (impulse * (1.0f - distance / radius) * face * body.getInvMass());
				if (const float fast = glm::length(speed); fast > 30.0f) speed *= 30.0f / fast;
				body.activate(true);
				body.setLinearVelocity(body.getLinearVelocity() + Bt(speed));
				const float turn = glm::length(speed) * 0.6f;
				body.setAngularVelocity(body.getAngularVelocity() + Bt(glm::cross(glm::vec3(0.3f, 1.0f, 0.2f), away) * turn));
				moved += static_cast<int>(group->Pieces.size());
			}
		}
		return moved;
	}

	// ========================================================================
	// BODIES
	// ========================================================================

	namespace {
		// A body for a group, where `space` puts the pieces
		void MakeBody(DestructionRuntime& rt, Group& group, int index, entt::entity owner, const btTransform& space, const Group* from, btDiscreteDynamicsWorld& world, bool collideWithPieces) {
			const auto& fracture = rt.Pattern->Fracture();
			const auto& shapes = rt.Pattern->Shapes();
			float volume = 0.0f;
			glm::vec3 center(0.0f), size(std::numeric_limits<float>::max());
			for (int p : group.Pieces) {
				volume += fracture.Pieces[p].Volume;
				center += fracture.Pieces[p].Center * fracture.Pieces[p].Volume;
				size = glm::min(size, fracture.Pieces[p].Max - fracture.Pieces[p].Min);
			}
			group.Center = center / std::max(volume, 1e-9f);
			btCollisionShape* shape = nullptr;
			if (group.Pieces.size() == 1) shape = shapes[group.Pieces[0]].get();
			else {
				group.Shape = std::make_unique<btCompoundShape>(true, static_cast<int>(group.Pieces.size()));
				for (int p : group.Pieces) group.Shape->addChildShape(btTransform(btQuaternion::getIdentity(), Bt(fracture.Pieces[p].Center - group.Center)), shapes[p].get());
				shape = group.Shape.get();
			}
			const float mass = group.Fixed ? 0.0f : std::max(volume * rt.Density, 0.001f);
			btVector3 inertia(0, 0, 0);
			if (mass > 0.0f) shape->calculateLocalInertia(mass, inertia);
			const btTransform at = space * btTransform(btQuaternion::getIdentity(), Bt(group.Center));
			group.Motion = std::make_unique<btDefaultMotionState>(at);
			btRigidBody::btRigidBodyConstructionInfo info(mass, group.Motion.get(), shape, inertia);
			info.m_friction = rt.Friction;
			info.m_restitution = rt.Restitution;
			info.m_linearDamping = kDamping;
			info.m_angularDamping = kTurnDamping;
			info.m_linearSleepingThreshold = kSlow;
			info.m_angularSleepingThreshold = kSlowTurn;
			group.Body = std::make_unique<btRigidBody>(info);
			btRigidBody& body = *group.Body;
			BodyOwner::Set(body, owner);
			body.setUserIndex2(index);   // which group
			body.setUserIndex3(group.Fixed ? BodyOwner::kPiece | BodyOwner::kSettledPiece : collideWithPieces ? BodyOwner::kPiece : BodyOwner::kLightPiece);
			if (!group.Fixed) {
				const float thin = std::max(std::min(size.x, std::min(size.y, size.z)), 0.01f);
				body.setCcdMotionThreshold(thin * 0.5f);
				body.setCcdSweptSphereRadius(thin * 0.2f);
				if (from && from->Body) {
					// It keeps the speed that part of it had
					const btVector3 arm = at.getOrigin() - from->Body->getCenterOfMassPosition();
					body.setLinearVelocity(from->Body->getLinearVelocity() + from->Body->getAngularVelocity().cross(arm));
					body.setAngularVelocity(from->Body->getAngularVelocity());
				}
				group.Stays = 0.6f + 0.4f * std::fmod(static_cast<float>(group.Pieces[0]) * 0.618f, 1.0f);   // (not all at once)
			}
			PhysicsLayers::Add(world, body, rt.Layer);
			group.Drawn = at;
		}
	}

	void DestructionSystem::Open(entt::entity e, DestructibleComponent& component, btDiscreteDynamicsWorld& world) {
		DestructionRuntime& rt = *component.Runtime;
		auto& registry = *m_Context->Registry;
		Scene& scene = *m_Context->OwningScene;
		rt.NeedGraph();
		const auto& fracture = rt.Pattern->Fracture();
		if (fracture.Pieces.empty()) return;
		const TransformComponent pose = scene.GetWorldPose({ e, &scene });
		rt.Rest = Rigid(pose);
		rt.Scale = pose.Scale;
		rt.Density = std::max(component.Density, 1.0f);
		rt.Layer = PhysicsLayers::Of({ e, &scene });
		rt.Moves = false;

		auto all = std::make_unique<Group>();
		for (size_t i = 0; i < fracture.Pieces.size(); i++) all->Pieces.push_back(static_cast<int>(i));
		btVector3 linear(0, 0, 0), angular(0, 0, 0);
		btTransform space = Bt(pose.Translation, glm::quat(pose.Rotation));
		if (auto* rb = registry.try_get<Rigidbody3DComponent>(e)) {
			rt.Friction = std::max(rb->Friction, 0.4f);
			rt.Restitution = rb->Restitution * 0.5f;
			rt.Moves = rb->Type == Rigidbody3DComponent::BodyType::Dynamic;
			if (rt.Moves) rt.Density = std::max(rb->Mass, 0.001f) / std::max(rt.Pattern->Volume(), 1e-6f);
			if (rb->RuntimeBody) {
				auto* body = static_cast<RigidBodyComponent*>(rb->RuntimeBody);
				linear = body->GetRigidBody()->getLinearVelocity();
				angular = body->GetRigidBody()->getAngularVelocity();
				if (rt.Moves) {
					space = body->GetEntityFrame();
					rt.Rest = Glm(space);
				}
				m_Gone.push_back(body->GetRigidBody());
			}
			if (auto* physics = scene.GetSystem<PhysicsSystem3D>()) physics->ReplaceBody(e);
		}
		all->Fixed = !rt.Moves;
		MakeBody(rt, *all, 0, e, space, nullptr, world, component.PiecesCollide);
		if (rt.Moves) {
			all->Body->setLinearVelocity(linear);
			all->Body->setAngularVelocity(angular);
		}

		// What holds it
		rt.Anchored.assign(fracture.Pieces.size(), 0);
		if (!rt.Moves) {
			using Support = DestructibleComponent::Support;
			bool any = false;
			if (component.HeldBy == Support::Touching) {
				struct Near : btBroadphaseAabbCallback {
					const btCollisionObject* Self = nullptr;
					std::vector<btCollisionObject*> Found;
					bool process(const btBroadphaseProxy* proxy) override {
						auto* object = static_cast<btCollisionObject*>(proxy->m_clientObject);
						if (object != Self && object->isStaticObject() && object->hasContactResponse() && !object->isKinematicObject()) Found.push_back(object);
						return true;
					}
				};
				struct Touch : btCollisionWorld::ContactResultCallback {
					bool Hit = false;
					btScalar addSingleResult(btManifoldPoint& point, const btCollisionObjectWrapper*, int, int, const btCollisionObjectWrapper*, int, int) override {
						Hit |= point.getDistance() < 0.04f;
						return 0.0f;
					}
				};
				btCollisionObject probe;
				for (size_t i = 0; i < fracture.Pieces.size(); i++) {
					probe.setCollisionShape(rt.Pattern->Shapes()[i].get());
					probe.setWorldTransform(space * btTransform(btQuaternion::getIdentity(), Bt(fracture.Pieces[i].Center)));
					btVector3 lo, hi;
					probe.getCollisionShape()->getAabb(probe.getWorldTransform(), lo, hi);
					const btVector3 margin(0.04f, 0.04f, 0.04f);
					Near close;
					close.Self = all->Body.get();
					world.getBroadphase()->aabbTest(lo - margin, hi + margin, close);
					Touch touch;
					touch.m_closestDistanceThreshold = 0.04f;
					for (btCollisionObject* object : close.Found) { world.contactPairTest(&probe, object, touch); if (touch.Hit) break; }
					if (touch.Hit) { rt.Anchored[i] = 1; any = true; }
				}
			}
			if (component.HeldBy == Support::Itself) std::fill(rt.Anchored.begin(), rt.Anchored.end(), uint8_t(2));
			else if (!any) {
				// Its lowest pieces, as it stands
				std::vector<float> low(fracture.Pieces.size());
				float lowest = std::numeric_limits<float>::max(), highest = -lowest;
				for (size_t i = 0; i < low.size(); i++) {
					low[i] = std::numeric_limits<float>::max();
					for (const glm::vec3& p : fracture.Pieces[i].Points) {
						const float y = (rt.Rest * glm::vec4(p, 1.0f)).y;
						low[i] = std::min(low[i], y);
						highest = std::max(highest, y);
					}
					lowest = std::min(lowest, low[i]);
				}
				for (size_t i = 0; i < low.size(); i++) rt.Anchored[i] = low[i] < lowest + (highest - lowest) * 0.02f + 0.01f;
			}
			// (while it is whole it bears its own weight, however tall it was made)
			if (component.Carries > 0.0f) rt.Bears = std::max(component.Carries * 1000.0f, 1.5f * rt.Graph.MostCarried(rt.Anchored, rt.Density * world.getGravity().length()));
		}
		rt.Main = 0;
		rt.GroupOf.assign(fracture.Pieces.size(), 0);
		rt.Groups.clear();
		rt.Groups.push_back(std::move(all));
		rt.Open = rt.Changed = true;
	}

	void DestructionSystem::Regroup(entt::entity e, DestructibleComponent& component, btDiscreteDynamicsWorld& world, std::vector<int>* loosened) {
		DestructionRuntime& rt = *component.Runtime;
		std::vector<int> label;
		const int labels = rt.Graph.Groups(label);
		std::vector<uint8_t> held(static_cast<size_t>(labels), 0);
		std::vector<int> count(static_cast<size_t>(labels), 0);
		for (size_t i = 0; i < label.size(); i++) { held[label[i]] |= rt.Anchored[i]; count[label[i]]++; }

		const size_t groups = rt.Groups.size();
		for (size_t g = 0; g < groups; g++) {
			if (!rt.Groups[g]) continue;
			// Its pieces by the label they have now
			std::vector<std::pair<int, std::vector<int>>> parts;
			const auto part = [&](int key) -> std::vector<int>& {
				for (auto& [k, pieces] : parts) if (k == key) return pieces;
				return parts.emplace_back(key, std::vector<int>{}).second;
			};
			const bool fixed = rt.Groups[g]->Fixed;
			for (int piece : rt.Groups[g]->Pieces) {
				// (what holds is one body, joined or not; held by itself: one piece alone is not held)
				const bool stays = fixed && held[label[piece]] && !(rt.Anchored[piece] == 2 && count[label[piece]] == 1);
				part(stays ? -1 : label[piece]).push_back(piece);
			}
			if (parts.size() < 2 && (!fixed || (!parts.empty() && parts[0].first == -1))) continue;

			std::unique_ptr<Group> from = std::move(rt.Groups[g]);
			const btTransform space = from->Body->getWorldTransform() * btTransform(btQuaternion::getIdentity(), Bt(-from->Center));
			std::stable_sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return (a.first == -1) != (b.first == -1) ? a.first == -1 : a.second.size() > b.second.size(); });
			// What leans on it has to notice
			btVector3 lo, hi;
			from->Body->getAabb(lo, hi);
			struct Wake : btBroadphaseAabbCallback {
				bool process(const btBroadphaseProxy* proxy) override { static_cast<btCollisionObject*>(proxy->m_clientObject)->activate(); return true; }
			} wake;
			world.getBroadphase()->aabbTest(lo, hi, wake);

			size_t first = 0;
			if (fixed && parts[0].first == -1) {
				// The body that stays loses the shapes of those that go: cheaper than another one with hundreds of them
				std::vector<uint8_t> goes(rt.GroupOf.size(), 0);
				for (size_t p = 1; p < parts.size(); p++) for (int piece : parts[p].second) goes[piece] = 1;
				if (from->Shape) {
					for (size_t c = from->Pieces.size(); c-- > 0;) {
						if (!goes[from->Pieces[c]]) continue;
						from->Shape->removeChildShapeByIndex(static_cast<int>(c));   // (the last one takes its place)
						from->Pieces[c] = from->Pieces.back();
						from->Pieces.pop_back();
					}
					from->Shape->recalculateLocalAabb();
					world.updateSingleAabb(from->Body.get());
				}
				rt.Groups[g] = std::move(from);
				first = 1;
			}
			else {
				m_Gone.push_back(from->Body.get());
				world.removeRigidBody(from->Body.get());
			}
			const Group* source = first ? nullptr : from.get();
			for (size_t p = first; p < parts.size(); p++) {
				auto group = std::make_unique<Group>();
				group->Pieces = std::move(parts[p].second);
				// (the largest part of what moves keeps its place)
				const size_t index = p == 0 ? g : rt.Groups.size();
				if (p != 0) rt.Groups.emplace_back();
				MakeBody(rt, *group, static_cast<int>(index), e, space, source, world, component.PiecesCollide);
				for (int piece : group->Pieces) rt.GroupOf[piece] = static_cast<int>(index);
				rt.Groups[index] = std::move(group);
				if (loosened && (p != 0 || fixed)) loosened->push_back(static_cast<int>(index));
			}
		}
	}

	// ========================================================================
	// WHAT OTHERS SEE
	// ========================================================================

	DestructionSystem::Status DestructionSystem::StatusOf(const DestructibleComponent& component) {
		Status status;
		const DestructionRuntime* rt = component.Runtime.get();
		if (!rt || !rt->Pattern->Ready()) return status;
		const auto& fracture = rt->Pattern->Fracture();
		status.Ready = true;
		status.Broken = rt->Apart;
		status.Pieces = status.Holding = static_cast<int>(fracture.Pieces.size());
		status.Links = static_cast<int>(fracture.Links.size());
		status.Milliseconds = rt->Pattern->Milliseconds();
		status.Closed = fracture.Closed;
		status.Mass = rt->Pattern->Volume() * component.Density;
		if (!rt->Open) return status;
		status.Holding = 0;
		for (size_t g = 0; g < rt->Groups.size(); g++) {
			if (!rt->Groups[g]) continue;
			(rt->Groups[g]->Fixed || (rt->Moves && static_cast<int>(g) == rt->Main) ? status.Holding : status.Loose) += static_cast<int>(rt->Groups[g]->Pieces.size());
		}
		return status;
	}

	const std::vector<glm::vec3>* DestructionSystem::CracksOf(const DestructibleComponent& component) {
		const DestructionRuntime* rt = component.Runtime.get();
		return rt && rt->Pattern->Ready() ? &rt->Pattern->Cracks() : nullptr;
	}

}
