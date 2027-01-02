#include "stpch.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "WaterSystem.h"

#include "Core/JobSystem/JobSystem.h"
#include "Navigation/NavGeometry.h"
#include "Physics/BodyOwner.h"
#include "Physics/Physics.h"
#include "Physics/SoftBody/SoftColliders.h"
#include "Physics/Water/SpillShape.h"
#include "Physics/Water/WaterField.h"
#include "Physics/Water/WaterShape.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/RouteSystem.h"
#include "Scene/Systems/SoftBodySystem.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>

namespace Lunex {

	namespace {
		constexpr float kLift = 4.0f;            // times its weight that water pushes something up at most
		constexpr float kLookAgain = 0.25f;      // seconds between two looks at the ground, editing
		constexpr int kJetLines = 48, kJetSides = 12;

		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		// (jets and spills have no surface to be under)
		bool IsSheet(const WaterComponent& c) { return c.Kind == WaterComponent::Shape::Lake || c.Kind == WaterComponent::Shape::River; }
		uint64_t NextId() { static uint64_t s_Next = 0; return ++s_Next; }

		struct Hasher {
			uint64_t Value = 14695981039346656037ull;
			template<class T> void Add(const T& value) {
				const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
				for (size_t i = 0; i < sizeof(T); i++) Value = (Value ^ bytes[i]) * 1099511628211ull;
			}
		};

		// The waves of the wind: a few of different lengths, each at the speed its length has
		struct WindWaves {
			static constexpr int kCount = 6;
			std::array<glm::vec4, kCount> Of{};      // how much the phase grows with x and with z, the phase now, metres
			bool Any = false;

			WindWaves() = default;
			WindWaves(const WaterComponent& c, double time) {
				if (!(c.Waves > 1e-4f) || !IsSheet(c)) return;
				Any = true;
				static constexpr float kLength[kCount] = { 1.0f, 0.71f, 0.53f, 0.37f, 0.29f, 0.19f }, kTurn[kCount] = { 0.0f, 0.55f, -0.42f, 0.95f, -0.8f, 0.25f };
				float sum = 0.0f;
				for (float l : kLength) sum += l;
				const float length = std::max(c.WaveLength, c.CellSize * 2.0f), wind = glm::radians(c.Wind);
				for (int i = 0; i < kCount; i++) {
					const float k = 6.2831853f / (length * kLength[i]), a = wind + kTurn[i];
					const double turns = std::sqrt(9.81 * k * std::tanh(k * std::max(c.Depth, 0.05f))) * time + i * 1.7;
					Of[i] = { std::sin(a) * k, -std::cos(a) * k, static_cast<float>(std::fmod(turns, 6.283185307179586)), c.Waves * kLength[i] / sum };
				}
			}
			float At(const glm::vec3& p, float depth) const {
				if (!Any) return 0.0f;
				float h = 0.0f;
				for (const glm::vec4& w : Of) h += w.w * std::sin(p.x * w.x + p.z * w.y - w.z);
				return h * std::clamp(depth * 2.0f, 0.0f, 1.0f);   // (they die on the shore)
			}
		};

		// Where the water of a jet is as it flies, at equal times
		std::vector<glm::vec3> JetPath(const WaterComponent& c, const glm::mat4& place, int pieces) {
			const glm::vec3 from(place[3]), velocity = glm::mat3(place) * glm::vec3(0.0f, 0.0f, -std::max(c.Speed, 0.05f));
			std::vector<glm::vec3> path(static_cast<size_t>(pieces) + 1);
			for (int i = 0; i <= pieces; i++) {
				const float t = std::max(c.Reach, 0.05f) * static_cast<float>(i) / static_cast<float>(pieces);
				path[i] = from + velocity * t + glm::vec3(0.0f, -0.5f * 9.81f * t * t, 0.0f);
			}
			return path;
		}

		// What a worker finds out: how the ground is under it
		struct Making {
			WaterShape Shape;
			WaterField Field;
			std::function<std::vector<glm::vec3>()> Ground;
			float Depth = 1.0f, Speed = 0.0f;
			bool OnlyBasins = false;
			std::vector<glm::vec3> Path;        // of a jet
			float Stops = 1.0f;                 // where the ground stops it, 0..1
			bool Spills = false;
			std::vector<float> Low;             // of a spill: how far under its sheet the ground is
			uint64_t Key = 0;
			Ref<JobCounter> Pending;

