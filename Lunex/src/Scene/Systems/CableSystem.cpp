#include "stpch.h"
#include "CableSystem.h"

#include "Core/JobSystem/JobSystem.h"
#include "Physics/BodyOwner.h"
#include "Physics/Cable/RopeLimit.h"
#include "Physics/Physics.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/Systems/Cloth/ClothColliders.h"
#include "Scene/Systems/ForceFieldSystem.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex {

	namespace {
		constexpr float kStill = 0.03f;       // m/s: slower than this it lies still
		constexpr float kSleeps = 0.7f;       // seconds still

		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { static_cast<float>(v.x()), static_cast<float>(v.y()), static_cast<float>(v.z()) }; }

		struct Around : btBroadphaseAabbCallback {
			std::vector<btCollisionObject*> Objects;
			bool process(const btBroadphaseProxy* proxy) override {
				auto* object = static_cast<btCollisionObject*>(proxy->m_clientObject);
				if (object && object->hasContactResponse() && !BodyOwner::IsSoft(object) && !BodyOwner::IsLooseFirm(object)) Objects.push_back(object);
				return true;
			}
		};

		btDiscreteDynamicsWorld* World() {
			PhysicsWorld* world = PhysicsCore::Get().GetWorld();
			return world ? world->GetDynamicsWorld() : nullptr;
		}

		Entity EndOf(Scene& scene, Entity entity, uint64_t id) { return id ? scene.GetEntityByUUID(id) : entity; }

		float LengthFor(const CableComponent& cable, const glm::vec3& from, const glm::vec3& to) {
			return std::max(cable.Length > 0.0f ? cable.Length : glm::distance(from, to) * (1.0f + std::max(cable.Slack, 0.0f)), 0.01f);
		}

		// As it hangs with nothing in its way
		std::vector<glm::vec3> Resting(const CableComponent& cable, const glm::vec3& from, const glm::vec3& to, float length) {
			const int count = std::clamp(cable.Segments, 2, 256);
			if (!cable.Loose) return CableRope::Hang(from, to, length, count);
			std::vector<glm::vec3> points;
			for (int i = 0; i <= count; i++) points.push_back(from - glm::vec3(0.0f, length * static_cast<float>(i) / static_cast<float>(count), 0.0f));
			return points;
		}
	}

	bool CableSystem::Ends(Scene& scene, Entity entity, glm::vec3& from, glm::vec3& to) {
		const auto& cable = entity.GetComponent<CableComponent>();
		const Entity a = EndOf(scene, entity, cable.From), b = EndOf(scene, entity, cable.To);
		if (!a || !b) return false;
		from = glm::vec3(scene.GetWorldTransform(a) * glm::vec4(cable.FromAnchor, 1.0f));
		to = glm::vec3(scene.GetWorldTransform(b) * glm::vec4(cable.ToAnchor, 1.0f));
		return true;
	}

	float CableSystem::LengthOf(Scene& scene, Entity entity) {
		const auto& cable = entity.GetComponent<CableComponent>();
		if (cable.Runtime) return cable.Runtime->Length;
		glm::vec3 from, to;
		return Ends(scene, entity, from, to) ? LengthFor(cable, from, to) : cable.Length;
	}

	std::vector<glm::vec3> CableSystem::LineOf(Scene& scene, Entity entity) {
		const auto& cable = entity.GetComponent<CableComponent>();
		if (cable.Runtime) {
			std::vector<glm::vec3> points = cable.Runtime->Rope.Points();
			const std::vector<glm::vec3> rest = cable.Runtime->Other.Points();
			points.insert(points.end(), rest.begin(), rest.end());
			return points;
		}
		glm::vec3 from, to;
		if (!Ends(scene, entity, from, to)) return {};
		return Resting(cable, from, to, LengthFor(cable, from, to));
	}

	void CableSystem::SetLength(CableComponent& cable, float metres) {
		cable.Length = std::max(metres, 0.01f);
		if (!cable.Runtime || cable.Runtime->Cut) return;
		cable.Runtime->Length = cable.Length;
		cable.Runtime->Rope.SetLength(cable.Length);
		cable.Runtime->Still = 0.0f;
	}

	void CableSystem::Push(CableComponent& cable, const glm::vec3& at, const glm::vec3& speed, float radius) {
		if (!cable.Runtime) return;
		cable.Runtime->Rope.Push(at, speed, radius);
		cable.Runtime->Other.Push(at, speed, radius);
		cable.Runtime->Still = 0.0f;
	}

	void CableSystem::Blast(CableComponent& cable, const glm::vec3& from, float radius, float speed) {
		if (!cable.Runtime) return;
		cable.Runtime->Rope.Blast(from, speed, radius);
		cable.Runtime->Other.Blast(from, speed, radius);
		cable.Runtime->Still = 0.0f;
	}

	bool CableSystem::Meets(const CableComponent& cable, const glm::vec3& from, const glm::vec3& direction, float& distance, float& at) {
		if (!cable.Runtime) return false;
		// (thin things are hard to point at: a little more than its thickness, and more the farther it is)
		bool met = false;
		size_t before = 0;
		const float all = static_cast<float>(std::max<size_t>(cable.Runtime->Rope.Points().size() + cable.Runtime->Other.Points().size(), 2) - (cable.Runtime->Cut ? 2 : 1));
		for (const CableRope* rope : { &cable.Runtime->Rope, &cable.Runtime->Other }) {
			const std::vector<glm::vec3> p = rope->Points();
			for (size_t i = 0; i + 1 < p.size(); i++) {
				const glm::vec3 u = p[i + 1] - p[i], w = p[i] - from;
				const float a = glm::dot(u, u), b = glm::dot(u, direction), d = glm::dot(u, w), e = glm::dot(direction, w), bottom = a - b * b;
				const float s = std::clamp(bottom > 1e-9f ? (b * e - d) / bottom : 0.0f, 0.0f, 1.0f), t = glm::dot(p[i] + u * s - from, direction);
				if (t <= 0.0f || t >= distance) continue;
				if (glm::distance(p[i] + u * s, from + direction * t) > std::max(cable.Radius * 1.3f, 0.006f * t)) continue;
				distance = t;
				at = (static_cast<float>(before + i) + s) / all;
				met = true;
			}
			before += p.empty() ? 0 : p.size() - 1;
		}
		return met;
	}

	bool CableSystem::Hold(CableComponent& cable, const glm::vec3& point) {
		if (!cable.Runtime) return false;
		LetGo(cable);
		CableRope* best = nullptr;
		int which = -1;
		float nearest = std::numeric_limits<float>::max();
		for (CableRope* rope : { &cable.Runtime->Rope, &cable.Runtime->Other }) {
			const std::vector<glm::vec3> p = rope->Points();
			for (size_t i = 0; i < p.size(); i++) if (const float d = glm::distance(p[i], point); d < nearest) { nearest = d; best = rope; which = static_cast<int>(i); }
		}
		if (!best) return false;
		best->Grab(which);
		return true;
	}

	bool CableSystem::MoveHeld(CableComponent& cable, const glm::vec3& to, glm::vec3& at) {
		if (!cable.Runtime) return false;
		for (CableRope* rope : { &cable.Runtime->Rope, &cable.Runtime->Other }) {
			if (rope->Empty() || rope->Grabbed() < 0) continue;
			rope->MoveHand(to);
			at = rope->At(rope->Grabbed());
			cable.Runtime->Still = 0.0f;
			return true;
		}
		return false;
	}

	void CableSystem::LetGo(CableComponent& cable) {
		if (cable.Runtime) for (CableRope* rope : { &cable.Runtime->Rope, &cable.Runtime->Other }) rope->Grab(-1);
	}

	// ========================================================================
	// START, STOP
	// ========================================================================

	void CableSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->OwningScene || !IsPhysicsActiveInMode(mode)) return;
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->AddTick(this);
	}

	void CableSystem::OnRuntimeStop() {
		if (!m_Context || !m_Context->Registry) return;
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->RemoveTick(this);
		// (Simulate runs in the scene of the editor: it hangs again as it did)
		for (auto e : m_Context->Registry->view<CableComponent>()) m_Context->Registry->get<CableComponent>(e).Runtime.reset();
	}

	// ========================================================================
	// THE BODIES AT ITS ENDS
	// ========================================================================

	void CableSystem::BeforeStep(btDiscreteDynamicsWorld&, float dt) {
		auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>();
		if (!physics) return;
		for (auto e : m_Context->Registry->view<CableComponent, TransformComponent>()) {
			auto& cable = m_Context->Registry->get<CableComponent>(e);
			if (!cable.Holds || cable.Loose || !cable.Runtime || cable.Runtime->Cut) continue;
			Entity entity{ e, m_Context->OwningScene };
			struct End { btRigidBody* Body = nullptr; btVector3 At; } ends[2];
			bool here = true;
			for (int i = 0; i < 2; i++) {
				Entity of = EndOf(*m_Context->OwningScene, entity, i ? cable.To : cable.From);
				if (!of) { here = false; break; }
				const glm::vec3 anchor = i ? cable.ToAnchor : cable.FromAnchor;
				btTransform place;
				btRigidBody* body = physics->BodyOf(of, place);
				if (body && !body->isStaticOrKinematicObject()) {
					// (where the body is in this step: the entity gets there after the last one)
					const glm::vec3 scale = m_Context->OwningScene->GetWorldPose(of).Scale;
					ends[i] = { body, place * Bt(anchor * scale) };
				}
				else ends[i].At = Bt(glm::vec3(m_Context->OwningScene->GetWorldTransform(of) * glm::vec4(anchor, 1.0f)));
			}
			if (!here || (!ends[0].Body && !ends[1].Body) || ends[0].Body == ends[1].Body) continue;
			const float most = cable.BreakForce * dt;
			if (HoldWithRope(ends[0].Body, ends[0].At, ends[1].Body, ends[1].At, cable.Runtime->Length, dt, most) > most && most > 0.0f) cable.CutRequested = 0.5f;
		}
	}

	// ========================================================================
	// EVERY FRAME
	// ========================================================================

	void CableSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto& registry = *m_Context->Registry;
		Scene& scene = *m_Context->OwningScene;
		const bool runs = IsPhysicsActiveInMode(mode);
		const float dt = std::min(static_cast<float>(ts), 1.0f / 30.0f);
		auto view = registry.view<CableComponent, TransformComponent, MeshComponent>();
		if (view.begin() == view.end()) return;
		const ForceFields fields = runs ? ForceFieldSystem::Gather(scene, ForceField::Cloth) : ForceFields();

		for (auto e : view) {
			auto& cable = registry.get<CableComponent>(e);
			cable.BrokeThisFrame = false;
			glm::vec3 from, to;
			if (!Ends(scene, { e, &scene }, from, to)) {
				// (what held it is gone: it falls from there)
				if (!cable.Runtime || cable.Runtime->Rope.Empty()) continue;
				from = cable.Runtime->From;
				to = cable.Runtime->To;
			}
			const bool made = cable.Runtime != nullptr;
			if (!made) cable.Runtime = std::make_shared<CableRuntime>();
			CableRuntime& rt = *cable.Runtime;
			if (!runs || !made || rt.Rope.Empty()) {
				const glm::vec4 look(cable.Slack, cable.Length, static_cast<float>(cable.Segments), cable.Loose ? 1.0f : 0.0f);
				if (!made || rt.Rope.Empty() || rt.From != from || rt.To != to || rt.Look != look) {
					rt.Length = LengthFor(cable, from, to);
					rt.Rope.Make(Resting(cable, from, to, rt.Length), rt.Length);
					rt.From = from; rt.To = to; rt.Look = look;
				}
			}
			if (runs && dt > 0.0f) Simulate(e, cable, fields, dt);
			Show(e, cable);
		}
	}

	void CableSystem::Simulate(entt::entity e, CableComponent& cable, const ForceFields& fields, float dt) {
		Scene& scene = *m_Context->OwningScene;
		CableRuntime& rt = *cable.Runtime;
		Entity entity{ e, &scene };
		glm::vec3 from = rt.From, to = rt.To;
		const Entity a = EndOf(scene, entity, cable.From), b = EndOf(scene, entity, cable.To);
		if (a) from = glm::vec3(scene.GetWorldTransform(a) * glm::vec4(cable.FromAnchor, 1.0f));
		if (b) to = glm::vec3(scene.GetWorldTransform(b) * glm::vec4(cable.ToAnchor, 1.0f));

		if (cable.CutRequested >= 0.0f) {
			if (!rt.Cut) {
				rt.Other = rt.Rope.CutAt(cable.CutRequested);
				rt.Cut = !rt.Other.Empty();
				cable.BrokeThisFrame = rt.Cut;
				rt.Still = 0.0f;
			}
			cable.CutRequested = -1.0f;
		}

		// What is near
		std::vector<Cloth::Collider> colliders;
		btDiscreteDynamicsWorld* world = World();
		glm::vec3 mn(glm::min(from, to)), mx(glm::max(from, to));
		for (const CableRope* rope : { &rt.Rope, &rt.Other })
			for (const glm::vec3& p : rope->Points()) { mn = glm::min(mn, p); mx = glm::max(mx, p); }
		Around around;
		bool stirred = false;
		if (world && cable.Collides) {
			const glm::vec3 margin(cable.Radius + 0.1f);
			world->getBroadphase()->aabbTest(Bt(mn - margin), Bt(mx + margin), around);
			// (it does not touch what it is tied to: it begins inside)
			std::erase_if(around.Objects, [&](btCollisionObject* o) { const entt::entity owner = BodyOwner::Of(o); return owner == e || (a && owner == static_cast<entt::entity>(a)) || (b && owner == static_cast<entt::entity>(b)); });
			for (const btCollisionObject* o : around.Objects) stirred |= !o->isStaticObject() && o->isActive();
		}
		const ForceFields near_ = fields.Empty() ? ForceFields() : ForceFieldSystem::For(fields, ForceField::Cloth, mn, mx, world);

		const bool moved = glm::distance(from, rt.From) > 1e-4f || glm::distance(to, rt.To) > 1e-4f;
		// (a slow one adds up until it is seen to move)
		if (moved) { rt.From = from; rt.To = to; }
		const bool holdFrom = static_cast<bool>(a), holdTo = !cable.Loose && b;
		if (moved || stirred || !near_.Empty() || holdFrom != rt.HeldFrom || holdTo != rt.HeldTo) rt.Still = 0.0f;
		rt.HeldFrom = holdFrom;
		rt.HeldTo = holdTo;
		if (rt.Still > kSleeps) return;

		if (!around.Objects.empty()) {
			const glm::vec3 reach(cable.Radius + std::max(rt.Rope.Fastest(), rt.Other.Fastest()) * dt + 0.5f);
			colliders = Cloth::Gather(around.Objects, mn - reach, mx + reach, cable.Radius);
		}
		const glm::vec3 gravity = (world ? Glm(world->getGravity()) : glm::vec3(0.0f, -9.81f, 0.0f)) * cable.GravityScale;
		const auto forces = [&](const glm::vec3& position, const glm::vec3& velocity) {
			glm::vec3 a = gravity;
			if (near_.Empty()) return a;
			const FieldEffect at = near_.At(position);
			return a + at.Push + (at.Air - velocity * at.Blow) * cable.AirDrag - velocity * at.Thick;
		};
		const auto hits = [&](const glm::vec3& before, glm::vec3& now) {
			bool any = false;
			const float slip = 1.0f - std::clamp(cable.Friction, 0.0f, 1.0f);
			for (const Cloth::Collider& c : colliders) {
				glm::vec3 normal;
				if (c.Type == Cloth::Collider::Kind::Primitive) {
					float distance;
					btVector3 n;
					if (!Cloth::PrimitiveDistance(c.Shape, c.Inverse * Bt(now), distance, n) || distance >= cable.Radius) continue;
					normal = Glm(c.Transform.getBasis() * n);
					now += normal * (cable.Radius - distance);
				}
				else {
					const glm::vec3 move = now - before;
					const float length = glm::length(move);
					const glm::vec3 way = length > 1e-6f ? move / length : glm::vec3(0.0f, -1.0f, 0.0f);
					glm::vec3 point;
					if (!Cloth::Sweep(c, before - way * cable.Radius, now + way * cable.Radius, point, normal)) continue;
					if (glm::dot(normal, way) > 0.0f) normal = -normal;
					now = point + normal * cable.Radius;
				}
				const glm::vec3 slide = (now - before) - normal * glm::dot(now - before, normal);
				now -= slide * (1.0f - slip);
				any = true;
			}
			return any;
		};

		const CableRope::Settings settings{ .Stiffness = cable.Stiffness, .Damping = cable.Damping, .Substeps = 6 };
		rt.Rope.Hold(holdFrom ? &from : nullptr, holdTo && !rt.Cut ? &to : nullptr);
		rt.Rope.Step(dt, settings, forces, hits);
		if (rt.Cut) {
			rt.Other.Hold(nullptr, holdTo ? &to : nullptr);
			rt.Other.Step(dt, settings, forces, hits);
		}
		rt.Still = std::max(rt.Rope.Fastest(), rt.Other.Fastest()) < kStill ? rt.Still + dt : 0.0f;
	}

	// ========================================================================
	// ITS TUBE
	// ========================================================================

	void CableSystem::Show(entt::entity e, CableComponent& cable) {
		CableRuntime& rt = *cable.Runtime;
		auto& mesh = m_Context->Registry->get<MeshComponent>(e);
		const glm::mat4 world = m_Context->OwningScene->GetWorldTransform({ e, m_Context->OwningScene });
		const int sides = std::clamp(cable.Sides, 3, 32);
		const glm::vec2 look(cable.Radius, cable.Tile);

		std::vector<glm::vec3> parts[2] = { rt.Rope.Points(), rt.Cut ? rt.Other.Points() : std::vector<glm::vec3>() };
		const bool same = rt.Shown && rt.DrawnCount[0] == parts[0].size() && rt.DrawnCount[1] == parts[1].size() && rt.DrawnSides == sides;
		std::vector<glm::vec3> all = parts[0];
		all.insert(all.end(), parts[1].begin(), parts[1].end());
		if (same && mesh.MeshModel == rt.Shown && rt.DrawnPoints == all && rt.DrawnFrom == world && glm::vec2(rt.DrawnLook) == look) return;

		// In the space of the entity, whatever its scale is
		const glm::mat4 inverse = glm::inverse(world);
		const glm::mat3 normals = glm::transpose(glm::mat3(world));
		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;
		for (const auto& points : parts) {
			std::vector<Vertex> tube = CableTube::Vertices(points, std::max(cable.Radius, 1e-3f), sides, cable.Tile);
			for (Vertex& v : tube) {
				v.Position = glm::vec3(inverse * glm::vec4(v.Position, 1.0f));
				v.Normal = glm::normalize(normals * v.Normal);
				v.Tangent = glm::normalize(glm::mat3(inverse) * v.Tangent);
				v.Bitangent = glm::normalize(glm::mat3(inverse) * v.Bitangent);
			}
			if (!same) {
				const uint32_t first = static_cast<uint32_t>(vertices.size());
				for (uint32_t i : CableTube::Indices(points.size(), sides)) indices.push_back(first + i);
			}
			vertices.insert(vertices.end(), tube.begin(), tube.end());
		}
		if (vertices.empty()) return;
		if (same) rt.Shown->GetMeshes()[0]->UpdateVertices(std::move(vertices));
		else {
			auto tube = CreateRef<Mesh>(vertices, indices);
			tube->SetDynamic();
			rt.Shown = Model::CreateFromMeshes({ tube });
		}
		mesh.MeshModel = rt.Shown;
		rt.DrawnPoints = std::move(all);
		rt.DrawnCount[0] = parts[0].size();
		rt.DrawnCount[1] = parts[1].size();
		rt.DrawnSides = sides;
		rt.DrawnFrom = world;
		rt.DrawnLook = look;
	}

}
