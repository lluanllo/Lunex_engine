#include "stpch.h"
#include "ClothSystem.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Physics/Physics.h"
#include "Resources/Mesh/Model.h"
#include "Core/JobSystem/JobSystem.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Lunex {

	namespace {
		glm::vec3 FromBt(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		btVector3 ToBt(const glm::vec3& v) { return btVector3(v.x, v.y, v.z); }

		// Hash of a quantized position (vertices welded into particles)
		uint64_t CellKey(const glm::ivec3& c) {
			return (static_cast<uint64_t>(static_cast<uint32_t>(c.x) & 0x1FFFFF)) | (static_cast<uint64_t>(static_cast<uint32_t>(c.y) & 0x1FFFFF) << 21) |
				(static_cast<uint64_t>(static_cast<uint32_t>(c.z) & 0x1FFFFF) << 42);
		}

		struct OverlapCallback : public btBroadphaseAabbCallback {
			std::vector<btCollisionObject*> Objects;
			bool process(const btBroadphaseProxy* proxy) override {
				auto* obj = static_cast<btCollisionObject*>(proxy->m_clientObject);
				if (obj && obj->hasContactResponse()) Objects.push_back(obj);
				return true;
			}
		};

		// Signed distance of a point to a convex primitive in its local space. False = shape not handled analytically
		bool PrimitiveDistance(const btCollisionShape* shape, const btVector3& p, float& distance, btVector3& normal) {
			switch (shape->getShapeType()) {
				case SPHERE_SHAPE_PROXYTYPE: {
					const float r = static_cast<const btSphereShape*>(shape)->getRadius();
					const float len = p.length();
					normal = len > 1e-6f ? p / len : btVector3(0, 1, 0);
					distance = len - r;
					return true;
				}
				case BOX_SHAPE_PROXYTYPE: {
					const btVector3 h = static_cast<const btBoxShape*>(shape)->getHalfExtentsWithMargin();
					const btVector3 q(btFabs(p.x()) - h.x(), btFabs(p.y()) - h.y(), btFabs(p.z()) - h.z());
					const btVector3 sign(p.x() < 0 ? -1.0f : 1.0f, p.y() < 0 ? -1.0f : 1.0f, p.z() < 0 ? -1.0f : 1.0f);
					if (q.x() <= 0 && q.y() <= 0 && q.z() <= 0) {
						if (q.x() > q.y() && q.x() > q.z()) { normal = btVector3(sign.x(), 0, 0); distance = q.x(); }
						else if (q.y() > q.z()) { normal = btVector3(0, sign.y(), 0); distance = q.y(); }
						else { normal = btVector3(0, 0, sign.z()); distance = q.z(); }
					}
					else {
						const btVector3 o(btMax(q.x(), btScalar(0)) * sign.x(), btMax(q.y(), btScalar(0)) * sign.y(), btMax(q.z(), btScalar(0)) * sign.z());
						distance = o.length();
						normal = distance > 1e-6f ? o / distance : btVector3(0, 1, 0);
					}
					return true;
				}
				case CAPSULE_SHAPE_PROXYTYPE: {
					const auto* c = static_cast<const btCapsuleShape*>(shape);
					const int up = c->getUpAxis();
					btVector3 q = p;
					q[up] -= btClamped(p[up], -c->getHalfHeight(), c->getHalfHeight());
					const float len = q.length();
					btVector3 side(0, 0, 0);
					side[(up + 1) % 3] = 1;
					normal = len > 1e-6f ? q / len : side;
					distance = len - c->getRadius();
					return true;
				}
				case CYLINDER_SHAPE_PROXYTYPE: {
					const auto* c = static_cast<const btCylinderShape*>(shape);
					const int up = c->getUpAxis();
					const btVector3 h = c->getHalfExtentsWithMargin();
					btVector3 radial = p;
					radial[up] = 0;
					const float len = radial.length();
					const float dr = len - h[(up + 1) % 3], dy = btFabs(p[up]) - h[up];
					btVector3 rn(0, 0, 0);
					if (len > 1e-6f) rn = radial / len; else rn[(up + 1) % 3] = 1;
					btVector3 yn(0, 0, 0);
					yn[up] = p[up] < 0 ? -1.0f : 1.0f;
					if (dr <= 0 && dy <= 0) { if (dr > dy) { distance = dr; normal = rn; } else { distance = dy; normal = yn; } }
					else {
						const btVector3 o = rn * btMax(dr, 0.0f) + yn * btMax(dy, 0.0f);
						distance = o.length();
						normal = distance > 1e-6f ? o / distance : yn;
					}
					return true;
				}
				default: return false;
			}
		}
	}

	void ClothSystem::OnAttach(SceneContext& context) { m_Context = &context; }
	void ClothSystem::OnDetach() { m_Context = nullptr; }

	void ClothSystem::OnRuntimeStart(SceneMode mode) {
		if (!IsPhysicsActiveInMode(mode) || !m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<ClothComponent, TransformComponent>())
			Build(e, m_Context->Registry->get<ClothComponent>(e));
	}

	void ClothSystem::OnRuntimeStop() {
		if (!m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<ClothComponent>()) {
			auto& cloth = m_Context->Registry->get<ClothComponent>(e);
			if (!cloth.Runtime) continue;
			// The scene may be the editor one (simulate): give the source mesh back
			if (auto* mesh = m_Context->Registry->try_get<MeshComponent>(e)) mesh->MeshModel = cloth.Runtime->Source;
			cloth.Runtime.reset();
		}
	}

	Ref<Model> ClothSystem::CreateGrid(const ClothComponent& cloth) {
		const int nx = std::clamp(cloth.SegmentsX, 1, 128), ny = std::clamp(cloth.SegmentsY, 1, 128);
		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;
		for (int y = 0; y <= ny; y++)
			for (int x = 0; x <= nx; x++) {
				Vertex v;
				v.TexCoords = { static_cast<float>(x) / nx, static_cast<float>(y) / ny };
				v.Position = { (v.TexCoords.x - 0.5f) * cloth.Size.x, (v.TexCoords.y - 0.5f) * cloth.Size.y, 0.0f };
				v.Normal = { 0.0f, 0.0f, 1.0f };
				v.Tangent = { 1.0f, 0.0f, 0.0f };
				v.Bitangent = { 0.0f, 1.0f, 0.0f };
				vertices.push_back(v);
			}
		for (int y = 0; y < ny; y++)
			for (int x = 0; x < nx; x++) {
				const uint32_t a = y * (nx + 1) + x, b = a + 1, c = a + nx + 1, d = c + 1;
				// Alternating diagonals: no preferred folding direction
				if ((x + y) & 1) indices.insert(indices.end(), { a, b, d, a, d, c });
				else indices.insert(indices.end(), { a, b, c, b, d, c });
			}
		return Model::CreateFromMeshes({ CreateRef<Mesh>(vertices, indices) });
	}

	void ClothSystem::Build(entt::entity e, ClothComponent& cloth) {
		auto& registry = *m_Context->Registry;
		Entity entity{ e, m_Context->OwningScene };
		auto* mesh = registry.try_get<MeshComponent>(e);
		if (!mesh) return;

		auto rt = std::make_shared<ClothRuntime>();
		rt->Source = mesh->MeshModel;
		const Ref<Model> base = cloth.GenerateGrid ? CreateGrid(cloth) : mesh->MeshModel;
		if (!base || base->GetMeshes().empty()) return;

		// One private mesh with every submesh
		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;
		for (const auto& m : base->GetMeshes()) {
			const uint32_t offset = static_cast<uint32_t>(vertices.size());
			vertices.insert(vertices.end(), m->GetVertices().begin(), m->GetVertices().end());
			for (uint32_t i : m->GetIndices()) indices.push_back(offset + i);
		}
		if (vertices.size() > 40000) { LNX_LOG_WARN("Cloth '{0}': the mesh has too many vertices ({1})", entity.GetName(), vertices.size()); return; }
		auto renderMesh = CreateRef<Mesh>(vertices, indices);
		renderMesh->SetDynamic();
		rt->Render = Model::CreateFromMeshes({ renderMesh });

		// Weld vertices into particles
		const glm::mat4 world = m_Context->OwningScene->GetWorldTransform(entity);
		std::unordered_map<uint64_t, uint32_t> weld;
		rt->VertexParticle.resize(vertices.size());
		for (size_t i = 0; i < vertices.size(); i++) {
			const glm::ivec3 cell(glm::round(vertices[i].Position * 5000.0f));
			auto [it, inserted] = weld.try_emplace(CellKey(cell), static_cast<uint32_t>(rt->Particles.size()));
			if (inserted) {
				ClothRuntime::Particle p;
				p.Position = p.Previous = glm::vec3(world * glm::vec4(vertices[i].Position, 1.0f));
				rt->Particles.push_back(p);
			}
			rt->VertexParticle[i] = it->second;
		}
		const size_t count = rt->Particles.size();
		const float invMass = static_cast<float>(count) / std::max(cloth.Mass, 1e-3f);
		for (auto& p : rt->Particles) p.InvMass = invMass;

		// Edges from the triangles; bending = distance between the opposite corners of two triangles
		std::unordered_map<uint64_t, uint32_t> edges;
		std::vector<std::vector<uint32_t>> opposite;
		auto edgeKey = [](uint32_t a, uint32_t b) { if (a > b) std::swap(a, b); return (static_cast<uint64_t>(a) << 32) | b; };
		for (size_t t = 0; t + 2 < indices.size(); t += 3) {
			const uint32_t v[3] = { rt->VertexParticle[indices[t]], rt->VertexParticle[indices[t + 1]], rt->VertexParticle[indices[t + 2]] };
			const uint32_t tri = static_cast<uint32_t>(rt->Triangles.size() / 3);
			rt->Triangles.insert(rt->Triangles.end(), { v[0], v[1], v[2] });
			if (v[0] == v[1] || v[1] == v[2] || v[0] == v[2]) continue;
			for (int k = 0; k < 3; k++) {
				const uint32_t a = v[k], b = v[(k + 1) % 3], c = v[(k + 2) % 3];
				auto [it, inserted] = edges.try_emplace(edgeKey(a, b), static_cast<uint32_t>(rt->Stretch.size()));
				if (inserted) {
					rt->Stretch.push_back({ a, b, glm::distance(rt->Particles[a].Position, rt->Particles[b].Position) });
					rt->EdgeTriangles.emplace_back();
					opposite.emplace_back();
				}
				rt->EdgeTriangles[it->second].push_back(tri);
				opposite[it->second].push_back(c);
			}
		}
		rt->TriangleAlive.assign(rt->Triangles.size() / 3, true);
		for (const auto& o : opposite)
			if (o.size() == 2 && o[0] != o[1]) rt->Bend.push_back({ o[0], o[1], glm::distance(rt->Particles[o[0]].Position, rt->Particles[o[1]].Position) });

		// Pins: in local space of the mesh (top = +Y side, or -Z for flat XZ meshes)
		glm::vec3 mn(1e30f), mx(-1e30f);
		for (const auto& v : vertices) { mn = glm::min(mn, v.Position); mx = glm::max(mx, v.Position); }
		const glm::vec3 size = mx - mn;
		const bool flatXZ = size.y < 0.05f * std::max(size.x, size.z);
		auto u = [&](const glm::vec3& p) { return (p.x - mn.x) / std::max(size.x, 1e-5f); };
		auto v = [&](const glm::vec3& p) { return flatXZ ? 1.0f - (p.z - mn.z) / std::max(size.z, 1e-5f) : (p.y - mn.y) / std::max(size.y, 1e-5f); };
		Entity target;
		if (cloth.PinTarget != 0) target = m_Context->OwningScene->GetEntityByUUID(cloth.PinTarget);
		const glm::mat4 pinWorld = glm::inverse(m_Context->OwningScene->GetWorldTransform(target ? target : entity));
		for (size_t i = 0; i < vertices.size(); i++) {
			const float x = u(vertices[i].Position), y = v(vertices[i].Position);
			const bool left = x < 0.001f, right = x > 0.999f, top = y > 0.999f, bottom = y < 0.001f;
			bool pinned = false;
			switch (cloth.Pins) {
				case ClothComponent::PinMode::None: break;
				case ClothComponent::PinMode::TopEdge: pinned = top; break;
				case ClothComponent::PinMode::TopCorners: pinned = top && (left || right); break;
				case ClothComponent::PinMode::LeftEdge: pinned = left; break;
				case ClothComponent::PinMode::FourCorners: pinned = (top || bottom) && (left || right); break;
				case ClothComponent::PinMode::AllEdges: pinned = top || bottom || left || right; break;
			}
			if (!pinned) continue;
			auto& p = rt->Particles[rt->VertexParticle[i]];
			p.InvMass = 0.0f;
			p.PinLocal = glm::vec3(pinWorld * glm::vec4(p.Position, 1.0f));
		}

		mesh->MeshModel = rt->Render;
		cloth.Runtime = rt;
	}

	struct ClothSystem::Work {
		entt::entity Entity{ entt::null };
		ClothComponent* Cloth = nullptr;
		glm::mat4 PinWorld{ 1.0f };
		glm::vec3 Gravity{ 0.0f, -9.81f, 0.0f };
		OverlapCallback Overlap;
		struct Push { btRigidBody* Body; btVector3 Impulse, At; };
		std::vector<Push> Pushes;
	};

	void ClothSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		if (!IsPhysicsActiveInMode(mode)) {
			// Edit: the grid that will be simulated
			for (auto e : m_Context->Registry->view<ClothComponent, MeshComponent>()) {
				auto& cloth = m_Context->Registry->get<ClothComponent>(e);
				auto& mesh = m_Context->Registry->get<MeshComponent>(e);
				if (!cloth.GenerateGrid) continue;
				const glm::vec4 key(cloth.Size, static_cast<float>(cloth.SegmentsX), static_cast<float>(cloth.SegmentsY));
				if (!cloth.Preview || cloth.PreviewKey != key) { cloth.Preview = CreateGrid(cloth); cloth.PreviewKey = key; }
				mesh.MeshModel = cloth.Preview;
			}
			return;
		}
		const float dt = std::min(static_cast<float>(ts), 1.0f / 30.0f);
		if (dt <= 0.0f) return;
		std::vector<Work> work;
		for (auto e : m_Context->Registry->view<ClothComponent, TransformComponent, MeshComponent>()) {
			auto& cloth = m_Context->Registry->get<ClothComponent>(e);
			if (!cloth.Runtime) Build(e, cloth);   // spawned while running
			if (!cloth.Runtime) continue;
			Work w;
			w.Entity = e;
			w.Cloth = &cloth;
			Prepare(w);
			work.push_back(std::move(w));
		}
		// Every cloth on its own; what they do to the bodies is applied afterwards, in order
		if (work.size() > 1) {
			auto counter = JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(work.size()), [&work, dt](uint32_t i) { Step(work[i], dt); }, 1, JobPriority::High);
			JobSystem::Get().Wait(counter);
		}
		else if (!work.empty()) Step(work[0], dt);
		for (Work& w : work) {
			for (const Work::Push& p : w.Pushes) { p.Body->activate(); p.Body->applyImpulse(p.Impulse, p.At); }
			UpdateMesh(w.Entity, *w.Cloth);
		}
	}

	void ClothSystem::Prepare(Work& work) {
		ClothComponent& cloth = *work.Cloth;
		auto& particles = cloth.Runtime->Particles;
		const entt::entity e = work.Entity;

		// Pinned particles follow the entity (or the pin target)
		Entity entity{ e, m_Context->OwningScene };
		Entity target;
		if (cloth.PinTarget != 0) target = m_Context->OwningScene->GetEntityByUUID(cloth.PinTarget);
		work.PinWorld = m_Context->OwningScene->GetWorldTransform(target ? target : entity);

		// Colliders near the cloth
		btDiscreteDynamicsWorld* world = nullptr;
		if (PhysicsWorld* pw = PhysicsCore::Get().GetWorld()) world = pw->GetDynamicsWorld();
		OverlapCallback& overlap = work.Overlap;
		if (world) {
			work.Gravity = FromBt(world->getGravity());
			glm::vec3 mn(1e30f), mx(-1e30f);
			for (const auto& p : particles) { mn = glm::min(mn, p.Position); mx = glm::max(mx, p.Position); }
			const glm::vec3 margin(cloth.Thickness + 0.25f);
			world->getBroadphase()->aabbTest(ToBt(mn - margin), ToBt(mx + margin), overlap);
			const void* own = reinterpret_cast<void*>(static_cast<intptr_t>(e));
			std::erase_if(overlap.Objects, [own](btCollisionObject* o) { return o->getUserPointer() == own && static_cast<intptr_t>(reinterpret_cast<intptr_t>(own)) != 0; });
		}

	}

	void ClothSystem::Step(Work& work, float dt) {
		ClothComponent& cloth = *work.Cloth;
		ClothRuntime& rt = *cloth.Runtime;
		auto& particles = rt.Particles;
		const glm::mat4& pinWorld = work.PinWorld;
		const glm::vec3 gravity = work.Gravity;
		const OverlapCallback& overlap = work.Overlap;
		const int substeps = std::clamp(cloth.Substeps, 1, 32);
		const float h = dt / substeps;
		rt.Time += dt;

		const glm::vec3 windBase = cloth.Wind;
		const float turbulence = cloth.WindTurbulence;
		const float stretchAlpha = cloth.StretchCompliance / (h * h);
		const float bendAlpha = cloth.BendCompliance / (h * h);
		const float drag = std::exp(-cloth.Damping * h);

		for (int s = 0; s < substeps; s++) {
			// Aerodynamics: each triangle catches the wind relative to its own motion
			if (glm::length(windBase) > 1e-4f || cloth.AirDrag > 0.0f) {
				for (size_t t = 0; t < rt.TriangleAlive.size(); t++) {
					if (!rt.TriangleAlive[t]) continue;
					auto& a = particles[rt.Triangles[t * 3]]; auto& b = particles[rt.Triangles[t * 3 + 1]]; auto& c = particles[rt.Triangles[t * 3 + 2]];
					const glm::vec3 n = glm::cross(b.Position - a.Position, c.Position - a.Position);
					const float area2 = glm::length(n);
					if (area2 < 1e-8f) continue;
					const glm::vec3 center = (a.Position + b.Position + c.Position) / 3.0f;
					const float gust = 1.0f + turbulence * (std::sin(center.x * 1.7f + rt.Time * 3.1f) + std::sin(center.z * 2.3f + center.y * 1.1f + rt.Time * 4.7f)) * 0.5f;
					const glm::vec3 rel = windBase * gust - (a.Velocity + b.Velocity + c.Velocity) / 3.0f;
					const glm::vec3 unit = n / area2;
					const glm::vec3 force = unit * glm::dot(unit, rel) * (area2 * 0.5f) * cloth.AirDrag;
					for (auto* p : { &a, &b, &c }) p->Velocity += force * (p->InvMass * h / 3.0f);
				}
			}
			// Integrate
			const float pinT = static_cast<float>(s + 1) / substeps;
			for (auto& p : particles) {
				p.Previous = p.Position;
				if (p.InvMass == 0.0f) {
					const glm::vec3 goal = glm::vec3(pinWorld * glm::vec4(p.PinLocal, 1.0f));
					p.Position += (goal - p.Position) * (1.0f / static_cast<float>(substeps - s));
					(void)pinT;
					continue;
				}
				p.Velocity = (p.Velocity + gravity * cloth.GravityScale * h) * drag;
				const float speed = glm::length(p.Velocity);
				if (speed > 60.0f) p.Velocity *= 60.0f / speed;
				p.Position += p.Velocity * h;
			}
			// Distance constraints (XPBD)
			auto solve = [&](std::vector<ClothRuntime::Edge>& edges, float alpha, bool tear) {
				for (size_t i = 0; i < edges.size(); i++) {
					auto& edge = edges[i];
					if (edge.Broken) continue;
					auto& a = particles[edge.A]; auto& b = particles[edge.B];
					const float w = a.InvMass + b.InvMass;
					if (w == 0.0f) continue;
					glm::vec3 d = b.Position - a.Position;
					const float len = glm::length(d);
					if (len < 1e-7f) continue;
					if (tear && cloth.Tearable && len > edge.Rest * cloth.TearStretch) {
						// Torn: the triangles around the edge open up
						edge.Broken = true;
						rt.TornEdges++;
						for (uint32_t t : rt.EdgeTriangles[i]) rt.TriangleAlive[t] = false;
						rt.IndicesDirty = true;
						continue;
					}
					const float lambda = (len - edge.Rest) / (w + alpha);
					d *= lambda / len;
					a.Position += d * a.InvMass;
					b.Position -= d * b.InvMass;
				}
			};
			solve(rt.Stretch, stretchAlpha, true);
			solve(rt.Bend, bendAlpha, false);

			// Colliders
			for (btCollisionObject* obj : overlap.Objects) {
				const btTransform& objXf = obj->getWorldTransform();
				btRigidBody* body = btRigidBody::upcast(obj);
				auto collide = [&](const btCollisionShape* shape, const btTransform& xf) {
					const btTransform inv = xf.inverse();
					float d;
					btVector3 n;
					if (!PrimitiveDistance(shape, btVector3(0, 0, 0), d, n)) {
						// Meshes / hulls: sweep every particle along its motion
						for (auto& p : particles) {
							if (p.InvMass == 0.0f) continue;
							glm::vec3 move = p.Position - p.Previous;
							const float len = glm::length(move);
							const glm::vec3 dir = len > 1e-6f ? move / len : glm::vec3(0.0f, -1.0f, 0.0f);
							const glm::vec3 from = p.Previous - dir * cloth.Thickness, to = p.Position + dir * cloth.Thickness;
							btCollisionWorld::ClosestRayResultCallback hit(ToBt(from), ToBt(to));
							btCollisionWorld::rayTestSingle(btTransform(btQuaternion::getIdentity(), ToBt(from)), btTransform(btQuaternion::getIdentity(), ToBt(to)), obj, shape, xf, hit);
							if (!hit.hasHit()) continue;
							glm::vec3 normal = FromBt(hit.m_hitNormalWorld);
							if (glm::dot(normal, dir) > 0.0f) normal = -normal;
							p.Position = FromBt(hit.m_hitPointWorld) + normal * cloth.Thickness;
							const glm::vec3 slide = (p.Position - p.Previous) - normal * glm::dot(p.Position - p.Previous, normal);
							p.Position -= slide * cloth.Friction;
						}
						return;
					}
					for (auto& p : particles) {
						if (p.InvMass == 0.0f) continue;
						const btVector3 local = inv * ToBt(p.Position);
						if (!PrimitiveDistance(shape, local, d, n) || d >= cloth.Thickness) continue;
						const glm::vec3 normal = FromBt(xf.getBasis() * n);
						const float depth = cloth.Thickness - d;
						p.Position += normal * depth;
						// Friction relative to the moving surface
						glm::vec3 surface(0.0f);
						if (body) surface = FromBt(body->getVelocityInLocalPoint(ToBt(p.Position) - objXf.getOrigin())) * h;
						const glm::vec3 motion = (p.Position - p.Previous) - surface;
						const glm::vec3 slide = motion - normal * glm::dot(motion, normal);
						p.Position -= slide * std::min(cloth.Friction, 1.0f);
						// Dynamic bodies feel the cloth
						if (body && cloth.PushBodies && !body->isStaticOrKinematicObject()) {
							const float impulse = std::min(depth / h, 4.0f) / p.InvMass;
							work.Pushes.push_back({ body, ToBt(-normal * impulse), ToBt(p.Position) - objXf.getOrigin() });
						}
					}
				};
				const btCollisionShape* shape = obj->getCollisionShape();
				if (shape->isCompound()) {
					const auto* compound = static_cast<const btCompoundShape*>(shape);
					for (int i = 0; i < compound->getNumChildShapes(); i++) collide(compound->getChildShape(i), objXf * compound->getChildTransform(i));
				}
				else collide(shape, objXf);
			}

			// Self collision: particles closer than the thickness push each other apart
			if (cloth.SelfCollision && (s & 1) == 0) {
				const float cell = std::max(cloth.Thickness * 2.0f, 1e-3f);
				std::unordered_map<uint64_t, std::vector<uint32_t>> grid;
				grid.reserve(particles.size());
				for (uint32_t i = 0; i < particles.size(); i++) grid[CellKey(glm::ivec3(glm::floor(particles[i].Position / cell)))].push_back(i);
				for (uint32_t i = 0; i < particles.size(); i++) {
					const glm::ivec3 c(glm::floor(particles[i].Position / cell));
					for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
						auto it = grid.find(CellKey(c + glm::ivec3(x, y, z)));
						if (it == grid.end()) continue;
						for (uint32_t j : it->second) {
							if (j <= i) continue;
							auto& a = particles[i]; auto& b = particles[j];
							const float w = a.InvMass + b.InvMass;
							glm::vec3 d = b.Position - a.Position;
							const float len = glm::length(d);
							if (w == 0.0f || len >= cell || len < 1e-6f) continue;
							d *= (cell - len) / len * 0.5f / w;
							a.Position -= d * a.InvMass;
							b.Position += d * b.InvMass;
						}
					}
				}
			}

			for (auto& p : particles) p.Velocity = (p.Position - p.Previous) / h;
		}
	}

	void ClothSystem::UpdateMesh(entt::entity e, ClothComponent& cloth) {
		ClothRuntime& rt = *cloth.Runtime;
		const Ref<Mesh>& mesh = rt.Render->GetMeshes()[0];
		Entity entity{ e, m_Context->OwningScene };
		const glm::mat4 inv = glm::inverse(m_Context->OwningScene->GetWorldTransform(entity));

		std::vector<glm::vec3> positions(rt.Particles.size()), normals(rt.Particles.size(), glm::vec3(0.0f));
		for (size_t i = 0; i < positions.size(); i++) positions[i] = glm::vec3(inv * glm::vec4(rt.Particles[i].Position, 1.0f));
		for (size_t t = 0; t < rt.TriangleAlive.size(); t++) {
			if (!rt.TriangleAlive[t]) continue;
			const uint32_t a = rt.Triangles[t * 3], b = rt.Triangles[t * 3 + 1], c = rt.Triangles[t * 3 + 2];
			const glm::vec3 n = glm::cross(positions[b] - positions[a], positions[c] - positions[a]);
			normals[a] += n; normals[b] += n; normals[c] += n;
		}
		std::vector<Vertex> vertices = mesh->GetVertices();
		for (size_t i = 0; i < vertices.size(); i++) {
			const uint32_t p = rt.VertexParticle[i];
			Vertex& v = vertices[i];
			v.Position = positions[p];
			const float len = glm::length(normals[p]);
			if (len > 1e-8f) v.Normal = normals[p] / len;
			glm::vec3 t = v.Tangent - v.Normal * glm::dot(v.Normal, v.Tangent);
			if (glm::dot(t, t) > 1e-6f) v.Tangent = glm::normalize(t);
			v.Bitangent = glm::cross(v.Normal, v.Tangent);
		}
		mesh->UpdateVertices(std::move(vertices));

		if (rt.IndicesDirty) {
			rt.IndicesDirty = false;
			const std::vector<uint32_t>& all = mesh->GetIndices();
			// Rebuild from the source order: removed triangles become degenerate (index count stays constant)
			std::vector<uint32_t> indices = all;
			for (size_t t = 0; t < rt.TriangleAlive.size(); t++)
				if (!rt.TriangleAlive[t]) indices[t * 3] = indices[t * 3 + 1] = indices[t * 3 + 2] = 0;
			mesh->UpdateIndices(std::move(indices));
		}
	}

}