			void Run() {
				const std::vector<glm::vec3> corners = Ground();
				Ground = nullptr;
				if (!Path.empty()) { Stops = Stop(corners); return; }
				std::vector<float> depths = Shape.Depths(corners, Depth);
				if (Spills) { Low = std::move(depths); return; }
				if (OnlyBasins) depths = Shape.OnlyBasins(std::move(depths), WaterField::kDry);
				Field.Build(Shape.Across(), Shape.Along(), Shape.Cell(), depths);
				SetSpeed(Shape, Field, Speed);
				Field.Calm();
			}
			static void SetSpeed(const WaterShape& shape, WaterField& field, float speed) {
				std::vector<float> slope(static_cast<size_t>(shape.Along()));
				for (int y = 0; y < shape.Along(); y++) slope[y] = shape.Slope(y);
				field.SetCurrent(speed, slope);
			}
			float Stop(const std::vector<glm::vec3>& corners) const {
				const float pieces = static_cast<float>(Path.size() - 1);
				for (size_t i = 0; i + 1 < Path.size(); i++) {
					const glm::vec3 from = Path[i], d = Path[i + 1] - from, lo = glm::min(from, Path[i + 1]), hi = glm::max(from, Path[i + 1]);
					float nearest = 2.0f;
					for (size_t t = 0; t + 2 < corners.size(); t += 3) {
						const glm::vec3 &a = corners[t], &b = corners[t + 1], &c = corners[t + 2];
						if (glm::any(glm::lessThan(glm::max(a, glm::max(b, c)), lo)) || glm::any(glm::greaterThan(glm::min(a, glm::min(b, c)), hi))) continue;
						const glm::vec3 e1 = b - a, e2 = c - a, p = glm::cross(d, e2);
						const float det = glm::dot(e1, p);
						if (std::abs(det) < 1e-12f) continue;
						const glm::vec3 s = from - a, q = glm::cross(s, e1);
						const float u = glm::dot(s, p) / det, v = glm::dot(d, q) / det, w = glm::dot(e2, q) / det;
						if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && w >= 0.0f && w <= 1.0f) nearest = std::min(nearest, w);
					}
					if (nearest <= 1.0f) return (static_cast<float>(i) + nearest) / pieces;
				}
				return 1.0f;
			}
		};
	}

	struct WaterRuntime {
		std::shared_ptr<Making> Next;            // being found out
		WaterShape Shape;
		WaterField Field;
		uint64_t Key = 0;
		WaterShape Built;                        // the last one that was asked for
		uint64_t ShapeKey = 0, MadeKey = 0;      // of it, and of the one the ground was measured for
		bool Ready = false, NoCurve = false;
		float Speed = 0.0f;                      // of the current it has
		WindWaves Waves;
		WaterSurface Surface;
		int Bodies = 0;
		double Milliseconds = 0.0;
		// A jet
		float Stops = 1.0f;
		// A spill: its sheet is only where the ground was looked for
		std::vector<float> Low;
		SpillShape Spill;
		glm::vec3 MadeWith{ 0.0f };              // its width, thickness and speed
		int End = 0;                             // the line where it goes into other water, or its last one
		float LookForEnd = 0.0f;                 // seconds
		// Both
		WaterTap Tap;
		// What is heard
		std::vector<WaterSystem::Dive> Dives;

		void MakeSpill(const WaterComponent& c) {
			const glm::vec3 with(c.Width, c.Radius, c.Speed);
			if (with == MadeWith && !Spill.Empty()) return;
			MadeWith = with;
			Spill = SpillShape::Make(Shape, Low, c.Width, c.Radius, c.Speed);
			End = std::max(static_cast<int>(Spill.Rows().size()) - 1, 0);
			LookForEnd = 0.0f;
		}

		glm::vec3 Up(float along) const { return Shape.IsRiver() ? Shape.RowAt(along).Up : glm::vec3(0.0f, 1.0f, 0.0f); }
		float Height(const glm::vec2& at, const glm::vec3& on) const { return Field.Height(at) + Waves.At(on, Field.Depth(at)); }
		// How far under its surface a point is. False: it is not over it nor in it
		bool Under(const glm::vec3& point, glm::vec2& at, float& under, float& depth) const {
			if (!Shape.Find(point, at)) return false;
			depth = Field.Depth(at);
			if (depth <= 0.0f) return false;
			const glm::vec3 on = Shape.PointAt(at), up = Up(at.y);
			under = glm::dot(on - point, up) + Height(at, on);
			return under <= depth + 0.25f;       // (deeper it is under the ground it flows on)
		}
		glm::vec3 InWorld(const glm::vec2& at, const glm::vec2& flow) const {
			const WaterShape::Row row = Shape.RowAt(at.y);
			return row.Right * flow.x + row.Forward * flow.y;
		}
	};

	// A body as points spread inside of it
	struct WaterSystem::Points {
		const btCollisionShape* Shape = nullptr;
		glm::vec3 Size{ 0.0f };                  // of its box: a shape can be made again in the same place
		std::vector<glm::vec3> At;               // in its space
		float Volume = 0.0f, Side = 0.1f;        // of each
		mutable double Wet = -1e9;               // when it was last in water
	};

	// ========================================================================
	// LIFE
	// ========================================================================

	WaterSystem::WaterSystem() = default;
	WaterSystem::~WaterSystem() = default;

	// (scripts and scene files may say anything)
	static float DensityOf(const WaterComponent& c) { return c.Density > 1.0f ? c.Density : 1.0f; }

	void WaterSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		if (m_Context->Registry) m_Context->Registry->on_destroy<WaterComponent>().connect<&WaterSystem::OnRemoved>(this);
	}

	void WaterSystem::OnDetach() {
		OnRuntimeStop();
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<WaterComponent>().disconnect<&WaterSystem::OnRemoved>(this);
		m_Context = nullptr;
	}

	void WaterSystem::OnRemoved(entt::registry& registry, entt::entity e) { registry.get<WaterComponent>(e).Runtime.reset(); }

	PreloadStep WaterSystem::OnPreload() {
		bool waiting = false;
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			auto& component = m_Context->Registry->get<WaterComponent>(e);
			Prepare(e, component, false);
			waiting |= component.Runtime && component.Runtime->Next;
		}
		return waiting ? PreloadStep::Waiting : PreloadStep::Done;
	}

	void WaterSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !IsPhysicsActiveInMode(mode)) return;
		auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>();
		if (!physics) return;
		physics->EnsureStarted(mode);
		physics->AddTick(this);
		m_Running = true;
		// (bodies fall through water that is not there yet)
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			auto& c = m_Context->Registry->get<WaterComponent>(e);
			Prepare(e, c, true);
			if (!c.Runtime) continue;
			c.Runtime->Dives.clear();
			c.Runtime->Tap.Reset(c.Flowing && !c.StartsEmpty);
			c.Runtime->Tap.Set(c.Flowing, m_Time, 1.0);
		}
	}

	void WaterSystem::OnRuntimeStop() {
		if (!m_Running) return;
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->RemoveTick(this);
		m_Running = false;
		m_Points.clear();
		// The scene may be the one of the editor (Simulate): still again
		for (auto e : m_Context->Registry->view<WaterComponent>())
			if (auto& rt = m_Context->Registry->get<WaterComponent>(e).Runtime) { rt->Field.Calm(); rt->Bodies = 0; rt->Milliseconds = 0.0; }
	}

	void WaterSystem::WorldClosing(btDiscreteDynamicsWorld& world) { m_Points.clear(); }

	void WaterSystem::Prepare(entt::entity e, WaterComponent& c, bool wait) {
		Scene& scene = *m_Context->OwningScene;
		const Entity entity{ e, &scene };
		if (!c.Runtime) { c.Runtime = std::make_shared<WaterRuntime>(); c.Runtime->Surface.Id = NextId(); if (m_Running) c.Runtime->Tap.Reset(c.Flowing && !c.StartsEmpty); }
		WaterRuntime& rt = *c.Runtime;
		const auto arrived = [&] {
			if (!rt.Next || (rt.Next->Pending && !JobSystem::Get().Poll(rt.Next->Pending))) return;
			Making& made = *rt.Next;
			rt.Stops = made.Stops;
			if (made.Path.empty()) {
				// (the ground moved, or the water did: what was moving on it goes on)
				if (m_Running && rt.Ready) made.Field.TakeWaves(rt.Field);
				rt.Shape = std::move(made.Shape);
				rt.Low = std::move(made.Low);
				rt.Spill = SpillShape();
				rt.Field = std::move(made.Field);
				rt.Speed = made.Speed;
			}
			rt.Key = made.Key;
			rt.Ready = true;
			rt.Next.reset();
		};
		arrived();

		const TransformComponent pose = scene.GetWorldPose(entity);
		const glm::mat4 place = glm::translate(glm::mat4(1.0f), pose.Translation) * glm::mat4_cast(glm::quat(pose.Rotation));
		if (rt.Next) {
			if (!wait) return;
			JobSystem::Get().Wait(rt.Next->Pending);
			arrived();
		}

		auto next = std::make_shared<Making>();
		next->Depth = std::max(c.Depth, 0.05f);
		Hasher key;
		next->OnlyBasins = c.OnlyBasins && c.Kind == WaterComponent::Shape::Lake;
		key.Add(c.Kind); key.Add(next->Depth); key.Add(next->OnlyBasins);
		glm::vec3 lo, hi;
		rt.NoCurve = false;
		if (c.Kind == WaterComponent::Shape::Jet) {
			if (m_Running && rt.Ready) return;   // (the physics world says where it ends)
			next->Path = JetPath(c, place, kJetLines);
			lo = hi = next->Path.front();
			for (const glm::vec3& p : next->Path) { lo = glm::min(lo, p); hi = glm::max(hi, p); key.Add(p); }
		}
		else if (c.Kind == WaterComponent::Shape::River || c.Kind == WaterComponent::Shape::Spill) {
			const Entity curve = c.Curve ? scene.GetEntityByUUID(c.Curve) : entity;
			if (!curve || !Entity(curve).HasComponent<CurveComponent>()) { rt.NoCurve = true; rt.Ready = false; rt.Key = 0; rt.Surface.Look.Grid = glm::ivec4(0); return; }
			const Math::Spline line = RouteSystem::CurveOf(scene, curve);
			const float step = std::max({ c.CellSize, 0.05f, line.Length() / 8192.0f });
			std::vector<glm::vec3> points;
			for (float at = 0.0f; at < line.Length(); at += step) points.push_back(line.PositionAt(at));
			points.push_back(line.PositionAt(line.Length()));
			for (const glm::vec3& p : points) key.Add(p);
			key.Add(c.Width);
			next->Spills = c.Kind == WaterComponent::Shape::Spill;
			if (next->Spills) { next->Depth = SpillShape::Reach(c.Radius) * 2.0f; key.Add(next->Depth); }
			else key.Add(c.CellSize);
			if (key.Value != rt.ShapeKey || rt.Built.Empty()) {
				rt.Built = next->Spills ? SpillShape::Sheet(points, c.Width, c.Radius) : WaterShape::River(points, c.Width, c.CellSize);
				rt.ShapeKey = key.Value;
			}
			next->Speed = c.Speed;
		}
		else {
			key.Add(place); key.Add(c.Size); key.Add(c.CellSize);
			if (key.Value != rt.ShapeKey || rt.Built.Empty()) { rt.Built = WaterShape::Lake(place, c.Size, c.CellSize); rt.ShapeKey = key.Value; }
		}
		if (next->Path.empty()) {
			if (rt.Built.Empty()) { rt.NoCurve = true; rt.Ready = false; rt.Key = 0; rt.Surface.Look.Grid = glm::ivec4(0); return; }
			if (m_Running && rt.Ready && rt.MadeKey == rt.ShapeKey) return;   // (playing, the ground stays where it is)
			next->Shape = rt.Built;
			next->Shape.Bounds(lo, hi);
		}
		// What is above can put it in the shade of a rock, however high its top is
		lo.y -= next->Depth;
		hi.y += 200.0f;
		key.Add(Navigation::GroundSignature(scene, lo, hi));
		if (rt.Ready && key.Value == rt.Key) return;
		rt.MadeKey = rt.ShapeKey;
		next->Key = key.Value;
		next->Ground = Navigation::GroundLater(scene, lo, hi);
		rt.Next = next;
		if (JobSystem::IsInitialized()) {
			next->Pending = JobSystem::Get().CreateCounter(1);
			JobSystem::Get().ScheduleIO([next] { next->Run(); }, next->Pending);
			if (!wait) return;
			JobSystem::Get().Wait(next->Pending);
		}
		else next->Run();
		arrived();
	}

	// ========================================================================
	// A STEP OF THE WORLD
	// ========================================================================

	const WaterSystem::Points& WaterSystem::PointsOf(btRigidBody& body) {
		btVector3 lo, hi;
		body.getCollisionShape()->getAabb(btTransform::getIdentity(), lo, hi);
		const glm::vec3 from = Glm(lo), size = glm::max(Glm(hi) - from, glm::vec3(1e-3f));
		auto& slot = m_Points[&body];
		if (slot && slot->Shape == body.getCollisionShape() && glm::distance(slot->Size, size) < 1e-4f) return *slot;
		slot = std::make_unique<Points>();
		Points& points = *slot;
		points.Shape = body.getCollisionShape();
		points.Size = size;
		const float side = std::cbrt(size.x * size.y * size.z / 48.0f);
		const glm::ivec3 n = glm::clamp(glm::ivec3(glm::round(size / side)), glm::ivec3(1), glm::ivec3(8));
		const glm::vec3 cell = size / glm::vec3(n);
		const glm::mat4 world = [&] { glm::mat4 m; body.getWorldTransform().getOpenGLMatrix(&m[0][0]); return m; }();
		btVector3 boxLo, boxHi;
		body.getAabb(boxLo, boxHi);
		const SoftColliderSet inside = GatherSoftColliders({ &body }, Glm(boxLo) - 0.1f, Glm(boxHi) + 0.1f, 0.0f);
		glm::vec3 normal;
		float depth;
		for (int z = 0; z < n.z; z++) for (int y = 0; y < n.y; y++) for (int x = 0; x < n.x; x++) {
			const glm::vec3 p = from + (glm::vec3(x, y, z) + 0.5f) * cell, at(world * glm::vec4(p, 1.0f));
			for (const auto& collider : inside.Colliders)
				if (collider->Touch(at, at, 0.0f, normal, depth)) { points.At.push_back(p); break; }
		}
		// (too thin for any point to be in it)
		const float whole = cell.x * cell.y * cell.z;
		if (points.At.empty()) { points.At.push_back(from + size * 0.5f); points.Volume = size.x * size.y * size.z * 0.5f; }
		else points.Volume = whole;
		points.Side = std::cbrt(points.Volume);
		return points;
	}

	void WaterSystem::BeforeStep(btDiscreteDynamicsWorld& world, float dt) {
		std::vector<WaterRuntime*> moving;
		std::vector<WaterField::Settings> how;
		m_Time += dt;
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			auto& c = m_Context->Registry->get<WaterComponent>(e);
			WaterRuntime* rt = c.Runtime.get();
			if (rt && !IsSheet(c)) rt->Tap.Set(c.Flowing, m_Time, std::max(c.Reach, rt->Spill.Seconds()) + 2.0);
			if (!rt || !rt->Ready || !IsSheet(c)) continue;
			rt->Bodies = 0;
			rt->Waves = WindWaves(c, m_Time);
			if (c.Kind == WaterComponent::Shape::River && c.Speed != rt->Speed) { rt->Speed = c.Speed; Making::SetSpeed(rt->Shape, rt->Field, c.Speed); }
			moving.push_back(rt);
			how.push_back({ static_cast<float>(world.getGravity().length()), std::max(c.Damping, 0.0f), c.FoamLife, c.Turbulence, c.Kind == WaterComponent::Shape::River, c.Kind == WaterComponent::Shape::Lake && c.OpenEdges });
		}
		MoveJets(world, dt);
		MoveSpills(world, dt);
		if (moving.empty()) return;
		if (const ForceFields fields = ForceFieldSystem::Gather(*m_Context->OwningScene, ForceField::Water); !fields.Empty())
			for (WaterRuntime* rt : moving) {
				glm::vec3 lo, hi;
				rt->Shape.Bounds(lo, hi);
				const ForceFields near_ = fields.Near(ForceField::Water, lo, hi + glm::vec3(0.0f, 0.5f, 0.0f));
				if (near_.Empty()) continue;
				std::vector<WaterField::Breeze> breeze(static_cast<size_t>(rt->Shape.CellCount()));
				for (int y = 0; y < rt->Shape.Along(); y++) {
					const WaterShape::Row row = rt->Shape.RowAt((static_cast<float>(y) + 0.5f) * rt->Shape.Cell().y);
					for (int x = 0; x < rt->Shape.Across(); x++) {
						// (a hand over the water: the air does not blow in it)
						const FieldEffect at = near_.At(rt->Shape.CellCenter(x, y) + row.Up * 0.15f);
						if (!at.Any()) continue;
						WaterField::Breeze& b = breeze[static_cast<size_t>(y) * rt->Shape.Across() + x];
						b.Air = { glm::dot(at.Air, row.Right), glm::dot(at.Air, row.Forward) };
						b.Push = { glm::dot(at.Push, row.Right), glm::dot(at.Push, row.Forward) };
						b.Blow = at.Blow;
					}
				}
				rt->Field.Blow(breeze, dt);
			}
		MoveBodies(world, dt);
		MoveSoft(static_cast<float>(world.getGravity().length()), dt);
		const auto step = [&](uint32_t i) {
			const auto t = std::chrono::high_resolution_clock::now();
			moving[i]->Field.Step(dt, how[i]);
			moving[i]->Milliseconds = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - t).count();
		};
		if (moving.size() > 1 && JobSystem::IsInitialized())
			JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(moving.size()), step, 1, JobPriority::High));
		else for (uint32_t i = 0; i < moving.size(); i++) step(i);
	}

	void WaterSystem::MoveBodies(btDiscreteDynamicsWorld& world, float dt) {
		struct Wet { glm::vec3 At; glm::vec2 In; float Volume, Share; };
		std::vector<Wet> wet;
		const float gravity = static_cast<float>(world.getGravity().length());
		auto& bodies = world.getNonStaticRigidBodies();
		if (m_Points.size() > static_cast<size_t>(bodies.size()) * 2 + 64) m_Points.clear();
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			auto& c = m_Context->Registry->get<WaterComponent>(e);
			WaterRuntime* rt = c.Runtime.get();
			if (!rt || !rt->Ready || !c.Floats || !IsSheet(c)) continue;
			glm::vec3 lo, hi;
			rt->Shape.Bounds(lo, hi);
			lo.y -= c.Depth;
			hi.y += 1.0f;
			for (int b = 0; b < bodies.size(); b++) {
				btRigidBody* body = bodies[b];
				if (BodyOwner::IsSoft(body) || BodyOwner::IsHitBox(body) || !body->hasContactResponse()) continue;
				btVector3 min, max;
				body->getAabb(min, max);
				if (glm::any(glm::greaterThan(Glm(min), hi)) || glm::any(glm::lessThan(Glm(max), lo))) continue;
				const Points& points = PointsOf(*body);
				const btTransform& place = body->getWorldTransform();
				wet.clear();
				float volume = 0.0f;
				for (const glm::vec3& local : points.At) {
					Wet w;
					w.At = Glm(place * Bt(local));
					float under, depth;
					if (!rt->Under(w.At, w.In, under, depth)) continue;
					w.Share = std::clamp(under / points.Side + 0.5f, 0.0f, 1.0f);
					if (w.Share <= 0.0f) continue;
					w.Volume = points.Volume * w.Share;
					volume += w.Volume;
					wet.push_back(w);
				}
				if (wet.empty()) continue;
				rt->Bodies++;
				if (m_Time - points.Wet > 0.4 && rt->Dives.size() < 16) {
					// It has just fallen in
					const float falls = -glm::dot(Glm(body->getLinearVelocity()), rt->Up(wet.front().In.y));
					if (falls > 1.0f) rt->Dives.push_back({ wet.front().At, std::min(falls / 7.0f, 1.0f) * std::clamp(std::cbrt(volume) * 2.5f, 0.15f, 1.0f) });
				}
				points.Wet = m_Time;
				for (const Wet& w : wet) rt->Field.Displace(w.In, w.Volume);
				if (body->isStaticOrKinematicObject()) continue;
				if (!body->isActive()) {
					if (rt->Field.Quiet() && !rt->Waves.Any) continue;
					body->activate(true);
				}
				const float mass = 1.0f / static_cast<float>(body->getInvMass());
				const float lift = std::min(1.0f, kLift * mass / (DensityOf(c) * volume));
				// Down the side of the wave it is on
				const glm::vec2 cell = rt->Shape.Cell(), at = wet[wet.size() / 2].In;
				const glm::vec2 climb = glm::clamp(glm::vec2(rt->Field.Height(at + glm::vec2(cell.x, 0.0f)) - rt->Field.Height(at - glm::vec2(cell.x, 0.0f)),
					rt->Field.Height(at + glm::vec2(0.0f, cell.y)) - rt->Field.Height(at - glm::vec2(0.0f, cell.y))) / (2.0f * cell), glm::vec2(-0.5f), glm::vec2(0.5f));
				const glm::vec3 up = glm::normalize(rt->Up(at.y) - rt->InWorld(at, climb));
				const btVector3 center = body->getCenterOfMassPosition();
				const float longest = std::max({ points.Size.x, points.Size.y, points.Size.z });
				for (const Wet& w : wet) {
					const btVector3 arm = Bt(w.At) - center;
					body->applyImpulse(Bt(up * (DensityOf(c) * w.Volume * gravity * dt * lift)), arm);
					const glm::vec3 slip = rt->InWorld(w.In, rt->Field.Velocity(w.In)) - Glm(body->getVelocityInLocalPoint(arm));
					const float speed = glm::length(slip);
					if (speed < 1e-4f) continue;
					// Never more than what makes that point go with the water
					const float held = 1.0f - std::exp(-std::max(c.Drag, 0.0f) * (0.8f + 1.2f * speed / longest) * dt);
					const float eases = static_cast<float>(body->computeImpulseDenominator(Bt(w.At), Bt(slip / speed)));
					const glm::vec3 push = slip * (held * std::min(DensityOf(c) * w.Volume, 1.0f / std::max(eases, 1e-9f)));
					body->applyImpulse(Bt(push), arm);
					const WaterShape::Row row = rt->Shape.RowAt(w.In.y);
					rt->Field.Push(w.In, glm::vec2(glm::dot(push, row.Right), glm::dot(push, row.Forward)) * (-1.0f / DensityOf(c)));
					if (w.Share < 1.0f && speed > 1.0f) rt->Field.Splash(w.In, points.Side, 0.0f, std::min(speed - 1.0f, 6.0f) * 0.8f * dt);
				}
			}
		}
	}

	// Soft bodies already are points
	void WaterSystem::MoveSoft(float gravity, float dt) {
		for (auto e : m_Context->Registry->view<SoftBodyComponent>()) {
			auto& soft = m_Context->Registry->get<SoftBodyComponent>(e);
			const SoftBody* body = SoftBodySystem::BodyIn(soft);
			if (!body || body->Position.empty()) continue;
			glm::vec3 lo, hi;
			body->Bounds(lo, hi);
			for (auto w : m_Context->Registry->view<WaterComponent>()) {
				auto& c = m_Context->Registry->get<WaterComponent>(w);
				WaterRuntime* rt = c.Runtime.get();
				if (!rt || !rt->Ready || !c.Floats || !IsSheet(c)) continue;
				glm::vec3 from, to;
				rt->Shape.Bounds(from, to);
				if (hi.x < from.x || hi.z < from.z || lo.x > to.x || lo.z > to.z || lo.y > to.y + 1.0f || hi.y < from.y - c.Depth) continue;
				const float volume = body->Rest().Volume * body->Volume() / static_cast<float>(body->Position.size()), side = std::cbrt(volume);
				const float lighter = DensityOf(c) * body->Rest().Volume * body->Volume() / std::max(body->Mass(), 1e-6f);   // than water, times
				std::vector<glm::vec3> change(body->Position.size(), glm::vec3(0.0f));
				bool any = false;
				for (size_t i = 0; i < change.size(); i++) {
					glm::vec2 at;
					float under, depth;
					if (!rt->Under(body->Position[i], at, under, depth)) continue;
					const float share = std::clamp(under / side + 0.5f, 0.0f, 1.0f);
					if (share <= 0.0f) continue;
					any = true;
					rt->Field.Displace(at, volume * share);
					const glm::vec3 slip = rt->InWorld(at, rt->Field.Velocity(at)) - body->Velocity[i];
					const float held = 1.0f - std::exp(-std::max(c.Drag, 0.0f) * (0.8f + 2.0f * glm::length(slip)) * std::min(lighter, 10.0f) * share * dt);
					change[i] = rt->Up(at.y) * (gravity * dt * std::min(lighter, kLift) * share) + slip * held;
				}
				if (!any) continue;
				rt->Bodies++;
				SoftBodySystem::PushPoints(soft, change);
			}
		}
	}

	void WaterSystem::MoveJets(btDiscreteDynamicsWorld& world, float dt) {
		Scene& scene = *m_Context->OwningScene;
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			auto& c = m_Context->Registry->get<WaterComponent>(e);
			if (c.Kind != WaterComponent::Shape::Jet || !c.Runtime) continue;
			const TransformComponent pose = scene.GetWorldPose({ e, &scene });
			const glm::mat4 place = glm::translate(glm::mat4(1.0f), pose.Translation) * glm::mat4_cast(glm::quat(pose.Rotation));
			const std::vector<glm::vec3> path = JetPath(c, place, kJetLines);
			c.Runtime->Stops = 1.0f;
			c.Runtime->Ready = true;
			const auto flows = [&](size_t i) { return c.Runtime->Tap.At(m_Time - c.Reach * static_cast<double>(i) / static_cast<double>(path.size() - 1), 0.05f) > 0.0f; };
			for (size_t i = 0; i + 1 < path.size(); i++) {
				btCollisionWorld::ClosestRayResultCallback hit(Bt(path[i]), Bt(path[i + 1]));
				world.rayTest(hit.m_rayFromWorld, hit.m_rayToWorld, hit);
				const glm::vec3 along = path[i + 1] - path[i];
				const float speed = glm::length(along) * static_cast<float>(kJetLines) / std::max(c.Reach, 0.05f);
				float ends = hit.hasHit() ? static_cast<float>(hit.m_closestHitFraction) : 2.0f;
				Place in;
				if (Find(path[i + 1], in) && in.Under > 0.0f) {
					const float over = std::max(glm::dot(path[i] - in.Surface, in.Normal), 0.0f);
					if (const float t = over / (over + in.Under); t < ends) {
						ends = t;
						hit.m_collisionObject = nullptr;
						// What falls into it pushes it down and breaks
						const float flow = 3.14159265f * c.Radius * c.Radius * std::max(c.Speed, 0.0f);
						if (flows(i)) Splash(in.Surface, std::max(c.Radius * 3.0f, 0.15f), -std::min(flow * dt * speed / std::max(c.Radius * c.Radius * 40.0f, 0.02f), 0.05f), std::min(speed * 0.5f, 4.0f) * dt);
					}
				}
				if (ends > 1.0f) continue;
				c.Runtime->Stops = (static_cast<float>(i) + ends) / static_cast<float>(path.size() - 1);
				if (hit.m_collisionObject && c.Floats && flows(i))
					if (auto* body = const_cast<btRigidBody*>(btRigidBody::upcast(hit.m_collisionObject)); body && !body->isStaticOrKinematicObject()) {
						// What was moving stops there
						body->activate(true);
						const glm::vec3 way = along / std::max(glm::length(along), 1e-6f);
						const float force = DensityOf(c) * 3.14159265f * c.Radius * c.Radius * std::max(c.Speed, 0.0f) * std::max(speed - glm::dot(Glm(body->getLinearVelocity()), way), 0.0f);
						body->applyImpulse(Bt(way * (force * dt)), hit.m_hitPointWorld - body->getCenterOfMassPosition());
					}
				break;
			}
		}
	}

	void WaterSystem::MoveSpills(btDiscreteDynamicsWorld& world, float dt) {
		auto& bodies = world.getNonStaticRigidBodies();
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			auto& c = m_Context->Registry->get<WaterComponent>(e);
			WaterRuntime* rt = c.Runtime.get();
			if (c.Kind != WaterComponent::Shape::Spill || !rt || !rt->Ready) continue;
			rt->Bodies = 0;
			rt->MakeSpill(c);
			const auto& rows = rt->Spill.Rows();
			if (rows.size() < 2) continue;
			// ---- Where it goes into other water ----
			if ((rt->LookForEnd -= dt) <= 0.0f) {
				rt->LookForEnd = 0.25f;
				rt->End = static_cast<int>(rows.size()) - 1;
				Place in;
				for (int y = 1; y < static_cast<int>(rows.size()); y++)
					if (Find(rows[y].Center, in) && in.Under > rows[y].Thick) { rt->End = y; break; }
			}
			const auto flows = [&](int row) { return rt->Tap.At(m_Time - rows[row].Time, 0.05f); };
			const auto& last = rows[rt->End];
			if (rt->End > 0 && flows(rt->End) > 0.0f) {
				const float flow = 2.0f * last.Half * last.Thick * last.Speed, radius = std::max(last.Half * 1.2f, 0.15f);
				Splash(last.Center, radius, -std::min(flow * dt * last.Speed / std::max(radius * radius * 12.0f, 0.02f), 0.05f), std::min(last.Speed * 0.4f, 4.0f) * dt);
			}
			if (!c.Floats) continue;
			// ---- What is in its way goes with it ----
			glm::vec3 lo, hi;
			rt->Shape.Bounds(lo, hi);
			lo.y -= SpillShape::Reach(c.Radius) * 2.0f;
			for (int b = 0; b < bodies.size(); b++) {
				btRigidBody* body = bodies[b];
				if (BodyOwner::IsSoft(body) || BodyOwner::IsHitBox(body) || !body->hasContactResponse() || body->isStaticOrKinematicObject()) continue;
				btVector3 min, max;
				body->getAabb(min, max);
				if (glm::any(glm::greaterThan(Glm(min), hi)) || glm::any(glm::lessThan(Glm(max), lo))) continue;
				const Points& points = PointsOf(*body);
				bool any = false;
				for (const glm::vec3& local : points.At) {
					const glm::vec3 p = Glm(body->getWorldTransform() * Bt(local));
					glm::vec2 at;
					if (!rt->Shape.Find(p, at)) continue;
					const int y = std::min(static_cast<int>(at.y / rt->Shape.Cell().y + 0.5f), static_cast<int>(rows.size()) - 1);
					const SpillShape::Row& row = rows[y];
					const float side = (at.x - rt->Shape.Size().x * 0.5f) / row.Half;
					if (y > rt->End || std::abs(side) >= 1.0f || flows(y) <= 0.0f) continue;
					const glm::vec2 water = rt->Spill.Between(y, side);
					const float height = glm::dot(p - row.Center, glm::normalize(glm::mix(glm::vec3(0.0f, 1.0f, 0.0f), row.Up, row.Free))), half = points.Side * 0.5f;
					const float in = std::min(height + half, water.y) - std::max(height - half, water.x);
					if (in <= 0.0f) continue;
					any = true;
					const btVector3 arm = Bt(p) - body->getCenterOfMassPosition();
					const glm::vec3 slip = row.Forward * row.Speed - Glm(body->getVelocityInLocalPoint(arm));
					const float speed = glm::length(slip);
					if (speed < 1e-3f) continue;
					// The push of a flow on what is in it, never more than what makes it go along
					const float force = 0.5f * DensityOf(c) * 1.2f * std::max(c.Drag, 0.0f) * points.Side * in * speed * speed;
					const float most = speed / std::max(static_cast<float>(body->computeImpulseDenominator(Bt(p), Bt(slip / speed))), 1e-9f) / static_cast<float>(points.At.size());
					body->activate(true);
					body->applyImpulse(Bt(slip / speed * std::min(force * dt, most)), arm);
				}
				if (any) rt->Bodies++;
			}
		}
	}

	// ========================================================================
	// A FRAME
	// ========================================================================

	void WaterSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto view = m_Context->Registry->view<WaterComponent>();
		if (view.begin() == view.end()) return;
		if (!m_Running) m_Time += ts;   // (else its steps are what counts)
		m_LookAgain -= ts;
		const bool look = m_Running || m_LookAgain <= 0.0f;
		if (m_LookAgain <= 0.0f) m_LookAgain = kLookAgain;
		for (auto e : view) {
			auto& c = view.get<WaterComponent>(e);
			if (look || !c.Runtime || c.Runtime->Next) Prepare(e, c, false);
			if (!c.Runtime || !c.Runtime->Ready) continue;
			if (m_Context->OwningScene->IsHidden(e)) { c.Runtime->Surface.Look.Grid = glm::ivec4(0); continue; }
			Show(e, c);
		}
	}

	void WaterSystem::Show(entt::entity e, WaterComponent& c) {
		WaterRuntime& rt = *c.Runtime;
		WaterSurface& out = rt.Surface;
		out.Version++;
		WaterLook& look = out.Look;
		look.Color = glm::vec4(glm::max(c.Color, glm::vec3(0.0f)), std::max(c.Clarity, 0.01f));
		look.Foam = glm::vec4(glm::max(c.FoamColor, glm::vec3(0.0f)), std::max(c.Foam, 0.0f));
		look.Ripples = { std::max(c.Ripples, 0.0f), std::max(c.RippleSize, 0.02f), 1.0f, std::clamp(c.Roughness, 0.02f, 1.0f) };
		look.More = { static_cast<float>(std::fmod(m_Time, 3600.0)), std::clamp(c.Refraction, 0.0f, 2.0f), 0.0f, 1.0f };
		look.Light.x = std::clamp(c.Caustics, 0.0f, 4.0f);
		if (c.Kind == WaterComponent::Shape::Jet) { ShowJet(e, c); return; }
		if (c.Kind == WaterComponent::Shape::Spill) { ShowSpill(e, c); return; }

		if (!m_Running) rt.Waves = WindWaves(c, m_Time);
		const WaterField& field = rt.Field;
		const int w = field.Across(), l = field.Along();
		if (rt.Shape.Empty() || w < 1) { look.Grid = glm::ivec4(0); return; }
		look.Grid = { w + 1, l + 1, rt.Shape.IsRiver() ? 3 : 0, static_cast<int>(e) };
		const glm::vec2 cell = rt.Shape.Cell();
		look.More.z = cell.x;
		out.Vertices.resize(static_cast<size_t>(w + 1) * (l + 1));
		const auto& rows = rt.Shape.Rows();
		const auto line = [&](uint32_t y) {
			const WaterShape::Row& row = rows[y];
			for (int x = 0; x <= w; x++) {
				// Of the cells round the corner, those with water
				float height = 0.0f, foam = 0.0f, depth = 0.0f, count = 0.0f;
				glm::vec2 flow(0.0f);
				for (int k = 0; k < 4; k++) {
					const int cx = x - (k & 1), cy = static_cast<int>(y) - (k >> 1);
					if (cx < 0 || cy < 0 || cx >= w || cy >= l) continue;
					const size_t i = static_cast<size_t>(cy) * w + cx;
					if (field.Depths()[i] <= 0.0f) continue;
					height += field.Heights()[i];
					foam += field.Foams()[i];
					depth += field.Depths()[i];
					flow += field.Current()[i];
					count += 1.0f;
				}
				if (count > 0.0f) { height /= count; foam /= count; depth /= count; flow /= count; }
				else if (c.OnlyBasins) depth = -0.001f;   // (below 0 it is not drawn: no ground hides it out of its basin)
				const glm::vec3 on = row.Center + row.Right * ((static_cast<float>(x) - static_cast<float>(w) * 0.5f) * cell.x);
				WaterVertex& v = out.Vertices[static_cast<size_t>(y) * (w + 1) + x];
				v.Position = glm::vec4(on + row.Up * (height + rt.Waves.At(on, depth)), foam);
				v.Flow = { flow, static_cast<float>(y) * cell.y, depth };
			}
		};
		if (l > 32 && JobSystem::IsInitialized())
			JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(l + 1), line, 16, JobPriority::High));
		else for (int y = 0; y <= l; y++) line(static_cast<uint32_t>(y));
		rt.Shape.Bounds(out.Min, out.Max);
		out.Min -= glm::vec3(0.0f, 1.0f, 0.0f);
		out.Max += glm::vec3(0.0f, 1.0f + c.Waves, 0.0f);
	}

	void WaterSystem::ShowJet(entt::entity e, WaterComponent& c) {
		WaterSurface& out = c.Runtime->Surface;
		Scene& scene = *m_Context->OwningScene;
		const TransformComponent pose = scene.GetWorldPose({ e, &scene });
		const glm::mat4 place = glm::translate(glm::mat4(1.0f), pose.Translation) * glm::mat4_cast(glm::quat(pose.Rotation));
		const std::vector<glm::vec3> path = JetPath(c, place, kJetLines);
		const float ends = std::clamp(c.Runtime->Stops, 0.01f, 1.0f) * static_cast<float>(kJetLines);
		out.Look.Grid = { kJetSides + 1, kJetLines + 1, 1, static_cast<int>(e) };
		out.Look.More.z = 6.2831853f * c.Radius / static_cast<float>(kJetSides);
		out.Vertices.resize(static_cast<size_t>(kJetSides + 1) * (kJetLines + 1));
		const float seconds = std::max(c.Reach, 0.05f) / static_cast<float>(kJetLines), time = static_cast<float>(std::fmod(m_Time, 1000.0));
		glm::vec3 right = glm::normalize(glm::mat3(place) * glm::vec3(1.0f, 0.0f, 0.0f));
		out.Min = glm::vec3(std::numeric_limits<float>::max());
		out.Max = -out.Min;
		float gone = 0.0f;
		glm::vec3 before = path.front();
		for (int y = 0; y <= kJetLines; y++) {
			// (all its lines, however short it is cut)
			const float t = ends * static_cast<float>(y) / static_cast<float>(kJetLines);
			const int i = std::min(static_cast<int>(t), kJetLines - 1);
			const glm::vec3 center = glm::mix(path[i], path[i + 1], t - static_cast<float>(i));
			const glm::vec3 velocity = (path[i + 1] - path[i]) / seconds;
			const float speed = std::max(glm::length(velocity), 1e-3f), age = t * seconds;
			const glm::vec3 forward = velocity / speed;
			right = glm::normalize(right - forward * glm::dot(right, forward));
			const glm::vec3 up = glm::cross(right, forward);
			gone += glm::distance(before, center);
			before = center;
			// It gets thinner as it goes faster, and it breaks with time
			const float broken = std::clamp(age / 1.2f, 0.0f, 1.0f);
			const float there = m_Running ? c.Runtime->Tap.At(m_Time - age, 0.12f) : 1.0f;
			const float radius = there * c.Radius * std::sqrt(std::clamp(std::max(c.Speed, 0.05f) / speed, 0.15f, 2.0f)) * (1.0f + 0.8f * broken);
			for (int x = 0; x <= kJetSides; x++) {
				const float a = 6.2831853f * static_cast<float>(x) / static_cast<float>(kJetSides);
				const float s = age - time;   // (its bumps travel with the water)
				const float bump = 1.0f + (0.04f + 0.3f * broken) * (std::sin(s * 31.0f + 2.0f * a) * 0.5f + std::sin(s * 53.0f - 3.0f * a + 1.3f) * 0.35f + std::sin(s * 17.0f + a) * 0.4f);
				WaterVertex& v = out.Vertices[static_cast<size_t>(y) * (kJetSides + 1) + x];
				const glm::vec3 p = center + (right * std::cos(a) + up * std::sin(a)) * (radius * bump);
				v.Position = glm::vec4(p, broken * 0.9f);
				v.Flow = { 0.0f, speed, gone, there > 0.0f ? radius * 2.0f : -1.0f };   // (below 0 it is not drawn)
				out.Min = glm::min(out.Min, p);
				out.Max = glm::max(out.Max, p);
			}
		}
	}

	void WaterSystem::ShowSpill(entt::entity e, WaterComponent& c) {
		constexpr int kAcross = 10, kSides = kAcross * 2;   // over it, and the same under it
		WaterRuntime& rt = *c.Runtime;
		WaterSurface& out = rt.Surface;
		rt.MakeSpill(c);
		const SpillShape& spill = rt.Spill;
		if (spill.Empty()) { out.Look.Grid = glm::ivec4(0); return; }
		const int lines = (m_Running ? rt.End : static_cast<int>(spill.Rows().size()) - 1) + 1;
		out.Look.Grid = { kSides + 1, lines, 1, static_cast<int>(e) };
		out.Look.More.z = 4.0f * spill.Rows().front().Half / static_cast<float>(kSides);
		out.Vertices.resize(static_cast<size_t>(kSides + 1) * lines);
		out.Min = glm::vec3(std::numeric_limits<float>::max());
		out.Max = -out.Min;
		static const std::array<float, kSides + 1> kSide = [] { std::array<float, kSides + 1> s{}; for (int i = 0; i <= kSides; i++) s[i] = std::cos(3.14159265f * static_cast<float>(i) / kAcross); return s; }();
		const float time = static_cast<float>(std::fmod(m_Time, 1000.0));
		for (int y = 0; y < lines; y++) {
			const SpillShape::Row& row = spill.Rows()[y];
			const float there = m_Running ? rt.Tap.At(m_Time - row.Time, std::clamp(row.Half * 1.5f / row.Speed, 0.05f, 0.8f)) : 1.0f;
			const float s = row.Time - time;   // (its bumps travel with the water)
			const float broken = std::clamp(row.Fallen / 0.9f, 0.0f, 1.0f), fast = glm::smoothstep(1.5f, 5.0f, row.Speed);
			// On the ground its edges are where the ground leaves them, more or less
			const float edge = 1.0f + (1.0f - row.Free) * (0.10f * std::sin(row.Along * 2.9f / std::max(c.Width, 0.2f)) + 0.07f * std::sin(row.Along * 7.3f / std::max(c.Width, 0.2f) + 1.0f)) +
				0.04f * std::sin(s * 7.0f) + 0.15f * broken * std::sin(s * 19.0f);
			const glm::vec3 up = glm::normalize(glm::mix(glm::vec3(0.0f, 1.0f, 0.0f), row.Up, row.Free));
			const float foam = std::max({ broken * 0.9f, fast * 0.6f * (1.0f - row.Free), there < 1.0f ? 0.5f * (1.0f - there) : 0.0f });
			for (int x = 0; x <= kSides; x++) {
				const float side = kSide[x];
				const glm::vec2 water = spill.Between(y, side);
				const float middle = glm::mix(water.x, (water.x + water.y) * 0.5f, row.Free);
				const float bump = 1.0f + (0.12f + 0.5f * broken + 0.2f * fast) * (std::sin(s * 9.0f + side * 2.0f) * 0.5f + std::sin(s * 23.0f - side * 3.0f + 1.3f) * 0.35f + std::sin(s * 5.0f + side) * 0.4f);
				const float height = middle + ((x <= kAcross ? water.y : water.x) - middle) * there * bump;
				const glm::vec3 p = row.Center + row.Right * (side * row.Half * edge * there) + up * height;
				WaterVertex& v = out.Vertices[static_cast<size_t>(y) * (kSides + 1) + x];
				v.Position = glm::vec4(p, foam);
				v.Flow = { 0.0f, row.Speed, row.Along, there > 0.0f ? std::max((water.y - water.x) * there, 0.002f) : -1.0f };
				out.Min = glm::min(out.Min, p);
				out.Max = glm::max(out.Max, p);
			}
		}
	}

	std::vector<const WaterSurface*> WaterSurfacesOf(Scene& scene) {
		std::vector<const WaterSurface*> out;
		for (auto e : scene.GetAllEntitiesWith<WaterComponent>()) {
			const auto& c = Entity{ e, &scene }.GetComponent<WaterComponent>();
			if (c.Runtime && c.Runtime->Ready && c.Runtime->Surface.DrawCount() > 0 && !c.Runtime->Surface.Vertices.empty() && !scene.IsHidden(e)) out.push_back(&c.Runtime->Surface);
		}
		// Lakes first: rivers end in them, jets fall on both
		const auto order = [](const WaterSurface* w) { return w->Look.Grid.z == 0 ? 0 : w->Look.Grid.z == 1 ? 2 : 1; };
		std::stable_sort(out.begin(), out.end(), [&](const WaterSurface* a, const WaterSurface* b) { return order(a) < order(b); });
		return out;
	}

	WaterEye WaterAroundEye(Scene& scene, const glm::vec3& eye, float reach) {
		for (auto e : scene.GetAllEntitiesWith<WaterComponent>()) {
			const auto& c = Entity{ e, &scene }.GetComponent<WaterComponent>();
			glm::vec2 at;
			float under, depth;
			if (!IsSheet(c) || !c.Runtime || !c.Runtime->Ready || scene.IsHidden(e) || !c.Runtime->Under(eye, at, under, depth) || under < -reach || under > depth) continue;
			const glm::vec3 up = c.Runtime->Up(at.y);
			return { &c.Runtime->Surface, glm::vec4(up, glm::dot(up, eye) + under) };
		}
		return {};
	}

	WaterEye WaterAroundEye(Scene& scene, const glm::vec3& eye, const glm::mat4& viewProjection) {
		const glm::vec4 corner = glm::inverse(viewProjection) * glm::vec4(1.0f, 1.0f, -1.0f, 1.0f);
		return WaterAroundEye(scene, eye, std::min(glm::distance(glm::vec3(corner) / corner.w, eye) * 1.2f, 2.0f));
	}

	// ========================================================================
	// ASKING IT
	// ========================================================================

	bool WaterSystem::Find(const glm::vec3& point, Place& place) const {
		if (!m_Context || !m_Context->Registry) return false;
		bool found = false;
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			const auto& c = m_Context->Registry->get<WaterComponent>(e);
			const WaterRuntime* rt = c.Runtime.get();
			glm::vec2 at;
			float under, depth;
			if (!rt || !rt->Ready || !IsSheet(c) || !rt->Under(point, at, under, depth)) continue;
			const glm::vec3 up = rt->Up(at.y), surface = point + up * under;
			if (found && surface.y <= place.Surface.y) continue;
			found = true;
			place.Of = { e, m_Context->OwningScene };
			place.Surface = surface;
			place.Normal = up;
			place.Velocity = rt->InWorld(at, rt->Field.Velocity(at));
			place.Under = under;
			place.Depth = depth;
		}
		return found;
	}

	bool WaterSystem::Splash(const glm::vec3& point, float radius, float height, float foam) {
		Place place;
		if (!Find(point, place)) return false;
		WaterRuntime& rt = *place.Of.GetComponent<WaterComponent>().Runtime;
		glm::vec2 at;
		if (!rt.Shape.Find(point, at)) return false;
		rt.Field.Splash(at, radius, height, foam);
		return true;
	}

	void WaterSystem::Blast(const glm::vec3& center, float radius, float force) {
		if (!m_Running) return;
		for (auto e : m_Context->Registry->view<WaterComponent>()) {
			auto& c = m_Context->Registry->get<WaterComponent>(e);
			WaterRuntime* rt = c.Runtime.get();
			glm::vec2 at;
			float under, depth;
			if (!rt || !rt->Ready || !IsSheet(c) || !rt->Under(center, at, under, depth) || std::abs(under) > radius) continue;
			// A hole that closes: what is left of it on the surface
			const float reach = std::sqrt(radius * radius - under * under) * 0.6f;
			const float hole = std::min(depth * 0.8f, force * 0.002f * (1.0f - std::abs(under) / radius) + 0.1f);
			// (the water of the hole goes to its edge, which is the ring that leaves; and what falls back whitens more than the hole)
			rt->Field.Splash(at, reach * 1.5f, hole * 0.4f, 1.5f);
			rt->Field.Splash(at, reach, -hole * 1.4f, 1.0f);
		}
	}

	WaterSystem::Sounding WaterSystem::SoundOf(const WaterComponent& c, const glm::vec3& ear) {
		Sounding out;
		WaterRuntime* rt = c.Runtime.get();
		if (!rt || !rt->Ready || c.Kind == WaterComponent::Shape::Lake) return out;
		// Of the places of it, the one that is heard most: how much it carries, how fast it goes, and how near it is
		float most = 0.0f;
		const auto place = [&](const glm::vec3& at, float width, float thick, float speed, float falls) {
			const float flow = width * std::min(thick, 0.4f) * speed;   // m3/s
			const float power = std::min(std::sqrt(flow * speed) * 0.55f, 1.0f);
			const glm::vec3 d = at - ear;
			const float heard = power / (1.0f + glm::dot(d, d) * 0.05f);
			if (heard <= most) return;
			most = heard;
			out.At = at;
			const float breaks = std::max(glm::smoothstep(1.6f, 4.0f, speed), falls);
			out.Rush = power * breaks;
			out.Stream = std::min(power * 1.6f, 1.0f) * glm::smoothstep(0.1f, 0.6f, speed) * (1.0f - 0.75f * out.Rush);
		};
		if (c.Kind == WaterComponent::Shape::River) {
			const int along = rt->Field.Along(), step = std::max(along / 64, 1), x = rt->Field.Across() / 2;
			const glm::vec2 cell = rt->Shape.Cell();
			for (int y = 0; y < along; y += step) {
				const glm::vec2 at = (glm::vec2(x, y) + 0.5f) * cell;
				if (const float depth = rt->Field.Depth(at); depth > 0.0f) place(rt->Shape.PointAt(at), rt->Shape.Size().x, depth, glm::length(rt->Field.Velocity(at)), 0.0f);
			}
		}
		else if (c.Kind == WaterComponent::Shape::Jet) {
			// (where it breaks)
			const auto& s = rt->Surface;
			const int row = s.Look.Grid.x;
			if (row < 2 || s.Vertices.size() < static_cast<size_t>(row)) return out;
			const WaterVertex& end = s.Vertices[s.Vertices.size() - 1];
			if (end.Flow.w > 0.0f) place(glm::vec3(end.Position), c.Radius * 2.0f, c.Radius * 2.0f, end.Flow.y, 0.5f);
		}
		else {
			const auto& rows = rt->Spill.Rows();
			const auto& s = rt->Surface;
			const int across = s.Look.Grid.x, lines = std::min(s.Look.Grid.y, static_cast<int>(rows.size())), step = std::max(lines / 64, 1);
			if (across < 2 || s.Vertices.size() < static_cast<size_t>(across) * std::max(lines, 0)) return out;
			for (int y = 0; y < lines; y += step)
				if (s.Vertices[static_cast<size_t>(y) * across].Flow.w > 0.0f) place(rows[y].Center, rows[y].Half * 2.0f, rows[y].Thick, rows[y].Speed, 0.6f * rows[y].Free);
		}
		return out;
	}

	std::vector<WaterSystem::Dive> WaterSystem::TakeDives(const WaterComponent& c) {
		std::vector<Dive> out;
		if (c.Runtime) out.swap(c.Runtime->Dives);
		return out;
	}

	const WaterShape* WaterSystem::ShapeOf(const WaterComponent& component) {
		const WaterRuntime* rt = component.Runtime.get();
		return rt && rt->Ready && IsSheet(component) && !rt->Shape.Empty() ? &rt->Shape : nullptr;
	}

	WaterSystem::Status WaterSystem::StatusOf(const WaterComponent& component) {
		Status s;
		const WaterRuntime* rt = component.Runtime.get();
		if (!rt) return s;
		s.Curve = !rt->NoCurve;
		s.Ready = rt->Ready;
		if (!rt->Ready || component.Kind == WaterComponent::Shape::Jet) return s;
		if (component.Kind == WaterComponent::Shape::Spill) {
			s.Length = rt->Spill.Length();
			s.Seconds = rt->Spill.Seconds();
			s.Bodies = rt->Bodies;
			return s;
		}
		s.Folds = rt->Shape.Folds();
		s.Climbs = rt->Shape.Rises();
		s.Cells = rt->Shape.CellCount();
		s.Length = rt->Shape.Size().y;
		s.Bodies = rt->Bodies;
		s.Milliseconds = rt->Milliseconds;
		s.Dry = std::none_of(rt->Field.Depths().begin(), rt->Field.Depths().end(), [](float d) { return d > 0.0f; });
		return s;
	}

	void WaterSystem::LinesOf(const WaterComponent& component, std::vector<glm::vec3>& outline, std::vector<glm::vec3>& current) {
		const WaterRuntime* rt = component.Runtime.get();
		if (!rt || !rt->Ready || !IsSheet(component)) return;
		const auto& rows = rt->Shape.Rows();
		if (rows.empty()) return;   // it was a jet a moment ago
		const glm::vec2 size = rt->Shape.Size(), cell = rt->Shape.Cell();
		const float half = size.x * 0.5f;
		for (size_t i = 0; i + 1 < rows.size(); i++)
			for (float side : { -half, half }) { outline.push_back(rows[i].Center + rows[i].Right * side); outline.push_back(rows[i + 1].Center + rows[i + 1].Right * side); }
		for (const auto* row : { &rows.front(), &rows.back() }) { outline.push_back(row->Center - row->Right * half); outline.push_back(row->Center + row->Right * half); }
		// Arrows of its current, about a metre from each other
		const int stepX = std::max(1, static_cast<int>(std::max(size.x / 6.0f, 0.5f) / cell.x)), stepY = std::max({ 1, static_cast<int>(std::max(size.x / 6.0f, 0.5f) / cell.y), static_cast<int>(rows.size()) / 200 });
		for (int y = stepY / 2; y < rt->Field.Along(); y += stepY)
			for (int x = stepX / 2; x < rt->Field.Across(); x += stepX) {
				const size_t i = static_cast<size_t>(y) * rt->Field.Across() + x;
				const glm::vec2 v = rt->Field.Current()[i];
				if (glm::length(v) < 0.02f || rt->Field.Depths()[i] <= 0.0f) continue;
				const glm::vec2 at = (glm::vec2(x, y) + 0.5f) * cell;
				const glm::vec3 from = rt->Shape.PointAt(at) + rt->Up(at.y) * 0.05f, way = rt->InWorld(at, v) * 0.35f, side = glm::cross(way, rt->Up(at.y)) * 0.25f;
				const glm::vec3 to = from + way;
				for (const glm::vec3& p : { from, to, to, to - way * 0.3f + side, to, to - way * 0.3f - side }) current.push_back(p);
			}
	}

}
