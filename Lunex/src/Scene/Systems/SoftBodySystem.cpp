#include "stpch.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "SoftBodySystem.h"

#include "Core/JobSystem/JobSystem.h"
#include "Physics/BodyOwner.h"
#include "Physics/Physics.h"
#include "Physics/PhysicsLayers.h"
#include "Physics/SoftBody/SoftColliders.h"
#include "Physics/SoftBody/SoftShape.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/DestructionSystem.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>

namespace Lunex {

	namespace {
		constexpr float kQuiet = 0.03f, kQuietTime = 0.6f;   // m/s and seconds: it goes to sleep
		constexpr float kGap = 0.01f;                        // metres it keeps to what it touches
		constexpr float kWakes = 0.05f;                      // m/s a push has to give a sleeping body

		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		glm::quat Glm(const btQuaternion& q) { return { q.w(), q.x(), q.y(), q.z() }; }
		glm::mat3 Glm(const btMatrix3x3& m) { return glm::transpose(glm::mat3(Glm(m[0]), Glm(m[1]), Glm(m[2]))); }

		struct Nearby : btBroadphaseAabbCallback {
			std::vector<btCollisionObject*> Objects;
			int Group = 1, Mask = -1;
			bool process(const btBroadphaseProxy* proxy) override {
				auto* o = static_cast<btCollisionObject*>(proxy->m_clientObject);
				if (o && o->hasContactResponse() && !BodyOwner::IsSoft(o) && !BodyOwner::IsHitBox(o) && !BodyOwner::IsLooseFirm(o) && (proxy->m_collisionFilterGroup & Mask) && (proxy->m_collisionFilterMask & Group)) Objects.push_back(o);
				return true;
			}
		};
	}

	// A mesh that stands in the world for rays and characters. Its points move, so its tree is refitted
	struct SoftSkin {
		std::vector<btVector3> Points;
		std::vector<int> Indices;
		std::unique_ptr<btTriangleIndexVertexArray> Mesh;
		std::unique_ptr<btBvhTriangleMeshShape> Shape;
		std::unique_ptr<btRigidBody> Body;

		void Follow(const SoftShape& shape, const SoftBody& body, const glm::vec3& center, const glm::quat& turn) {
			const glm::quat back = glm::conjugate(turn);
			const auto& hull = shape.Hull();
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
			for (size_t i = 0; i < hull.size(); i++) {
				const glm::vec3 p = back * (body.SkinPoint(hull[i]) - center);
				lo = glm::min(lo, p); hi = glm::max(hi, p);
				Points[i] = Bt(p);
			}
			if (Shape) Shape->refitTree(Bt(lo), Bt(hi));
			if (Body) Body->setWorldTransform(btTransform(btQuaternion(turn.x, turn.y, turn.z, turn.w), Bt(center)));
		}
	};

	struct SoftBodyRuntime {
		std::shared_ptr<SoftShape> Shape;
		std::unique_ptr<SoftBody> Body;
		std::vector<glm::vec3> Before;              // its points when the last step began
		Ref<Model> Source, Render;
		std::vector<std::vector<Vertex>> Vertices;
		bool Drawn = false;                          // what it shows is where it is
		std::unique_ptr<SoftSkin> Skin;

		glm::vec3 Position{ 0.0f };                 // where the entity was put the last time
		glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };

