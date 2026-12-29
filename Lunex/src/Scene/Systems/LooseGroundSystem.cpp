#include "stpch.h"
#include "LooseGroundSystem.h"

#include "Animation/Retarget/Humanoid.h"
#include "Assets/Materials/GroundMaterial.h"
#include "Core/JobSystem/JobSystem.h"
#include "Navigation/NavGeometry.h"
#include "Physics/BodyOwner.h"
#include "Physics/Loose/BodyTriangles.h"
#include "Physics/Loose/LooseField.h"
#include "Physics/Loose/LooseGrains.h"
#include "Physics/Loose/LooseMesh.h"
#include "Physics/Physics.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <BulletCollision/CollisionShapes/btHeightfieldTerrainShape.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kLookAgain = 0.4f;       // seconds between two looks at the ground
		constexpr int kTogether = 4;
		constexpr float kSky = 60.0f;            // metres over it where a roof keeps what falls off it
		constexpr float kSlop = 0.003f;          // metres that things are in it when they rest: less would be a tremor
		constexpr float kFoot = 20000.0f;        // Pa under the sole of someone who walks
		constexpr size_t kMostContacts = 9;      // of one body
		constexpr int kMostGrains = 400;         // alive at once, of each one

		btVector3 Bt(const glm::vec3& v) { return { v.x, v.y, v.z }; }
		glm::vec3 Glm(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		glm::mat4 Glm(const btTransform& t) { glm::mat4 m; t.getOpenGLMatrix(&m[0][0]); return m; }

		struct Hasher {
			uint64_t Value = 14695981039346656037ull;
			template<class T> void Add(const T& value) {
				const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
				for (size_t i = 0; i < sizeof(T); i++) Value = (Value ^ bytes[i]) * 1099511628211ull;
			}
		};

		// Smooth and random, -1..1, a hill about each metre
		float HillsAt(const glm::vec2& p) {
			const auto slope = [](int x, int y) {
				uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
				h = (h ^ (h >> 13)) * 1274126177u;
				const float a = static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) * (6.2831853f / 65536.0f);
				return glm::vec2(std::cos(a), std::sin(a));
			};
			const glm::vec2 cell = glm::floor(p), f = p - cell, k = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
			const int x = static_cast<int>(cell.x), y = static_cast<int>(cell.y);
			const auto at = [&](int dx, int dy) { return glm::dot(slope(x + dx, y + dy), f - glm::vec2(dx, dy)); };
			return 1.5f * glm::mix(glm::mix(at(0, 0), at(1, 0), k.x), glm::mix(at(0, 1), at(1, 1), k.x), k.y);
		}

		LooseField::Material MaterialOf(const LooseGroundComponent& c) {
			return { std::clamp(c.Repose, 1.0f, 85.0f), std::clamp(c.PackedRepose, 1.0f, 85.0f), std::clamp(c.Packs, 0.0f, 0.95f), std::max(c.Strength, 1.0f), std::clamp(c.ToSides, 0.0f, 1.0f), 1000.0f, std::clamp(c.Flow, 0.02f, 1.0f), std::clamp(c.Lumps, 0.0f, 1.0f), std::max(c.WindFrom, 0.5f), std::clamp(c.Drifts, 0.0f, 20.0f) };
		}
		LooseGrains::Kind KindOf(const LooseGroundComponent& c) {
			// (what does not pack bounces: gravel and dry sand)
			return { std::clamp(c.LumpSize, 0.002f, 0.5f), std::clamp(c.LumpsStay, 0.0f, 1.0f), 0.35f * (1.0f - std::clamp(c.Packs * 4.0f, 0.0f, 1.0f)), 0.3f + 1.2f * std::clamp(c.Packs, 0.0f, 1.0f) };
		}
		bool AreStones(const LooseGroundComponent& c) { return c.Strength > 40000.0f && c.LumpSize > 0.012f; }

		// What a worker finds out: how the ground is under it, and how it lies there
		struct Making {
			LooseField Field;
			std::vector<float> Bed, Share;       // Share: of what falls (nothing under a roof)
			std::function<std::vector<glm::vec3>()> Ground;
			glm::mat4 FromWorld{ 1.0f };
			int Across = 1, Along = 1;
			float Cell = 0.1f, Reach = 1.0f, Thickness = 0.1f, Uneven = 0.0f, Edge = 0.0f;
			bool Heap = false, OnlyBed = false;  // OnlyBed: it is playing, and what lies there stays
			LooseField::Material Of;
			uint64_t Key = 0;
			Ref<JobCounter> Pending;

			void Run() {
				std::vector<glm::vec3> corners = Ground();
				Ground = nullptr;
				for (glm::vec3& c : corners) c = glm::vec3(FromWorld * glm::vec4(c, 1.0f));
				Bed = LooseField::BedOf(corners, Across, Along, Cell, -Reach, Reach);
				const std::vector<float> over = LooseField::BedOf(corners, Across, Along, Cell, Reach, kSky);
				Share.assign(Bed.size(), 0.0f);
				std::vector<float> thick(Bed.size(), 0.0f);
				const glm::vec2 half = 0.5f * Cell * glm::vec2(Across, Along);
				for (int z = 0; z < Along; z++) for (int x = 0; x < Across; x++) {
					const size_t i = static_cast<size_t>(z) * Across + x;
					if (Bed[i] <= -Reach) continue;      // (there is no ground)
					const glm::vec2 p = (glm::vec2(x, z) + 0.5f) * Cell - half;
					float h = 1.0f;
					if (Heap) h *= std::max(1.0f - glm::length(p / half), 0.0f);
					else if (Edge > 0.0f) {
						// (uneven too: not a rectangle)
						const float wave = 0.35f * Edge * HillsAt(p * 0.9f / std::max(Edge, 0.3f));
						h *= glm::smoothstep(0.0f, 1.0f, (std::min(half.x - std::abs(p.x), half.y - std::abs(p.y)) + wave - 0.35f * Edge) / Edge);
					}
					// (what is finer is in its material: as a mesh it would cost four times more triangles)
					Share[i] = over[i] > Reach ? 0.0f : h;
					h *= Thickness * (1.0f + std::clamp(Uneven, 0.0f, 1.0f) * (0.75f * HillsAt(p * 0.4f) + 0.25f * HillsAt(p * 1.1f + 31.0f)));
					thick[i] = std::max(h, 0.0f);
				}
				if (OnlyBed) return;
				Field.Make(Across, Along, Cell, Bed, std::move(thick), Of);
				Field.SetNoGround(-Reach);
				Field.Settle(240);
			}
		};

		// The surface as the physics world sees it. Its heights are written in place
		struct Sheet {
			std::vector<float> Heights;
			std::unique_ptr<btHeightfieldTerrainShape> Shape;
			std::unique_ptr<btRigidBody> Body;

			void Make(const LooseField& field, const glm::mat4& place, float low, float high, entt::entity owner, bool firm) {
				Heights.assign(static_cast<size_t>(field.Across()) * field.Along(), low);
				Shape = std::make_unique<btHeightfieldTerrainShape>(field.Across(), field.Along(), Heights.data(), low, high, 1, false);
				Shape->setLocalScaling({ field.Cell(), 1.0f, field.Cell() });
				const glm::vec2 size = field.Size();
				btTransform at;
				at.setFromOpenGLMatrix(&place[0][0]);
				at.setOrigin(at * btVector3(size.x * 0.5f, 0.5f * (low + high), size.y * 0.5f));
				Body = std::make_unique<btRigidBody>(btRigidBody::btRigidBodyConstructionInfo(0.0f, nullptr, Shape.get()));
				Body->setWorldTransform(at);
				BodyOwner::Set(*Body, owner);
				BodyOwner::SetLoose(*Body, firm);
			}
		};
	}

	struct LooseGroundRuntime {
		std::shared_ptr<Making> Next;            // being found out
		LooseField Field, AtRest;                // AtRest: as it was before it was played with
		LooseGrains Grains;                      // that came off it
		glm::mat4 Place{ 1.0f }, FromWorld{ 1.0f };
		uint64_t Key = 0, ShapeKey = 0;
		bool Ready = false, NoGround = false;
		float Low = 0.0f, High = 1.0f;           // of its sheets
		Sheet Top, Firm;
		btDiscreteDynamicsWorld* World = nullptr;   // that its sheets are in
		// What is seen
		std::vector<Ref<Mesh>> Tiles;            // null: nothing in it
		std::vector<Ref<Mesh>> Together;         // groups of tiles that have not changed: theirs are empty
		Ref<Mesh> Flying;
		int FlyingRoom = 0;                      // lumps that fit in it
		float LumpsShown = 0.0f;
		bool StonesShown = false;
		Ref<Model> Seen;
		Ref<MaterialAsset> Material;
		GroundLook Look;
		std::string Surface;
		glm::mat4 ShownFrom{ 0.0f };             // where the entity was
		bool ShowAll = true;
		// What flies out of it
		ParticleSystemComponent Dust;
		float Owed = 0.0f;                       // grains
		struct Puff { glm::vec3 At, Velocity; float Radius; int Count; };
		std::vector<Puff> Puffs;
		int Bodies = 0, Triangles = 0;
		double Milliseconds = 0.0;

		void TakeOut() {
			if (World) for (Sheet* s : { &Top, &Firm }) if (s->Body) World->removeRigidBody(s->Body.get());
			World = nullptr;
			for (Sheet* s : { &Top, &Firm }) { s->Body.reset(); s->Shape.reset(); }
		}
		~LooseGroundRuntime() { TakeOut(); }

		glm::vec2 In(const glm::vec3& world, float& height) const {
			const glm::vec3 p(FromWorld * glm::vec4(world, 1.0f));
			height = p.y;
			return { p.x, p.z };
		}
		void Measure(int tile) {
			if (!World) return;
			const int x0 = tile % Field.TilesAcross() * LooseField::kTile, z0 = tile / Field.TilesAcross() * LooseField::kTile;
			for (int z = z0; z < std::min(z0 + LooseField::kTile, Field.Along()); z++) for (int x = x0; x < std::min(x0 + LooseField::kTile, Field.Across()); x++) {
				const size_t i = Field.Index(x, z);
				// (where there is none, the ground itself is what they find)
				const bool any = Field.Thick(x, z) > 0.004f;
				Top.Heights[i] = std::clamp(any ? Field.Top(x, z) : Field.Bed(x, z) - 0.05f, Low, High);
				Firm.Heights[i] = std::clamp(any ? Field.HoldsAt(x, z, kFoot) : Field.Bed(x, z) - 0.05f, Low, High);
			}
		}
		// What broke off goes flying from round the place, or back to it
		void Throw(const glm::vec2& at, const glm::vec2& half, const glm::vec2& velocity, float up, float volume) {
			if (volume > 0.0f) Field.Drop(at, Grains.Throw(Field, at, half, velocity, up, volume));
		}
		void Fly(const glm::vec3& at, const glm::vec3& velocity, float radius, float grains) {
			Owed += grains;
			const int count = static_cast<int>(std::min(Owed, 60.0f));
			if (count < 1 || Puffs.size() > 32) return;
			Owed = std::min(Owed - static_cast<float>(count), 1.0f);
			Puffs.push_back({ at, velocity, radius, count });
		}
	};

	namespace {
		// What the material does to a body: it holds it, up to what it can, and brakes what slides on it
		class Holding : public btTypedConstraint {
		public:
			struct Row { btVector3 Normal, Arm; btScalar Most, Speed; };
			std::vector<Row> Rows;
			btVector3 Middle{ 0, 0, 0 };         // from the centre of the body to where it touches
			btScalar Slide = 0, Spin = 0;        // impulses that brake it at most
			btJointFeedback Feedback;

			explicit Holding(btRigidBody& body) : btTypedConstraint(MAX_CONSTRAINT_TYPE, body) {
				Feedback.m_appliedForceBodyA.setZero();
				setJointFeedback(&Feedback);
				enableFeedback(true);
			}
			void getInfo1(btConstraintInfo1* info) override { info->m_numConstraintRows = Rows.empty() ? 0 : static_cast<int>(Rows.size()) + 3; info->nub = 0; }
			void getInfo2(btConstraintInfo2* info) override {
				int row = 0;
				const auto put = [&](const btVector3& linear, const btVector3& angular, btScalar speed, btScalar least, btScalar most) {
					const int s = row++ * info->rowskip;
					for (int i = 0; i < 3; i++) { info->m_J1linearAxis[s + i] = linear[i]; info->m_J1angularAxis[s + i] = angular[i]; info->m_J2linearAxis[s + i] = -linear[i]; info->m_J2angularAxis[s + i] = 0; }
					info->m_constraintError[s] = speed;
					info->m_lowerLimit[s] = least;
					info->m_upperLimit[s] = most;
				};
				for (const Row& r : Rows) put(r.Normal, r.Arm.cross(r.Normal), r.Speed, 0, r.Most);
				const btVector3 x(1, 0, 0), y(0, 1, 0), z(0, 0, 1), none(0, 0, 0);
				put(x, Middle.cross(x), 0, -Slide, Slide);
				put(z, Middle.cross(z), 0, -Slide, Slide);
				put(none, y, 0, -Spin, Spin);
			}
			void setParam(int, btScalar, int) override {}
			btScalar getParam(int, int) const override { return 0; }
		};

		glm::vec3 BoneAt(const Skeleton& skeleton, const std::vector<NodeTRS>& pose, int node) {
			glm::mat4 m(1.0f);
			for (int i = node; i >= 0; i = skeleton.Nodes[i].Parent)
				m = glm::translate(glm::mat4(1.0f), pose[i].Translation) * glm::mat4_cast(pose[i].Rotation) * glm::scale(glm::mat4(1.0f), pose[i].Scale) * m;
			return glm::vec3((skeleton.GlobalInverse * m)[3]);
		}

		void SetDust(ParticleSystemComponent& p, const LooseGroundComponent& c) {
			using PSC = ParticleSystemComponent;
			p.PlayOnStart = p.Looping = p.PreviewInEditor = false;
			p.Playing = false;
			p.Rate = 0.0f;
			p.Burst = 0;
			p.MaxParticles = kMostGrains;
			p.WorldSpace = true;
			p.Simulation = PSC::SimulationMode::Simple;
			p.Lit = true;
			// Heavy ones fall as grains; light ones float a little as powder
			const bool powder = c.Strength < 6000.0f;
			p.StartColor = glm::vec4(c.Color, powder ? 0.5f : 0.95f);
			p.MidColor = glm::vec4(c.Color, powder ? 0.3f : 0.95f);
			p.EndColor = glm::vec4(c.Color, 0.0f);
			p.MidPoint = powder ? 0.4f : 0.8f;
			p.StartSize = powder ? glm::vec2(0.04f, 0.14f) : glm::vec2(0.006f, 0.02f);
			p.EndSizeScale = powder ? 2.2f : 1.0f;
			p.Lifetime = powder ? glm::vec2(0.5f, 1.3f) : glm::vec2(0.4f, 0.9f);
			p.GravityScale = powder ? 0.25f : 1.0f;
			p.Drag = powder ? 2.5f : 0.2f;
			p.Softness = powder ? 0.08f : 0.0f;
			p.AngularSpeed = glm::vec2(-40.0f, 40.0f);
			p.StartRotation = glm::vec2(0.0f, 360.0f);
		}
	}

	// A thing that is on it
	struct LooseGroundSystem::Body {
		const btCollisionShape* Shape = nullptr;
		glm::vec3 Size{ 0.0f };                  // of its box: a shape can be made again in the same place
		std::vector<glm::vec3> Corners, Now;     // in its space, and in the one of the field
		btTransform At;                          // where the print was made
		entt::entity On = entt::null;            // and in which one
		LooseField::Print Print;
		std::vector<LooseField::Contact> Contacts;
		std::unique_ptr<Holding> Held;
		uint64_t Step = 0;
	};

	// Someone who walks on it
	struct LooseGroundSystem::Walker {
		const Skeleton* Of = nullptr;
		int Feet[2] = { -1, -1 }, Toes[2] = { -1, -1 };
		float Sole = 0.09f;                      // metres from the ankle down to it
		glm::vec3 Last{ 0.0f };
		glm::vec3 Was[2]{};                      // of each foot
		bool Down[2]{};
		bool Known = false, Left = false;
		float Stride = 0.0f;
	};

	// ========================================================================
	// LIFE
	// ========================================================================

	LooseGroundSystem::LooseGroundSystem() = default;
	LooseGroundSystem::~LooseGroundSystem() = default;

	void LooseGroundSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		if (m_Context->Registry) m_Context->Registry->on_destroy<LooseGroundComponent>().connect<&LooseGroundSystem::OnRemoved>(this);
	}

	void LooseGroundSystem::OnDetach() {
		OnRuntimeStop();
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<LooseGroundComponent>().disconnect<&LooseGroundSystem::OnRemoved>(this);
		m_Context = nullptr;
	}

	void LooseGroundSystem::OnRemoved(entt::registry& registry, entt::entity e) {
		registry.get<LooseGroundComponent>(e).Runtime.reset();
		// (what it showed goes with it, unless the whole entity does)
		if (auto* mesh = registry.try_get<MeshComponent>(e); mesh && mesh->Generated) { mesh->MeshModel = nullptr; mesh->Generated = false; mesh->GeneratedMaterials.clear(); }
	}

	PreloadStep LooseGroundSystem::OnPreload() {
		bool waiting = false;
		for (auto e : m_Context->Registry->view<LooseGroundComponent>()) {
			auto& c = m_Context->Registry->get<LooseGroundComponent>(e);
			Prepare(e, c, false);
			waiting |= c.Runtime && c.Runtime->Next;
		}
		return waiting ? PreloadStep::Waiting : PreloadStep::Done;
	}

	void LooseGroundSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->Registry || !IsPhysicsActiveInMode(mode)) return;
		auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>();
		if (!physics) return;
		physics->EnsureStarted(mode);
		physics->AddTick(this);
		m_Running = true;
		m_LookAgain = kLookAgain;
		for (auto e : m_Context->Registry->view<LooseGroundComponent>()) {
			auto& c = m_Context->Registry->get<LooseGroundComponent>(e);
			Prepare(e, c, true);
			if (c.Runtime) c.Runtime->AtRest = c.Runtime->Field;
		}
	}

	void LooseGroundSystem::OnRuntimeStop() {
		if (!m_Running) return;
		if (auto* physics = m_Context->OwningScene->GetSystem<PhysicsSystem3D>()) physics->RemoveTick(this);
		LetGo();
		m_Running = false;
		// The scene may be the one of the editor (Simulate): as it was
		for (auto e : m_Context->Registry->view<LooseGroundComponent>()) {
			auto& rt = m_Context->Registry->get<LooseGroundComponent>(e).Runtime;
			if (!rt) continue;
			if (!rt->AtRest.Empty()) { rt->Field = std::move(rt->AtRest); rt->AtRest = {}; rt->ShowAll = true; }
			rt->Next.reset();
			rt->Key = 0;                         // (the ground may have been left another way)
			rt->Dust.Clear();
			rt->Grains.Clear();
			rt->Puffs.clear();
			rt->Bodies = 0;
			rt->Milliseconds = 0.0;
		}
	}

	void LooseGroundSystem::LetGo() {
		for (Body* b : m_Held) if (PhysicsWorld* w = PhysicsCore::Get().GetWorld()) w->GetDynamicsWorld()->removeConstraint(b->Held.get());
		m_Held.clear();
		m_Bodies.clear();
		m_Walkers.clear();
		if (!m_Context || !m_Context->Registry) return;
		for (auto e : m_Context->Registry->view<LooseGroundComponent>())
			if (auto& rt = m_Context->Registry->get<LooseGroundComponent>(e).Runtime) rt->TakeOut();
	}

	void LooseGroundSystem::WorldClosing(btDiscreteDynamicsWorld&) { LetGo(); }

	void LooseGroundSystem::Prepare(entt::entity e, LooseGroundComponent& c, bool wait) {
		Scene& scene = *m_Context->OwningScene;
		const Entity entity{ e, &scene };
		if (!c.Runtime) c.Runtime = std::make_shared<LooseGroundRuntime>();
		LooseGroundRuntime& rt = *c.Runtime;

		const auto arrived = [&] {
			if (!rt.Next || (rt.Next->Pending && !JobSystem::Get().Poll(rt.Next->Pending))) return;
			Making& made = *rt.Next;
			if (made.OnlyBed) { rt.Field.SetBed(made.Bed); rt.Field.SetFallShare(std::move(made.Share)); }
			else {
				rt.TakeOut();
				rt.Field = std::move(made.Field);
				rt.Grains.Clear();
				rt.Field.SetFallShare(std::move(made.Share));
				rt.FromWorld = made.FromWorld;
				rt.Place = glm::inverse(made.FromWorld);
				rt.ShowAll = true;
				if (m_Running) rt.AtRest = rt.Field;
			}
			rt.NoGround = std::all_of(made.Bed.begin(), made.Bed.end(), [&](float b) { return b <= -made.Reach; });
			rt.Low = *std::min_element(made.Bed.begin(), made.Bed.end()) - 0.1f;
			rt.High = *std::max_element(made.Bed.begin(), made.Bed.end()) + std::max(4.0f * c.Thickness, 1.0f) + 1.0f;
			rt.Key = made.Key;
			rt.Ready = true;
			rt.Next.reset();
		};
		arrived();
		if (rt.Next) {
			if (!wait) return;
			JobSystem::Get().Wait(rt.Next->Pending);
			arrived();
		}

		auto next = std::make_shared<Making>();
		const TransformComponent pose = scene.GetWorldPose(entity);
		const glm::vec3 ahead = glm::quat(pose.Rotation) * glm::vec3(0.0f, 0.0f, 1.0f);
		const float yaw = std::abs(ahead.x) + std::abs(ahead.z) > 1e-4f ? std::atan2(ahead.x, ahead.z) : 0.0f;
		const glm::vec2 size = glm::clamp(c.Size, glm::vec2(0.2f), glm::vec2(500.0f));
		next->Cell = std::max({ c.CellSize, 0.02f, std::sqrt(size.x * size.y / (0.98f * LooseField::kMaxCells)) });
		next->Across = std::max(static_cast<int>(std::ceil(size.x / next->Cell)), 2);
		next->Along = std::max(static_cast<int>(std::ceil(size.y / next->Cell)), 2);
		next->Reach = std::clamp(c.Reach, 0.05f, 500.0f);
		next->Thickness = std::max(c.Thickness, 0.0f);
		next->Uneven = c.Uneven;
		next->Edge = std::max(c.Edge, 0.0f);
		next->Heap = c.Kind == LooseGroundComponent::Shape::Heap;
		next->Of = MaterialOf(c);
		const glm::vec2 whole = next->Cell * glm::vec2(next->Across, next->Along);
		const glm::mat4 place = glm::translate(glm::mat4(1.0f), pose.Translation) * glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::translate(glm::mat4(1.0f), glm::vec3(-0.5f * whole.x, 0.0f, -0.5f * whole.y));
		next->FromWorld = glm::inverse(place);

		Hasher key;
		key.Add(place); key.Add(next->Across); key.Add(next->Along); key.Add(next->Cell); key.Add(next->Reach); key.Add(next->Thickness); key.Add(next->Uneven); key.Add(next->Edge);
		key.Add(next->Heap); key.Add(next->Of);
		const uint64_t shape = key.Value;
		glm::vec3 lo(1e30f), hi(-1e30f);
		for (int i = 0; i < 4; i++) {
			const glm::vec3 p(place * glm::vec4((i & 1) ? whole.x : 0.0f, 0.0f, (i & 2) ? whole.y : 0.0f, 1.0f));
			lo = glm::min(lo, p);
			hi = glm::max(hi, p);
		}
		lo.y -= next->Reach;
		hi.y += next->Reach + kSky;
		key.Add(Navigation::GroundSignature(scene, lo, hi));
		for (auto t : scene.GetAllEntitiesWith<TerrainComponent>()) key.Add(scene.GetWorldTransform({ t, &scene }));
		if (rt.Ready && key.Value == rt.Key) return;
		// (playing, only the ground under it changes: its prints stay)
		next->OnlyBed = m_Running && rt.Ready && shape == rt.ShapeKey;
		if (m_Running && rt.Ready && !next->OnlyBed && rt.Key != 0) return;
		rt.ShapeKey = shape;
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

	void LooseGroundSystem::BeforeStep(btDiscreteDynamicsWorld& world, float dt) {
		const ForceFields winds = m_Context->Registry->view<LooseGroundComponent>().empty() ? ForceFields() : ForceFieldSystem::Gather(*m_Context->OwningScene, ForceField::Ground);
		for (auto e : m_Context->Registry->view<LooseGroundComponent>()) {
			auto& c = m_Context->Registry->get<LooseGroundComponent>(e);
			LooseGroundRuntime* rt = c.Runtime.get();
			if (!rt || !rt->Ready) continue;
			const auto start = std::chrono::high_resolution_clock::now();
			rt->Field.SetMaterial(MaterialOf(c));
			rt->Grains.SetKind(KindOf(c));
			if (!rt->World) {
				rt->Top.Make(rt->Field, rt->Place, rt->Low, rt->High, e, false);
				rt->Firm.Make(rt->Field, rt->Place, rt->Low, rt->High, e, true);
				rt->World = &world;
				for (int i = 0; i < rt->Field.TilesAcross() * rt->Field.TilesAlong(); i++) rt->Measure(i);
				world.addRigidBody(rt->Top.Body.get());
				world.addRigidBody(rt->Firm.Body.get());
			}
			MoveBodies(world, e, c, dt);
			rt->Grains.Step(rt->Field, dt, static_cast<float>(world.getGravity().length()));
			rt->Grains.Bury(rt->Field, c.Falls / 6000.0f * dt);
			if (!winds.Empty()) Drift(world, c, winds, dt);
			rt->Field.Step(dt, c.Falls / 6000.0f);
			rt->Field.ClearBlocked();
			rt->Milliseconds = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - start).count();
		}
	}

	// What the wind carries
	void LooseGroundSystem::Drift(btDiscreteDynamicsWorld& world, const LooseGroundComponent& c, const ForceFields& winds, float dt) {
		LooseGroundRuntime& rt = *c.Runtime;
		if (rt.Field.GetMaterial().Drifts <= 0.0f) return;
		const float half = 0.5f * static_cast<float>(LooseField::kTile) * rt.Field.Cell();
		std::vector<LooseField::Blown> blown;
		rt.Field.Blow(dt, [&](const glm::vec2& at) {
			float height = 0.0f, thick = 0.0f;
			rt.Field.TopAt(at, height, thick);
			const glm::vec3 p(rt.Place * glm::vec4(at.x, height + 0.5f, at.y, 1.0f));
			const FieldEffect air = ForceFieldSystem::For(winds, ForceField::Ground, p - glm::vec3(half, 0.3f, half), p + glm::vec3(half, 0.3f, half), &world).At(p);
			const glm::vec3 wind(rt.FromWorld * glm::vec4(air.Air * air.Blow, 0.0f));
			return glm::vec2(wind.x, wind.z);
		}, c.Kind == LooseGroundComponent::Shape::Layer, &blown);
		for (const LooseField::Blown& b : blown) {
			float height = 0.0f, thick = 0.0f;
			rt.Field.TopAt(b.At, height, thick);
			const glm::vec3 wind(rt.Place * glm::vec4(b.Wind.x, 0.0f, b.Wind.y, 0.0f));
			rt.Fly(glm::vec3(rt.Place * glm::vec4(b.At.x, height + 0.05f, b.At.y, 1.0f)), wind * 0.6f + glm::vec3(0.0f, 0.25f, 0.0f), half, c.Dust * std::min(b.Volume * 4000.0f, 6.0f));
		}
	}

	// (a body may go away before the next step: nothing of it stays in the world)
	void LooseGroundSystem::AfterStep(btDiscreteDynamicsWorld& world, float) {
		for (auto it = m_Held.rbegin(); it != m_Held.rend(); ++it) world.removeConstraint((*it)->Held.get());
		m_Held.clear();
	}

	void LooseGroundSystem::MoveBodies(btDiscreteDynamicsWorld& world, entt::entity e, LooseGroundComponent& c, float dt) {
		LooseGroundRuntime& rt = *c.Runtime;
		rt.Bodies = 0;
		const glm::vec2 size = rt.Field.Size();
		glm::vec3 lo(1e30f), hi(-1e30f);
		for (int i = 0; i < 4; i++) {
			const glm::vec3 p(rt.Place * glm::vec4((i & 1) ? size.x : 0.0f, 0.0f, (i & 2) ? size.y : 0.0f, 1.0f));
			lo = glm::min(lo, p + glm::vec3(0.0f, rt.Low, 0.0f));
			hi = glm::max(hi, p + glm::vec3(0.0f, rt.High, 0.0f));
		}
		auto& bodies = world.getNonStaticRigidBodies();
		if (m_Bodies.size() > static_cast<size_t>(bodies.size()) * 2 + 64) m_Bodies.clear();
		const float gravity = static_cast<float>(world.getGravity().length());
		const glm::mat3 turn(rt.FromWorld);
		for (int b = 0; b < bodies.size(); b++) {
			btRigidBody* body = bodies[b];
			if (BodyOwner::IsSoft(body) || BodyOwner::IsHitBox(body) || !body->hasContactResponse()) continue;
			btVector3 min, max;
			body->getAabb(min, max);
			if (glm::any(glm::greaterThan(Glm(min), hi)) || glm::any(glm::lessThan(Glm(max), lo))) continue;
			// (characters have feet)
			if (body->isKinematicObject()) {
				const entt::entity owner = BodyOwner::Of(body);
				if (m_Context->Registry->valid(owner) && m_Context->Registry->all_of<CharacterController3DComponent>(owner)) continue;
			}

			btVector3 boxLo, boxHi;
			body->getCollisionShape()->getAabb(btTransform::getIdentity(), boxLo, boxHi);
			const glm::vec3 box = Glm(boxHi) - Glm(boxLo);
			auto& slot = m_Bodies[body];
			if (!slot || slot->Shape != body->getCollisionShape() || glm::distance(slot->Size, box) > 1e-4f) {
				slot = std::make_unique<Body>();
				slot->Shape = body->getCollisionShape();
				slot->Size = box;
				slot->Corners = TrianglesOf(*slot->Shape);
			}
			Body& at = *slot;
			const btTransform& now = body->getWorldTransform();
			if (at.On != e || !(at.At == now)) {
				const glm::mat4 to = rt.FromWorld * Glm(now);
				at.Now.resize(at.Corners.size());
				for (size_t i = 0; i < at.Corners.size(); i++) at.Now[i] = glm::vec3(to * glm::vec4(at.Corners[i], 1.0f));
				at.On = e;
				at.At = now;
				if (!rt.Field.Cover(at.Now, at.Print)) at.Print.Size = glm::ivec2(0);
			}
			if (at.Print.Empty()) continue;

			const bool sleeps = !body->isKinematicObject() && !body->isActive();
			const glm::vec3 velocity = turn * Glm(body->getLinearVelocity());
			if (!sleeps) {
				// (what falls fast can be all in it after one step: it dug its way)
				const float fell = std::max(-velocity.y, 0.0f) * dt * 1.5f;
				LooseField::Print print = at.Print;
				for (size_t i = 0; i < print.Under.size(); i++) if (print.Under[i] != LooseField::kNothing) { print.Under[i] += kSlop; print.Over[i] += fell + kSlop; }
				const glm::vec2 level(velocity.x, velocity.z);
				const LooseField::Pressed pressed = rt.Field.Press(print, level);
				const float speed = glm::length(velocity);
				rt.Throw((glm::vec2(at.Print.From) + 0.5f * glm::vec2(at.Print.Size)) * rt.Field.Cell(), 0.5f * glm::vec2(at.Print.Size) * rt.Field.Cell(), level, std::min(0.25f * speed, 1.8f), pressed.Broken);
				rt.Grains.Meet(rt.Field, at.Print, velocity);
				if (pressed.Volume > 0.0f && speed > 0.6f) {
					const glm::vec3 where(0.5f * (min.x() + max.x()), 0.0f, 0.5f * (min.z() + max.z()));
					float height, thick, unused;
					const glm::vec2 in = rt.In(where, unused);
					if (rt.Field.TopAt(in, height, thick)) {
						const glm::vec3 surface(rt.Place * glm::vec4(in.x, height, in.y, 1.0f));
						const float wide = 0.5f * std::max(glm::length(glm::vec2(max.x() - min.x(), max.z() - min.z())) * 0.7f, 0.05f);
						rt.Fly(surface, Glm(body->getLinearVelocity()) * 0.3f + glm::vec3(0.0f, std::min(speed * 0.35f, 2.5f), 0.0f), wide, c.Dust * pressed.Volume * 9000.0f * std::min(speed, 6.0f));
					}
				}
				at.Contacts.clear();
				if (!body->isStaticOrKinematicObject()) {
					rt.Field.Contacts(at.Print, kMostContacts, at.Contacts);
					if (!at.Contacts.empty()) {
						rt.Bodies++;
						if (!at.Held) at.Held = std::make_unique<Holding>(*body);
						Holding& held = *at.Held;
						held.Rows.clear();
						glm::vec3 middle(0.0f);
						const btVector3 center = body->getCenterOfMassPosition();
						const glm::mat3 out(rt.Place);
						for (const LooseField::Contact& k : at.Contacts) {
							const glm::vec3 p(rt.Place * glm::vec4(k.At.x, k.Height, k.At.y, 1.0f));
							middle += p;
							// Over it: it may come down to it. In it: slowly out, no more than what rests may be in it
							const float speedOut = k.Gap > 0.0f ? -k.Gap / dt : 0.1f * std::min(-k.Gap, kSlop) / dt * (k.Gap < -0.5f * kSlop ? 1.0f : 0.0f);
							held.Rows.push_back({ Bt(out * k.Normal), Bt(p) - center, k.Holds * k.Area * dt, speedOut });
						}
						held.Middle = Bt(middle / static_cast<float>(at.Contacts.size())) - center;
						// What it weighed on it in the step before, and what it takes to push it aside
						const float mass = 1.0f / std::max(static_cast<float>(body->getInvMass()), 1e-6f), sideways = glm::length(level);
						const float weight = std::clamp(static_cast<float>(held.Feedback.m_appliedForceBodyA.y()), 0.2f * mass * gravity, 20.0f * mass * gravity);
						const float ploughs = sideways > 0.05f ? pressed.Work * sideways / std::max(speed * speed, 0.01f) : 0.0f;
						held.Slide = std::max(c.Friction, 0.0f) * weight * dt + std::min(ploughs, mass * sideways);
						held.Spin = held.Slide * 0.25f * std::max(box.x, box.z);
						world.addConstraint(&held, false);
						m_Held.push_back(&at);
					}
				}
			}
			else if (rt.Field.AwakeTiles() > 0) {
				// What was under it slid away
				rt.Field.Contacts(at.Print, 4, at.Contacts);
				bool holds = at.Contacts.empty() == at.Now.empty();
				if (at.Contacts.empty()) {
					float height, thick;
					const glm::vec2 middle = (glm::vec2(at.Print.From) + 0.5f * glm::vec2(at.Print.Size)) * rt.Field.Cell();
					holds = !rt.Field.TopAt(middle, height, thick) || thick < 0.02f;
				}
				if (!holds) body->activate();
			}
			rt.Field.Block(at.Print);
		}
	}

	// ========================================================================
	// FEET
	// ========================================================================

	void LooseGroundSystem::Walk(float dt) {
		auto& registry = *m_Context->Registry;
		Scene& scene = *m_Context->OwningScene;
		const auto grounds = registry.view<LooseGroundComponent>();
		const auto press = [&](const glm::vec3& sole, const glm::vec3& forward, float speed) {
			for (auto g : grounds) {
				auto& c = registry.get<LooseGroundComponent>(g);
				LooseGroundRuntime* rt = c.Runtime.get();
				if (!rt || !rt->Ready) continue;
				float height;
				const glm::vec2 at = rt->In(sole, height);
				float top, thick;
				if (!rt->Field.TopAt(at, top, thick) || thick < 0.003f || height > top + 0.005f || height < top - thick - 0.5f) continue;
				const glm::vec3 f = glm::mat3(rt->FromWorld) * forward;
				const LooseField::Pressed pressed = rt->Field.Step(at, { f.x, f.z }, { 0.055f, 0.145f }, height, kFoot);
				rt->Throw(at, glm::vec2(0.1f), glm::vec2(f.x, f.z) * std::min(speed, 6.0f) * 0.4f, std::min(0.15f * speed, 1.2f), pressed.Broken);
				if (pressed.Volume > 1e-6f) rt->Grains.Crush(rt->Field, at, 0.09f);
				if (pressed.Volume > 1e-5f) rt->Fly({ sole.x, glm::vec3(rt->Place * glm::vec4(at.x, top, at.y, 1.0f)).y, sole.z }, forward * speed * 0.3f + glm::vec3(0.0f, 0.4f + 0.12f * speed, 0.0f), 0.08f, c.Dust * pressed.Volume * 3000.0f * (0.5f + std::min(speed, 6.0f)));
			}
		};
		const auto one = [&](entt::entity e) {
			Entity entity{ e, &scene };
			const glm::mat4 world = scene.GetWorldTransform(entity);
			Walker& w = m_Walkers[e];
			const glm::vec3 at(world[3]);
			glm::vec3 moved = w.Known ? at - w.Last : glm::vec3(0.0f);
			w.Last = at;
			moved.y = 0.0f;
			const float far_ = glm::length(moved);
			const bool jumped = far_ > 40.0f * dt;

			const auto* animator = registry.try_get<AnimatorComponent>(e);
			const auto* mesh = registry.try_get<MeshComponent>(e);
			const Skeleton* skeleton = animator && mesh && mesh->MeshModel ? mesh->MeshModel->GetSkeleton().get() : nullptr;
			if (skeleton && (skeleton->Nodes.empty() || animator->Pose.size() != skeleton->Nodes.size())) skeleton = nullptr;
			if (skeleton && w.Of != skeleton) {
				w.Of = skeleton;
				const Anim::HumanoidMap map = Anim::DetectHumanoid(*skeleton);
				w.Feet[0] = map[Anim::HumanBone::LeftFoot];
				w.Feet[1] = map[Anim::HumanBone::RightFoot];
				w.Toes[0] = map[Anim::HumanBone::LeftToes];
				w.Toes[1] = map[Anim::HumanBone::RightToes];
				w.Known = false;
			}
			if (skeleton && w.Feet[0] >= 0 && w.Feet[1] >= 0) {
				const glm::vec3 facing = glm::normalize(glm::mat3(world) * glm::vec3(0.0f, 0.0f, 1.0f));
				for (int i = 0; i < 2; i++) {
					const glm::vec3 ankle(world * glm::vec4(BoneAt(*skeleton, animator->Pose, w.Feet[i]), 1.0f));
					glm::vec3 forward = facing;
					if (w.Toes[i] >= 0) {
						const glm::vec3 toe(world * glm::vec4(BoneAt(*skeleton, animator->Pose, w.Toes[i]), 1.0f));
						if (glm::length(glm::vec2(toe.x - ankle.x, toe.z - ankle.z)) > 0.02f) forward = glm::normalize(glm::vec3(toe.x - ankle.x, 0.0f, toe.z - ankle.z));
						w.Sole = std::clamp(ankle.y - toe.y + 0.02f, 0.03f, 0.14f);
					}
					const glm::vec3 sole = ankle - glm::vec3(0.0f, w.Sole, 0.0f) + forward * 0.06f;
					if (w.Known && !jumped) press(sole, forward, glm::distance(sole, w.Was[i]) / dt);
					w.Was[i] = sole;
				}
			}
			else if (const auto* character = registry.try_get<CharacterController3DComponent>(e)) {
				// Nobody sees its legs: a step here, a step there
				const glm::vec3 feet = at - glm::vec3(0.0f, std::max(character->Height, 2.0f * character->Radius) * 0.5f, 0.0f);
				if (!character->IsGrounded || jumped) w.Stride = 1.0f;       // (both feet as it lands)
				else if (far_ > 1e-5f || w.Stride >= 1.0f) {
					w.Stride += far_;
					const float speed = far_ / dt, stride = glm::clamp(0.45f + 0.14f * speed, 0.45f, 1.3f);
					if (w.Stride >= std::min(stride, 1.0f)) {
						const glm::vec3 forward = far_ > 1e-5f ? moved / far_ : glm::vec3(0.0f, 0.0f, 1.0f), side(forward.z, 0.0f, -forward.x);
						const bool both = w.Stride >= 1.0f && speed < 6.0f;
						w.Stride = 0.0f;
						w.Left = !w.Left;
						for (int i = 0; i < (both ? 2 : 1); i++) press(feet + side * ((w.Left != (i == 1)) ? 0.11f : -0.11f), forward, speed);
					}
				}
			}
			w.Known = true;
		};
		if (m_Walkers.size() > 256) std::erase_if(m_Walkers, [&](const auto& w) { return !registry.valid(w.first); });
		for (auto e : registry.view<TransformComponent, AnimatorComponent, MeshComponent>()) one(e);
		for (auto e : registry.view<TransformComponent, CharacterController3DComponent>(entt::exclude<AnimatorComponent>)) one(e);
	}

	// ========================================================================
	// EACH FRAME
	// ========================================================================

	void LooseGroundSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto view = m_Context->Registry->view<LooseGroundComponent>();
		if (view.empty()) return;
		const float dt = std::min(static_cast<float>(ts), 0.1f);
		const bool runs = m_Running && mode != SceneMode::Paused;
		if (runs && dt > 0.0f) Walk(dt);
		m_LookAgain -= static_cast<float>(ts);
		const bool look = m_LookAgain <= 0.0f;
		if (look) m_LookAgain = kLookAgain;
		for (auto e : view) {
			auto& c = m_Context->Registry->get<LooseGroundComponent>(e);
			// (editing, what it is changes with each move of a slider; its ground, a few times a second)
			if (look || !c.Runtime || c.Runtime->Next || (!m_Running && !c.Runtime->Ready)) Prepare(e, c, false);
			Show(e, c);
		}
	}

	void LooseGroundSystem::Show(entt::entity e, LooseGroundComponent& c) {
		LooseGroundRuntime& rt = *c.Runtime;
		auto& registry = *m_Context->Registry;
		if (!registry.all_of<MeshComponent>(e)) registry.emplace<MeshComponent>(e);
		auto& mesh = registry.get<MeshComponent>(e);

		const GroundLook look{ c.Color, c.PackedColor, c.Roughness, c.Glow, c.Sparkle, c.Grain, c.LumpSize * std::min(c.Lumps * 2.0f, 1.0f) };
		const LooseLook shape{ &rt.Grains, 0.6f * look.Lumps, AreStones(c) };
		if (shape.Lumps != rt.LumpsShown || shape.Stones != rt.StonesShown) { rt.LumpsShown = shape.Lumps; rt.StonesShown = shape.Stones; rt.ShowAll = true; rt.Flying = nullptr; }
		if (!rt.Material || !(rt.Look == look) || rt.Surface != c.Surface) {
			rt.Look = look;
			rt.Surface = c.Surface;
			if (!rt.Material) rt.Material = CreateGroundMaterial(look, c.Surface);
			else { rt.Material->SetSurface(c.Surface); SetGroundLook(*rt.Material, look); }
		}
		if (!rt.Seen) rt.Seen = Model::CreateFromMeshes({});

		if (rt.Ready) {
			const glm::mat4 world = m_Context->OwningScene->GetWorldTransform({ e, m_Context->OwningScene });
			if (world != rt.ShownFrom) rt.ShowAll = true;
			const int across = rt.Field.TilesAcross(), along = rt.Field.TilesAlong(), count = across * along;
			// Tiles that nothing has touched are drawn together, kTogether x kTogether of them
			const int groupsAcross = (across + kTogether - 1) / kTogether, groupsAlong = (along + kTogether - 1) / kTogether;
			const auto groupOf = [&](int tile) { return tile / across / kTogether * groupsAcross + tile % across / kTogether; };
			const auto tilesOf = [&](int group, auto&& each) {
				const int gx = group % groupsAcross * kTogether, gz = group / groupsAcross * kTogether;
				for (int z = gz; z < std::min(gz + kTogether, along); z++) for (int x = gx; x < std::min(gx + kTogether, across); x++) each(z * across + x);
			};
			std::vector<int> changed = rt.Field.TakeChanged();
			const bool all = rt.ShowAll || static_cast<int>(rt.Tiles.size()) != count;
			if (all) {
				rt.Tiles.assign(static_cast<size_t>(count), nullptr);
				rt.Together.assign(static_cast<size_t>(groupsAcross) * groupsAlong, nullptr);
				changed.resize(static_cast<size_t>(count));
				for (int i = 0; i < count; i++) changed[i] = i;
				rt.ShownFrom = world;
			}
			bool others = all;
			if (!all && !changed.empty()) {
				std::vector<int> apart;
				for (int tile : changed) if (Ref<Mesh>& together = rt.Together[groupOf(tile)]) { together = nullptr; apart.push_back(groupOf(tile)); }
				if (!apart.empty()) {
					others = true;
					for (int group : apart) tilesOf(group, [&](int tile) { changed.push_back(tile); });
					std::sort(changed.begin(), changed.end());
					changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
				}
			}
			if (!changed.empty()) {
				const glm::mat4 toModel = glm::inverse(world) * rt.Place;
				std::vector<LooseTileMesh> made(changed.size());
				const auto build = [&](uint32_t i) { made[i] = BuildLooseTile(rt.Field, changed[i], toModel, shape); };
				if (changed.size() > 2 && JobSystem::IsInitialized()) JobSystem::Get().Wait(JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(changed.size()), build, 1, JobPriority::High));
				else for (uint32_t i = 0; i < changed.size(); i++) build(i);
				for (int tile : changed) rt.Measure(tile);
				if (all) {
					for (size_t group = 0; group < rt.Together.size(); group++) {
						LooseTileMesh whole;
						tilesOf(static_cast<int>(group), [&](int tile) {      // (changed[i] is i)
							const auto first = static_cast<uint32_t>(whole.Vertices.size());
							whole.Vertices.insert(whole.Vertices.end(), made[tile].Vertices.begin(), made[tile].Vertices.end());
							for (uint32_t i : made[tile].Indices) whole.Indices.push_back(first + i);
						});
						if (!whole.Indices.empty()) rt.Together[group] = CreateRef<Mesh>(whole.Vertices, whole.Indices);
					}
				}
				else for (size_t i = 0; i < changed.size(); i++) {
					Ref<Mesh>& tile = rt.Tiles[changed[i]];
					if (made[i].Indices.empty()) { others |= tile != nullptr; tile = nullptr; continue; }
					if (tile && tile->GetVertices().size() == made[i].Vertices.size() && tile->GetIndices() == made[i].Indices) {
						if (!tile->IsDynamic()) tile->SetDynamic();     // (it changed once: it will again)
						tile->UpdateVertices(std::move(made[i].Vertices));
						continue;
					}
					const bool again = tile != nullptr;
					tile = CreateRef<Mesh>(made[i].Vertices, made[i].Indices);
					if (again) tile->SetDynamic();
					others = true;
				}
			}
			rt.ShowAll = false;
			// Those that fly: a mesh of its own that is made again only when it is too small
			const int flying = static_cast<int>(rt.Grains.Flying().size());
			if (!flying) { others |= rt.Flying != nullptr; rt.Flying = nullptr; }
			else {
				const bool larger = !rt.Flying || flying > rt.FlyingRoom;
				if (larger) for (rt.FlyingRoom = 64; rt.FlyingRoom < flying;) rt.FlyingRoom *= 2;
				LooseTileMesh made = BuildLooseFlying(rt.Grains, rt.FlyingRoom, glm::inverse(world) * rt.Place, shape.Stones);
				if (larger) { rt.Flying = CreateRef<Mesh>(made.Vertices, made.Indices); rt.Flying->SetDynamic(); others = true; }
				else rt.Flying->UpdateVertices(std::move(made.Vertices));
			}
			if (others) {
				std::vector<Ref<Mesh>> seen;
				rt.Triangles = 0;
				for (const auto* list : { &rt.Together, &rt.Tiles }) for (const auto& tile : *list) if (tile) { seen.push_back(tile); rt.Triangles += static_cast<int>(tile->GetIndices().size() / 3); }
				if (rt.Flying) seen.push_back(rt.Flying);
				std::vector<uint32_t> material(seen.size(), 0);
				rt.Seen = Model::CreateFromMeshes(std::move(seen), std::move(material));
			}
		}
		if (mesh.MeshModel != rt.Seen || !mesh.Generated || mesh.GeneratedMaterials.empty() || mesh.GeneratedMaterials[0] != rt.Material) {
			mesh.MeshModel = rt.Seen;
			mesh.Generated = true;
			mesh.GeneratedMaterials = { rt.Material };
		}
		SetDust(rt.Dust, c);
		for (const auto& puff : rt.Puffs) rt.Dust.EmitAt(puff.At, puff.Velocity, puff.Radius, puff.Count);
		rt.Puffs.clear();
	}

	// ========================================================================
	// ASKING IT, AND CHANGING IT
	// ========================================================================

	bool LooseGroundSystem::Find(const glm::vec3& point, Place& place) {
		if (!m_Context || !m_Context->Registry) return false;
		bool found = false;
		for (auto e : m_Context->Registry->view<LooseGroundComponent>()) {
			auto& c = m_Context->Registry->get<LooseGroundComponent>(e);
			// (a script may ask in its Start, before this system has started)
			if (!c.Runtime || !c.Runtime->Ready) Prepare(e, c, true);
			const LooseGroundRuntime* rt = c.Runtime.get();
			if (!rt || !rt->Ready) continue;
			float height, top, thick;
			const glm::vec2 at = rt->In(point, height);
			if (!rt->Field.TopAt(at, top, thick) || thick < 0.004f || height < top - thick - 0.5f || height > rt->High + 2.0f) continue;
			const glm::vec3 surface(rt->Place * glm::vec4(at.x, top, at.y, 1.0f));
			if (found && surface.y <= place.Surface.y) continue;
			found = true;
			place.Of = Entity{ e, m_Context->OwningScene };
			place.Surface = surface;
			place.Thick = thick;
			const glm::ivec2 cell = glm::clamp(glm::ivec2(at / rt->Field.Cell()), glm::ivec2(0), glm::ivec2(rt->Field.Across(), rt->Field.Along()) - 1);
			place.Firm = surface.y - top + std::min(rt->Field.HoldsAt(cell.x, cell.y, kFoot), top);
		}
		return found;
	}

	float LooseGroundSystem::Dig(const glm::vec3& point, float radius, float depth) {
		Place place;
		if (!Find(point, place)) return 0.0f;
		auto& c = place.Of.GetComponent<LooseGroundComponent>();
		LooseGroundRuntime& rt = *c.Runtime;
		float height;
		float broken = 0.0f;
		const glm::vec2 at = rt.In(point, height);
		const float out = rt.Field.Dig(at, radius, depth, &broken);
		rt.Throw(at, glm::vec2(radius * 0.8f), glm::vec2(0.0f), 1.2f + 2.0f * std::sqrt(std::max(depth, 0.0f)), broken);
		rt.Fly(place.Surface, glm::vec3(0.0f, 1.5f + 2.0f * std::sqrt(std::max(depth, 0.0f)), 0.0f), radius * 0.6f, c.Dust * std::min(out * 4000.0f, 120.0f));
		return out;
	}

	bool LooseGroundSystem::Pour(const glm::vec3& point, float radius, float volume) {
		if (!m_Context || !m_Context->Registry) return false;
		// (there may be nothing of it there yet)
		for (auto e : m_Context->Registry->view<LooseGroundComponent>()) {
			LooseGroundRuntime* rt = m_Context->Registry->get<LooseGroundComponent>(e).Runtime.get();
			if (!rt || !rt->Ready) continue;
			float height, top, thick;
			const glm::vec2 at = rt->In(point, height);
			if (!rt->Field.TopAt(at, top, thick) || height < top - thick - 0.5f || height > rt->High + 50.0f) continue;
			rt->Field.Pour(at, radius, volume);
			return true;
		}
		return false;
	}

	void LooseGroundSystem::Blast(const glm::vec3& center, float radius, float force) {
		Place place;
		if (!Find(center, place)) return;
		const float over = std::max(center.y - place.Surface.y, 0.0f);
		if (over > 0.6f * radius) return;
		const float near_ = 1.0f - over / (0.6f * radius);
		// (500 N s: a grenade)
		const float wide = std::min(0.35f * radius, 0.25f + 0.04f * std::sqrt(std::max(force, 0.0f))) * near_;
		Dig(center, wide, wide * 0.7f);
	}

	LooseGroundSystem::Status LooseGroundSystem::StatusOf(const LooseGroundComponent& c) {
		Status s;
		const LooseGroundRuntime* rt = c.Runtime.get();
		if (!rt || !rt->Ready) return s;
		s.Ready = true;
		s.NoGround = rt->NoGround;
		s.Cells = rt->Field.Across() * rt->Field.Along();
		s.Cell = rt->Field.Cell();
		s.Triangles = rt->Triangles;
		s.Bodies = rt->Bodies;
		s.Flying = rt->Grains.FlyingCount();
		s.Lying = rt->Grains.RestingCount();
		s.Awake = rt->Field.AwakeTiles();
		s.Tiles = rt->Field.TilesAcross() * rt->Field.TilesAlong();
		s.Milliseconds = rt->Milliseconds;
		return s;
	}

	ParticleSystemComponent* LooseGroundSystem::DustOf(const LooseGroundComponent& c) { return c.Runtime ? &c.Runtime->Dust : nullptr; }

}