		SoftBodyComponent::Hold Hold = SoftBodyComponent::Hold::Nothing;
		uint64_t HeldBy = 0;
		std::string HeldBone;
		std::vector<glm::vec3> Held;                // of each anchor, in the space of what holds it
		std::vector<const btCollisionObject*> Leaning;   // rigid bodies that touched it in the last step
		bool Asleep = false;
	};

	// Those that move together
	struct SoftBodySystem::Group {
		std::vector<entt::entity> Of;
		std::vector<SoftBodyComponent*> Components;
		std::vector<SoftColliderSet> Sets;
		std::vector<btRigidBody*> Bodies;           // of each rigid, null: nothing is given back to it
		std::vector<const btCollisionObject*> Objects;
		SoftIsland Island;
	};

	// ========================================================================
	// LIFE
	// ========================================================================

	void SoftBodySystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		if (m_Context->Registry) m_Context->Registry->on_destroy<SoftBodyComponent>().connect<&SoftBodySystem::OnRemoved>(this);
	}

	void SoftBodySystem::OnDetach() {
		OnRuntimeStop();
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<SoftBodyComponent>().disconnect<&SoftBodySystem::OnRemoved>(this);
		m_Context = nullptr;
		m_Shapes.clear();
	}

	btDiscreteDynamicsWorld* SoftBodySystem::World() const {
		if (!m_Running) return nullptr;
		PhysicsWorld* world = PhysicsCore::Get().GetWorld();
		return world ? world->GetDynamicsWorld() : nullptr;
	}

	void SoftBodySystem::OnRemoved(entt::registry& registry, entt::entity e) { Stop(e, registry.get<SoftBodyComponent>(e), World()); }

	PreloadStep SoftBodySystem::OnPreload() {
		bool waiting = false;
		for (auto e : m_Context->Registry->view<SoftBodyComponent>()) {
			const SoftBodyRuntime* rt = Prepare(e, m_Context->Registry->get<SoftBodyComponent>(e));
			waiting |= rt && !rt->Shape->Ready();
		}
		return waiting ? PreloadStep::Waiting : PreloadStep::Done;
	}

	void SoftBodySystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !IsPhysicsActiveInMode(mode)) return;
		auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>();
		if (!physics) return;
		physics->EnsureStarted(mode);
		physics->AddTick(this);
		m_Running = true;
		m_Ahead = 0.0f;
		auto view = m_Context->Registry->view<SoftBodyComponent>();
		for (auto e : view) Prepare(e, view.get<SoftBodyComponent>(e));   // (all of them at once)
	}

	void SoftBodySystem::OnRuntimeStop() {
		if (!m_Running) return;
		// (the world is gone already when the physics system stopped first: WorldClosing took the skins out)
		if (btDiscreteDynamicsWorld* world = World()) WorldClosing(*world);
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->RemoveTick(this);
		m_Running = false;
	}

	void SoftBodySystem::WorldClosing(btDiscreteDynamicsWorld& world) {
		m_Contacts.clear();
		m_Pulls.clear();
		if (!m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<SoftBodyComponent>()) Stop(e, m_Context->Registry->get<SoftBodyComponent>(e), &world);
	}

	void SoftBodySystem::Stop(entt::entity e, SoftBodyComponent& component, btDiscreteDynamicsWorld* world) {
		SoftBodyRuntime* rt = component.Runtime.get();
		if (!rt) return;
		if (rt->Skin && rt->Skin->Body && world) world->removeRigidBody(rt->Skin->Body.get());
		// The scene may be the one of the editor (Simulate): its mesh comes back
		if (rt->Render) if (auto* mesh = m_Context->Registry->try_get<MeshComponent>(e); mesh && mesh->MeshModel == rt->Render) mesh->MeshModel = rt->Source;
		component.Runtime.reset();
	}

	SoftBodyRuntime* SoftBodySystem::Prepare(entt::entity e, SoftBodyComponent& component) {
		auto* mesh = m_Context->Registry->try_get<MeshComponent>(e);
		if (!mesh || !mesh->MeshModel || mesh->MeshModel->GetMeshes().empty()) return nullptr;
		if (component.Runtime && component.Runtime->Body) return component.Runtime.get();   // (it moves: the shape it has)
		const glm::vec3 scale = glm::max(glm::abs(m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene }).Scale), glm::vec3(1e-4f));
		SoftShape::Key key{ mesh->MeshModel, scale, std::clamp(component.Detail, 1, 32) };
		if (component.Runtime && component.Runtime->Shape->GetKey() == key) return component.Runtime.get();

		std::shared_ptr<SoftShape> shape;
		std::erase_if(m_Shapes, [](const auto& s) { return s.expired(); });
		for (const auto& made : m_Shapes)
			if (auto s = made.lock(); s && s->GetKey() == key) shape = s;
		if (!shape) {
			// (editing, a slider asks for a new one every frame: one at a time)
			if (!m_Running && component.Runtime && !component.Runtime->Shape->Ready()) return component.Runtime.get();
			shape = std::make_shared<SoftShape>(std::move(key));
			m_Shapes.push_back(shape);
		}
		auto runtime = std::make_shared<SoftBodyRuntime>();
		runtime->Shape = std::move(shape);
		component.Runtime = std::move(runtime);
		return component.Runtime.get();
	}

	void SoftBodySystem::Start(entt::entity e, SoftBodyComponent& component, btDiscreteDynamicsWorld& world) {
		SoftBodyRuntime& rt = *component.Runtime;
		const auto lattice = rt.Shape->Lattice();
		const TransformComponent pose = m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene });
		rt.Position = pose.Translation;
		rt.Rotation = glm::normalize(glm::quat(pose.Rotation));
		rt.Body = std::make_unique<SoftBody>(lattice, std::max(component.Density, 0.1f) * lattice->Volume, rt.Position, rt.Rotation);
		rt.Body->SetVelocity(component.StartVelocity, glm::vec3(0.0f));
		rt.Before = rt.Body->Position;
		auto& mesh = m_Context->Registry->get<MeshComponent>(e);
		rt.Source = mesh.MeshModel;
		rt.Render = rt.Shape->MakeModel();
		mesh.MeshModel = rt.Render;
		Attach(e, component);

		if (!component.Solid || rt.Shape->HullTriangles().empty()) return;
		rt.Skin = std::make_unique<SoftSkin>();
		SoftSkin& skin = *rt.Skin;
		skin.Points.resize(rt.Shape->Hull().size());
		skin.Indices.assign(rt.Shape->HullTriangles().begin(), rt.Shape->HullTriangles().end());
		const glm::vec3 center = rt.Body->Center();
		skin.Follow(*rt.Shape, *rt.Body, center, rt.Rotation);
		skin.Mesh = std::make_unique<btTriangleIndexVertexArray>(static_cast<int>(skin.Indices.size() / 3), skin.Indices.data(), static_cast<int>(3 * sizeof(int)),
			static_cast<int>(skin.Points.size()), reinterpret_cast<btScalar*>(skin.Points.data()), static_cast<int>(sizeof(btVector3)));
		skin.Shape = std::make_unique<btBvhTriangleMeshShape>(skin.Mesh.get(), false);
		btRigidBody::btRigidBodyConstructionInfo info(0.0f, nullptr, skin.Shape.get());
		skin.Body = std::make_unique<btRigidBody>(info);
		skin.Body->setCollisionFlags(skin.Body->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
		BodyOwner::Set(*skin.Body, e);
		BodyOwner::SetSoft(*skin.Body);
		skin.Follow(*rt.Shape, *rt.Body, center, rt.Rotation);
		PhysicsLayers::Add(world, *skin.Body, std::clamp(component.Layer, 0, PhysicsLayers::kCount - 1));
	}

	// ========================================================================
	// WHAT HOLDS IT
	// ========================================================================

	namespace {
		// Where what holds it is: a rigid body, a bone or the entity
		glm::mat4 HolderPose(Scene& scene, Entity holder, const std::string& bone, btRigidBody*& body) {
			body = nullptr;
			if (!bone.empty() && holder.HasComponent<AnimatorComponent>() && holder.HasComponent<MeshComponent>()) {
				const auto& mesh = holder.GetComponent<MeshComponent>();
				const auto& matrices = holder.GetComponent<AnimatorComponent>().BoneMatrices;
				if (const auto skeleton = mesh.MeshModel ? mesh.MeshModel->GetSkeleton() : nullptr)
					if (const auto it = skeleton->BoneIndexByName.find(bone); it != skeleton->BoneIndexByName.end() && it->second < static_cast<int>(matrices.size()))
						return scene.GetWorldTransform(holder) * matrices[it->second];
			}
			if (holder.HasComponent<Rigidbody3DComponent>())
				if (auto* rb = static_cast<RigidBodyComponent*>(holder.GetComponent<Rigidbody3DComponent>().RuntimeBody); rb && rb->GetRigidBody() && !rb->GetRigidBody()->isStaticOrKinematicObject()) {
					body = rb->GetRigidBody();
					const btTransform& t = body->getWorldTransform();
					return glm::translate(glm::mat4(1.0f), Glm(t.getOrigin())) * glm::mat4_cast(Glm(t.getRotation()));
				}
			const TransformComponent pose = scene.GetWorldPose(holder);
			return glm::translate(glm::mat4(1.0f), pose.Translation) * glm::mat4_cast(glm::quat(pose.Rotation));
		}
	}

	void SoftBodySystem::Attach(entt::entity e, SoftBodyComponent& component) {
		SoftBodyRuntime& rt = *component.Runtime;
		SoftBody& body = *rt.Body;
		rt.Hold = component.Attached;
		rt.HeldBy = component.AttachTo;
		rt.HeldBone = component.AttachBone;
		body.Anchors.clear();
		rt.Held.clear();
		rt.Asleep = false;
		body.Still = 0.0f;
		if (rt.Hold == SoftBodyComponent::Hold::Nothing) return;

		const auto& points = body.Rest().Points;
		const glm::vec3 scale = rt.Shape->GetKey().Scale, at = component.AttachPoint * scale;
		const float cell = body.Rest().CellSize.y;
		float low = std::numeric_limits<float>::max(), high = -low;
		for (const glm::vec3& p : points) { low = std::min(low, p.y); high = std::max(high, p.y); }
		uint32_t nearest = 0;
		for (uint32_t i = 0; i < points.size(); i++) {
			if (IsAttached(component, points[i], scale, low, high, cell)) body.Anchors.push_back({ i });
			if (glm::distance(points[i], at) < glm::distance(points[nearest], at)) nearest = i;
		}
		if (body.Anchors.empty()) body.Anchors.push_back({ nearest });

		Scene& scene = *m_Context->OwningScene;
		Entity holder = rt.HeldBy ? scene.GetEntityByUUID(rt.HeldBy) : Entity{ e, &scene };
		if (!holder) holder = Entity{ e, &scene };
		btRigidBody* rigid;
		const glm::mat4 back = glm::inverse(HolderPose(scene, holder, rt.HeldBone, rigid));
		for (const SoftBody::Anchor& anchor : body.Anchors) rt.Held.push_back(glm::vec3(back * glm::vec4(body.Position[anchor.Point], 1.0f)));
	}

	// ========================================================================
	// A STEP OF THE WORLD
	// ========================================================================

	namespace {
		// What the fields do to it: each point as light as its share of all of it
		void Blow(SoftBodyRuntime& rt, const ForceFields& fields, const glm::vec3& min, const glm::vec3& max, float dt) {
			if (fields.Empty()) return;
			SoftBody& body = *rt.Body;
			const glm::vec3 size = glm::max(max - min, glm::vec3(0.01f));
			std::vector<glm::vec3> change(body.Position.size());
			float most = 0.0f;
			for (size_t i = 0; i < change.size(); i++) {
				const FieldEffect at = fields.At(body.Position[i]);
				glm::vec3 to = at.Push * dt;
				if (at.Blow > 0.0f) {
					// 1/2 density times the square of the speed, on what it shows to the wind
					const glm::vec3 against = at.Air - body.Velocity[i];
					const float speed = glm::length(against);
					const glm::vec3 way = glm::abs(against) / std::max(speed, 1e-4f);
					const float shown = way.x * size.y * size.z + way.y * size.x * size.z + way.z * size.x * size.y;
					to += against * std::min(0.6f * speed * shown * at.Blow * dt / body.Mass(), 0.5f);
				}
				if (at.Thick > 0.0f) to -= body.Velocity[i] * (1.0f - std::exp(-at.Thick * dt));
				change[i] = to;
				most = std::max(most, glm::length(to));
			}
			if (rt.Asleep && most < 0.4f * dt) return;
			rt.Asleep = false;
			if (most > 0.4f * dt) body.Still = 0.0f;
			for (size_t i = 0; i < change.size(); i++) body.Velocity[i] += change[i];
		}
	}

	void SoftBodySystem::BeforeStep(btDiscreteDynamicsWorld& world, float dt) {
		m_Step = dt;
		m_Ahead -= dt;
		m_Steps++;
		m_Contacts.clear();
		auto& registry = *m_Context->Registry;
		Scene& scene = *m_Context->OwningScene;
		const glm::vec3 gravity = Glm(world.getGravity());

		const ForceFields fields = ForceFieldSystem::Gather(scene, ForceField::Soft);

		struct Moving { entt::entity Of; SoftBodyComponent* Component; std::vector<btCollisionObject*> Objects; glm::vec3 Min, Max; btRigidBody* Holder = nullptr; int Root = 0; };
		std::vector<Moving> moving;
		for (auto e : registry.view<SoftBodyComponent>()) {
			auto& component = registry.get<SoftBodyComponent>(e);
			SoftBodyRuntime* rt = Prepare(e, component);
			if (!rt || !rt->Shape->Ready() || rt->Shape->Lattice()->Empty()) continue;
			if (!rt->Body) Start(e, component, world);
			SoftBody& body = *rt->Body;
			if (rt->Hold != component.Attached || rt->HeldBy != component.AttachTo || rt->HeldBone != component.AttachBone) Attach(e, component);

			const SoftMaterial old = body.Material;
			SoftMaterial& m = body.Material;
			m.Young = std::max(component.Stiffness, 0.01f) * 1000.0f;
			m.Poisson = glm::mix(SoftMaterial::kLeastPoisson, 0.49f, std::clamp(component.KeepsVolume, 0.0f, 1.0f));
			m.Damping = std::max(component.Damping, 0.0f);
			m.Friction = std::max(component.Friction, 0.0f);
			m.Inflation = std::clamp(component.Inflation, 0.05f, 20.0f);
			m.Yield = std::max(component.Dents, 0.0f);
			m.GravityScale = component.GravityScale;
			m.Thickness = kGap;
			m.Substeps = std::clamp(component.Substeps, 1, 40);
			if (old.Young != m.Young || old.Inflation != m.Inflation || old.GravityScale != m.GravityScale) { rt->Asleep = false; body.Still = 0.0f; }

			// Somebody moved the entity: it goes there as it is. (Held at its own place, only what is held does)
			Entity entity{ e, &scene };
			const bool own = rt->Hold != SoftBodyComponent::Hold::Nothing && !(rt->HeldBy && scene.GetEntityByUUID(rt->HeldBy));
			const TransformComponent pose = scene.GetWorldPose(entity);
			const glm::quat turn = glm::normalize(glm::quat(pose.Rotation));
			if (glm::distance(pose.Translation, rt->Position) > 1e-3f || std::abs(glm::dot(turn, rt->Rotation)) < 0.999995f) {
				if (!own || glm::distance(pose.Translation, rt->Position) > 2.0f) body.Carry(rt->Position, rt->Rotation, pose.Translation, turn);
				rt->Position = pose.Translation;
				rt->Rotation = turn;
				rt->Asleep = false;
				body.Still = 0.0f;
			}
			if (body.Broken()) {
				LNX_LOG_WARN("Soft body '{0}': it broke down, and starts again where it was", entity.GetName());
				body.Reset(rt->Position, rt->Rotation);
			}

			Moving found{ e, &component };
			if (!body.Anchors.empty()) {
				Entity holder = own ? entity : scene.GetEntityByUUID(rt->HeldBy);
				const glm::mat4 place = HolderPose(scene, holder, rt->HeldBone, found.Holder);
				for (size_t i = 0; i < body.Anchors.size(); i++) {
					const glm::vec3 to = glm::vec3(place * glm::vec4(rt->Held[i], 1.0f));
					if (rt->Asleep && glm::distance(to, body.Position[body.Anchors[i].Point]) > 2e-3f) rt->Asleep = false;
					body.Anchors[i].At = to;
				}
			}

			body.Bounds(found.Min, found.Max);
			if (!fields.Empty()) Blow(*rt, ForceFieldSystem::For(fields, ForceField::Soft, found.Min, found.Max, &world), found.Min, found.Max, dt);
			const glm::vec3 reach(kGap + 0.05f + 2.0f * dt * glm::length(body.LinearVelocity()));
			found.Min -= reach; found.Max += reach;
			Nearby nearby;
			const int layer = std::clamp(component.Layer, 0, PhysicsLayers::kCount - 1);
			nearby.Group = PhysicsLayers::Group(layer);
			nearby.Mask = PhysicsLayers::Mask(layer);
			world.getBroadphase()->aabbTest(Bt(found.Min), Bt(found.Max), nearby);
			const entt::entity holder = rt->HeldBy ? static_cast<entt::entity>(scene.GetEntityByUUID(rt->HeldBy)) : entt::entity{ entt::null };
			std::erase_if(nearby.Objects, [&](btCollisionObject* o) { const entt::entity owner = BodyOwner::Of(o); return owner == e || (owner != entt::null && owner == holder) || o == found.Holder; });
			found.Objects = std::move(nearby.Objects);

			if (rt->Asleep) {
				// Something comes, or what leaned on it went away
				for (const btCollisionObject* o : found.Objects) {
					const btRigidBody* other = btRigidBody::upcast(o);
					if (other && !o->isStaticObject() && other->isActive() && (other->getLinearVelocity().length2() > kWakes * kWakes || other->getAngularVelocity().length2() > 0.04f)) rt->Asleep = false;
					if (o->isKinematicObject() && other && other->getLinearVelocity().length2() > 1e-4f) rt->Asleep = false;
				}
				for (const btCollisionObject* o : rt->Leaning) if (std::find(found.Objects.begin(), found.Objects.end(), o) == found.Objects.end()) rt->Asleep = false;
				if (!rt->Asleep) body.Still = 0.0f;
			}
			moving.push_back(std::move(found));
		}

		// Those next to each other, and those that touch the same thing that moves, together
		const int count = static_cast<int>(moving.size());
		for (int i = 0; i < count; i++) moving[i].Root = i;
		const auto rootOf = [&](int i) { while (moving[i].Root != i) i = moving[i].Root = moving[moving[i].Root].Root; return i; };
		std::unordered_map<const btCollisionObject*, int> first;
		const auto share = [&](const btCollisionObject* o, int i) { if (const auto [it, added] = first.try_emplace(o, i); !added) moving[rootOf(i)].Root = rootOf(it->second); };
		for (int i = 0; i < count; i++) {
			for (int j = 0; j < i; j++)
				if (!glm::any(glm::lessThan(moving[i].Max, moving[j].Min)) && !glm::any(glm::greaterThan(moving[i].Min, moving[j].Max)) &&
					PhysicsLayers::Collide(std::clamp(moving[i].Component->Layer, 0, PhysicsLayers::kCount - 1), std::clamp(moving[j].Component->Layer, 0, PhysicsLayers::kCount - 1))) moving[rootOf(i)].Root = rootOf(j);
			for (const btCollisionObject* o : moving[i].Objects) if (!o->isStaticOrKinematicObject()) share(o, i);
			if (moving[i].Holder) share(moving[i].Holder, i);
		}
		std::map<int, Group> groups;
		for (int i = 0; i < count; i++) {
			Group& group = groups[rootOf(i)];
			group.Of.push_back(moving[i].Of);
			group.Components.push_back(moving[i].Component);
		}
		std::vector<Group*> work;
		for (auto& [root, group] : groups) {
			// (one awake wakes those of its group)
			const bool awake = std::any_of(group.Components.begin(), group.Components.end(), [](const auto* c) { return !c->Runtime->Asleep; });
			if (awake) work.push_back(&group);
		}

		for (Group* group : work) {
			std::unordered_map<const btCollisionObject*, int> rigids;
			const auto rigidOf = [&](const btCollisionObject* object) {
				const auto [it, added] = rigids.try_emplace(object, static_cast<int>(group->Island.Rigids.size()));
				if (!added) return it->second;
				SoftRigid r;
				auto* body = const_cast<btRigidBody*>(btRigidBody::upcast(object));
				const bool moves = body && !object->isStaticOrKinematicObject();
				const btTransform& t = object->getWorldTransform();
				r.Position = Glm(t.getOrigin());
				r.Rotation = Glm(t.getRotation());
				if (body && !object->isStaticObject()) { r.Linear = Glm(body->getLinearVelocity()); r.Angular = Glm(body->getAngularVelocity()); }
				if (body && object->isKinematicObject()) { r.Linear = Glm(body->getInterpolationLinearVelocity()); r.Angular = Glm(body->getInterpolationAngularVelocity()); }
				if (moves) {
					r.InvMass = body->getInvMass() * std::min({ body->getLinearFactor().x(), body->getLinearFactor().y(), body->getLinearFactor().z() });
					r.InvInertia = Glm(body->getInvInertiaTensorWorld());
					// What the rest of the world did to it in the last step, its weight included
					auto [pull, fresh] = m_Pulls.try_emplace(object);
					Pull& p = pull->second;
					const glm::vec3 weight = Glm(body->getGravity());
					if (fresh || p.Seen + 1 != m_Steps) p.Acceleration = weight;
					else if (body->isActive()) {
						const glm::vec3 a = (r.Linear - p.Left) / dt;
						p.Acceleration = glm::length(a) < 100.0f ? glm::mix(p.Acceleration, a, 0.5f) : weight;
					}
					p.Seen = m_Steps;
					r.Acceleration = p.Acceleration;
				}
				r.Begin();
				group->Island.Rigids.push_back(r);
				group->Bodies.push_back(moves ? body : nullptr);
				group->Objects.push_back(object);
				return it->second;
			};
			group->Sets.reserve(group->Of.size());
			for (size_t i = 0; i < group->Of.size(); i++) {
				Moving& m = *std::find_if(moving.begin(), moving.end(), [&](const Moving& other) { return other.Of == group->Of[i]; });
				SoftBodyRuntime& rt = *m.Component->Runtime;
				rt.Asleep = false;
				rt.Before = rt.Body->Position;
				rt.Drawn = false;
				SoftIsland::Member member{ rt.Body.get() };
				group->Sets.push_back(GatherSoftColliders(m.Objects, m.Min, m.Max, kGap));
				SoftColliderSet& set = group->Sets.back();
				for (size_t c = 0; c < set.Colliders.size(); c++) {
					set.Colliders[c]->Rigid = rigidOf(set.Objects[c]);
					// (a character leans on it with its weight, CharacterSystem3D: its capsule, that nothing stops, would go
					// after it down to the floor)
					const entt::entity owner = BodyOwner::Of(set.Objects[c]);
					if (const auto* character = registry.valid(owner) ? registry.try_get<CharacterController3DComponent>(owner) : nullptr) set.Colliders[c]->Inset = std::max(character->SkinWidth, 0.02f);
					member.Colliders.push_back(set.Colliders[c].get());
				}
				const int holder = m.Holder ? rigidOf(m.Holder) : -1;
				for (SoftBody::Anchor& anchor : rt.Body->Anchors) anchor.Rigid = holder;
				group->Island.Members.push_back(std::move(member));
			}
		}
		std::erase_if(m_Pulls, [&](const auto& p) { return p.second.Seen != m_Steps; });

		const auto step = [&](uint32_t i) {
			Group& group = *work[i];
			group.Island.Step(gravity, dt);
			for (SoftBodyComponent* component : group.Components) {
				SoftBodyRuntime& rt = *component->Runtime;
				if (rt.Skin) rt.Skin->Follow(*rt.Shape, *rt.Body, rt.Body->Center(), rt.Body->Turn());
			}
		};
		if (work.size() > 1 && JobSystem::IsInitialized())
			JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(work.size()), step, 1, JobPriority::High));
		else for (uint32_t i = 0; i < work.size(); i++) step(i);

		auto* destruction = scene.GetSystem<DestructionSystem>();
		struct Struck { entt::entity Of; glm::vec3 Point, Impulse; };
		std::vector<Struck> struck;
		for (Group* group : work) {
			bool leaningAwake = false;
			for (size_t i = 0; i < group->Bodies.size(); i++) {
				btRigidBody* body = group->Bodies[i];
				if (!body) continue;
				const SoftRigid& r = group->Island.Rigids[i];
				const glm::vec3 linear = r.Linear - r.Acceleration * dt, had = Glm(body->getLinearVelocity()), spun = Glm(body->getAngularVelocity());
				// (with the steps that bring it to rest a body wakes for nothing)
				if (body->isActive() || glm::distance(linear, had) > kWakes || glm::distance(r.Angular, spun) > kWakes * 2.0f) {
					if (!body->isActive()) body->activate();
					body->setLinearVelocity(Bt(linear));
					body->setAngularVelocity(Bt(r.Angular));
					leaningAwake |= glm::length(linear) > kQuiet * 2.0f;
				}
				m_Pulls[body].Left = Glm(body->getLinearVelocity());
			}
			for (SoftBodyComponent* component : group->Components) component->Runtime->Leaning.clear();
			for (const SoftIsland::Contact& contact : group->Island.Contacts) {
				const entt::entity of = group->Of[contact.Member];
				if (!contact.Collider) { m_Contacts.push_back({ of, group->Of[contact.Other], contact.Point, contact.Normal, contact.Impulse }); continue; }
				const btCollisionObject* object = group->Objects[contact.Collider->Rigid];
				const entt::entity other = BodyOwner::Of(object);
				if (!object->isStaticOrKinematicObject()) group->Components[contact.Member]->Runtime->Leaning.push_back(object);
				m_Contacts.push_back({ of, other, contact.Point, contact.Normal, contact.Impulse });
				// What breaks feels the blow, not the weight that rests on it
				if (destruction && other != entt::null && registry.valid(other) && registry.all_of<DestructibleComponent>(other)) {
					const float size = glm::length(contact.Impulse), weight = group->Components[contact.Member]->Runtime->Body->Mass() * glm::length(gravity) * dt;
					if (size > weight * 4.0f) struck.push_back({ other, contact.Point, -contact.Impulse * (1.0f - weight * 4.0f / size) });
				}
			}
			// They sleep together or not at all
			bool quiet = !leaningAwake;
			for (SoftBodyComponent* component : group->Components) {
				SoftBodyRuntime& rt = *component->Runtime;
				rt.Body->Still = rt.Body->Speed() < kQuiet ? rt.Body->Still + dt : 0.0f;
				quiet &= rt.Body->Still > kQuietTime;
			}
			for (SoftBodyComponent* component : group->Components) {
				SoftBodyRuntime& rt = *component->Runtime;
				rt.Asleep = quiet;
				if (quiet) rt.Body->SetVelocity(glm::vec3(0.0f), glm::vec3(0.0f));
				if (rt.Skin) world.updateSingleAabb(rt.Skin->Body.get());
			}
		}
		// (they take bodies out of the world: when nothing here looks at them any more)
		for (const Struck& s : struck) if (registry.valid(s.Of)) destruction->Hit({ s.Of, &scene }, s.Point, s.Impulse);
	}

	// ========================================================================
	// EVERY FRAME
	// ========================================================================

	void SoftBodySystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		if (!(m_Running && IsPhysicsActiveInMode(mode) && World())) {
			for (auto e : registry.view<SoftBodyComponent>()) {
				auto& component = registry.get<SoftBodyComponent>(e);
				if (component.Inspected) Prepare(e, component);
				component.Inspected = false;
			}
			return;
		}
		// Bullet shows its bodies a step late, between the last two: so do these
		m_Ahead += ts;
		if (m_Ahead < 0.0f || m_Ahead > m_Step) m_Ahead = glm::clamp(m_Ahead, 0.0f, m_Step);
		const float behind = 1.0f - m_Ahead / m_Step;

		std::vector<std::pair<entt::entity, SoftBodyComponent*>> shown;
		for (auto e : registry.view<SoftBodyComponent, MeshComponent>()) {
			auto& component = registry.get<SoftBodyComponent>(e);
			component.Inspected = false;
			SoftBodyRuntime* rt = component.Runtime.get();
			if (!rt || !rt->Body || (rt->Asleep && rt->Drawn)) continue;
			Show(e, component, rt->Asleep ? 0.0f : behind);
			rt->Drawn = rt->Asleep;
			shown.push_back({ e, &component });
		}
		if (shown.empty()) return;
		Scene& scene = *m_Context->OwningScene;
		std::vector<glm::mat4> worlds;
		for (const auto& [e, component] : shown) worlds.push_back(scene.GetWorldTransform({ e, &scene }));
		const auto deform = [&](uint32_t i) {
			SoftBodyRuntime& rt = *shown[i].second->Runtime;
			const float late = rt.Asleep ? 0.0f : behind;
			std::vector<glm::vec3> at = rt.Body->Position;
			if (late > 0.0f) for (size_t p = 0; p < at.size(); p++) at[p] = glm::mix(at[p], rt.Before[p], late);
			rt.Shape->Deform(at, worlds[i], rt.Vertices);
		};
		if (shown.size() > 1 && JobSystem::IsInitialized())
			JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(shown.size()), deform, 1, JobPriority::High));
		else deform(0);
		for (const auto& [e, component] : shown) {
			SoftBodyRuntime& rt = *component->Runtime;
			const auto& meshes = rt.Render->GetMeshes();
			for (size_t i = 0; i < meshes.size() && i < rt.Vertices.size(); i++) meshes[i]->UpdateVertices(std::move(rt.Vertices[i]));
			rt.Vertices.clear();
		}
	}

	// The entity goes with it, unless it is the entity that holds it
	void SoftBodySystem::Show(entt::entity e, SoftBodyComponent& component, float behind) {
		SoftBodyRuntime& rt = *component.Runtime;
		Scene& scene = *m_Context->OwningScene;
		if (rt.Hold != SoftBodyComponent::Hold::Nothing && !(rt.HeldBy && scene.GetEntityByUUID(rt.HeldBy))) return;
		const glm::quat turn = rt.Body->Turn();
		glm::vec3 center = rt.Body->Center();
		if (behind > 0.0f) {
			glm::vec3 before(0.0f);
			for (size_t i = 0; i < rt.Before.size(); i++) before += rt.Before[i] * rt.Body->Rest().Share[i];
			center = glm::mix(center, before, behind);
		}
		Entity entity{ e, &scene };
		scene.SetWorldPose(entity, center - turn * rt.Body->Rest().Center, turn);
		// (as it reads: it is compared with this to know whether somebody moved it)
		const TransformComponent pose = scene.GetWorldPose(entity);
		rt.Position = pose.Translation;
		rt.Rotation = glm::normalize(glm::quat(pose.Rotation));
	}

	// ========================================================================
	// FROM OUTSIDE
	// ========================================================================

	namespace {
		SoftBody* BodyOf(const SoftBodyComponent& component) { return component.Runtime ? component.Runtime->Body.get() : nullptr; }
	}

	const SoftBody* SoftBodySystem::BodyIn(const SoftBodyComponent& component) { return BodyOf(component); }

	bool SoftBodySystem::Push(SoftBodyComponent& component, const glm::vec3& point, const glm::vec3& impulse, float radius) {
		SoftBody* body = BodyOf(component);
		if (!body) return false;
		body->Push(point, impulse, radius);
		component.Runtime->Asleep = false;
		return true;
	}

	void SoftBodySystem::PushPoints(SoftBodyComponent& component, const std::vector<glm::vec3>& change) {
		SoftBody* body = BodyOf(component);
		if (!body || change.size() != body->Velocity.size()) return;
		for (size_t i = 0; i < change.size(); i++) body->Velocity[i] += change[i];
		component.Runtime->Asleep = false;
	}

	bool SoftBodySystem::SetVelocity(SoftBodyComponent& component, const glm::vec3& velocity, const glm::vec3& spin) {
		SoftBody* body = BodyOf(component);
		if (!body) { component.StartVelocity = velocity; return true; }   // (just made: it leaves with it)
		body->SetVelocity(velocity, spin);
		component.Runtime->Asleep = false;
		return true;
	}

	bool SoftBodySystem::GetVelocity(const SoftBodyComponent& component, glm::vec3& velocity) {
		const SoftBody* body = BodyOf(component);
		if (body) velocity = body->LinearVelocity();
		return body != nullptr;
	}

	int SoftBodySystem::Blast(const glm::vec3& center, float radius, float force, float upwards) {
		if (!m_Running) return 0;
		int count = 0;
		for (auto e : m_Context->Registry->view<SoftBodyComponent>()) {
			auto& component = m_Context->Registry->get<SoftBodyComponent>(e);
			SoftBody* body = BodyOf(component);
			if (!body) continue;
			// Each point by its share of the mass, as if it were on its own: the near side gets more
			bool moved = false;
			for (size_t i = 0; i < body->Position.size(); i++) {
				glm::vec3 d = body->Position[i] - center;
				const float l = glm::length(d);
				if (l > radius) continue;
				d = l > 1e-4f ? d / l : glm::vec3(0.0f, 1.0f, 0.0f);
				d.y += upwards;
				body->Velocity[i] += d * (force * (1.0f - l / radius) / body->Mass());
				moved = true;
			}
			if (!moved) continue;
			component.Runtime->Asleep = false;
			body->Still = 0.0f;
			count++;
		}
		return count;
	}

	SoftBodySystem::Status SoftBodySystem::StatusOf(const SoftBodyComponent& component) {
		Status status;
		const SoftBodyRuntime* rt = component.Runtime.get();
		if (!rt || !rt->Shape->Ready()) return status;
		const SoftLattice& lattice = *rt->Shape->Lattice();
		status.Ready = true;
		status.Possible = !lattice.Empty();
		status.Closed = lattice.Closed;
		status.Cells = static_cast<int>(lattice.Cells.size());
		status.Points = static_cast<int>(lattice.Points.size());
		status.Mass = std::max(component.Density, 0.1f) * lattice.Volume;
		status.Milliseconds = rt->Shape->Milliseconds();
		if (rt->Body) { status.Asleep = rt->Asleep; status.Volume = rt->Body->Volume(); status.Mass = rt->Body->Mass(); }
		return status;
	}

	void SoftBodySystem::CellsOf(Scene& scene, Entity entity, std::vector<glm::vec3>& lines, std::vector<glm::vec3>& attached) {
		auto& component = entity.GetComponent<SoftBodyComponent>();
		const SoftBodyRuntime* rt = component.Runtime.get();
		if (!rt || !rt->Shape->Ready() || rt->Shape->Lattice()->Empty()) return;
		const SoftLattice& lattice = *rt->Shape->Lattice();
		std::vector<glm::vec3> points = rt->Body ? rt->Body->Position : lattice.Points;
		if (!rt->Body) {
			const TransformComponent pose = scene.GetWorldPose(entity);
			const glm::quat turn(pose.Rotation);
			for (glm::vec3& p : points) p = pose.Translation + turn * p;
		}
		// The edges of the faces that only one cell has
		static constexpr int kFaces[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
		std::map<std::array<uint32_t, 4>, std::pair<int, std::array<uint32_t, 4>>> faces;
		for (const auto& cell : lattice.Cells)
			for (const auto& f : kFaces) {
				const std::array<uint32_t, 4> around{ cell[f[0]], cell[f[1]], cell[f[2]], cell[f[3]] };
				auto key = around;
				std::sort(key.begin(), key.end());
				auto& face = faces[key];
				face.first++;
				face.second = around;
			}
		std::vector<std::pair<uint32_t, uint32_t>> edges;
		for (const auto& [key, face] : faces) {
			if (face.first != 1) continue;
			for (int i = 0; i < 4; i++) edges.push_back(std::minmax(face.second[i], face.second[(i + 1) % 4]));
		}
		std::sort(edges.begin(), edges.end());
		edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
		for (const auto& [a, b] : edges) { lines.push_back(points[a]); lines.push_back(points[b]); }
		if (rt->Body) { for (const auto& anchor : rt->Body->Anchors) attached.push_back(points[anchor.Point]); return; }
		if (component.Attached == SoftBodyComponent::Hold::Nothing) return;
		float low = std::numeric_limits<float>::max(), high = -low;
		for (const glm::vec3& p : lattice.Points) { low = std::min(low, p.y); high = std::max(high, p.y); }
		for (size_t i = 0; i < points.size(); i++) if (IsAttached(component, lattice.Points[i], rt->Shape->GetKey().Scale, low, high, lattice.CellSize.y)) attached.push_back(points[i]);
	}

}
