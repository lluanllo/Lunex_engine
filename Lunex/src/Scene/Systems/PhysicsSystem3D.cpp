#include "stpch.h"
#include "Nature/Grown.h"
#include "PhysicsSystem3D.h"
#include "Physics/Cable/RopeLimit.h"
#include "Core/FrameProfiler.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Physics/Physics.h"
#include "Physics/PhysicsLayers.h"
#include "Physics/MeshShapes.h"
#include "Physics/PhysicsUtils.h"
#include "Physics/TerrainShape.h"
#include "Core/JobSystem/JobSystem.h"

#include <set>
#include <tuple>

namespace Lunex {

	PhysicsSystem3D::~PhysicsSystem3D() {
		if (m_Initialized) {
			ShutdownPhysics();
		}
	}

	// ========================================================================
	// ISceneSystem Interface
	// ========================================================================

	void PhysicsSystem3D::OnAttach(SceneContext& context) {
		m_Context = &context;
		LNX_LOG_TRACE("PhysicsSystem3D attached");
	}

	void PhysicsSystem3D::OnDetach() {
		if (m_Initialized) {
			ShutdownPhysics();
		}
		m_Context = nullptr;
		LNX_LOG_TRACE("PhysicsSystem3D detached");
	}

	struct PhysicsSystem3D::Making {
		std::vector<MeshShapes::Key> Keys;
		std::vector<std::shared_ptr<btCollisionShape>> Shapes;
		Ref<JobCounter> Pending;
	};

	PreloadStep PhysicsSystem3D::OnPreload() {
		if (m_Preloaded) return PreloadStep::Done;
		if (!m_Making) {
			auto making = std::make_shared<Making>();
			std::set<std::tuple<const Model*, float, float, float, bool>> seen;
			for (auto e : m_Context->Registry->view<Rigidbody3DComponent, MeshCollider3DComponent, MeshComponent>()) {
				MeshShapes::Key key;
				if (MeshShapeOf(e, key) && seen.insert({ key.Source.get(), key.Scale.x, key.Scale.y, key.Scale.z, key.Convex }).second) making->Keys.push_back(std::move(key));
			}
			if (making->Keys.empty()) { m_Preloaded = true; return PreloadStep::Done; }
			making->Pending = JobSystem::Get().CreateCounter(1);
			m_Making = ReleasedOnMainThread(std::move(making));   // (its keys hold models)
			JobSystem::Get().ScheduleIO([making = m_Making] { for (const auto& key : making->Keys) making->Shapes.push_back(MeshShapes::Make(key)); }, m_Making->Pending);
			return PreloadStep::More;
		}
		if (!JobSystem::Get().Poll(m_Making->Pending)) return PreloadStep::Waiting;
		for (size_t i = 0; i < m_Making->Shapes.size(); i++)
			if (auto shape = MeshShapes::Add(m_Making->Keys[i], std::move(m_Making->Shapes[i]))) m_Shapes.push_back(std::move(shape));
		m_Making = nullptr;
		m_Preloaded = true;
		return PreloadStep::Done;
	}

	void PhysicsSystem3D::OnRuntimeStart(SceneMode mode) {
		// (already: a script asked the physics world something in its Start)
		if (!IsActiveInMode(mode) || m_Initialized) return;
		
		InitializePhysics();
		CreateRigidBodies();
		m_Shapes.clear();
		m_Making = nullptr;   // (not ready in time: made again above)
		m_Context->Registry->on_destroy<Rigidbody3DComponent>().connect<&PhysicsSystem3D::OnRigidbodyDestroyed>(this);
		m_Context->Registry->on_destroy<JointComponent>().connect<&PhysicsSystem3D::OnJointDestroyed>(this);
		// Ropes are solved before every substep
		PhysicsCore::Get().GetWorld()->GetDynamicsWorld()->setInternalTickCallback(
			[](btDynamicsWorld* world, btScalar dt) {
				auto* self = static_cast<PhysicsSystem3D*>(world->getWorldUserInfo());
				self->SolveRopes(dt);
				for (PhysicsTick* tick : self->m_Ticks) tick->BeforeStep(*static_cast<btDiscreteDynamicsWorld*>(world), dt);
			}, this, true);
		PhysicsCore::Get().GetWorld()->GetDynamicsWorld()->setInternalTickCallback(
			[](btDynamicsWorld* world, btScalar dt) {
				const auto& ticks = static_cast<PhysicsSystem3D*>(world->getWorldUserInfo())->m_Ticks;
				if (ticks.empty()) return;
				FrameProfiler::Begin("After each step");
				for (auto tick = ticks.rbegin(); tick != ticks.rend(); ++tick) (*tick)->AfterStep(*static_cast<btDiscreteDynamicsWorld*>(world), dt);
				FrameProfiler::End();
			}, this, false);
		CreatePendingJoints();
		
		LNX_LOG_INFO("PhysicsSystem3D started (mode: {0})", SceneModeToString(mode));
	}

	void PhysicsSystem3D::OnRuntimeStop() {
		if (m_Context && m_Context->Registry) {
			m_Context->Registry->on_destroy<Rigidbody3DComponent>().disconnect<&PhysicsSystem3D::OnRigidbodyDestroyed>(this);
			m_Context->Registry->on_destroy<JointComponent>().disconnect<&PhysicsSystem3D::OnJointDestroyed>(this);
			if (m_Initialized)
				for (auto e : m_Context->Registry->view<JointComponent>()) DestroyJoint(m_Context->Registry->get<JointComponent>(e));
		}
		CleanupRuntimeBodies();
		ShutdownPhysics();
		
		LNX_LOG_INFO("PhysicsSystem3D stopped");
	}

	void PhysicsSystem3D::OnUpdate(Timestep ts, SceneMode mode) {
		if (!IsActiveInMode(mode) || !m_Initialized) return;

		CreatePendingBodies();
		CreatePendingJoints();
		FollowTerrains();

		// Apply transform edits made by scripts / editor since the last step
		PushTransformsToPhysics();

		// Step physics with fixed timestep
		PhysicsCore::Get().GetWorld()->StepSimulation(
			ts, 
			m_Settings.MaxSubsteps, 
			m_Settings.FixedTimestep
		);
		
		UpdateBrokenJoints();

		// Clamp velocities for stability
		ClampVelocities();
		
		// Sync transforms from physics
		SyncTransformsFromPhysics();
	}

	void PhysicsSystem3D::OnFixedUpdate(float fixedDeltaTime) {
		// Physics stepping is handled in OnUpdate with Bullet's internal substeps
	}

	void PhysicsSystem3D::OnSceneEvent(const SceneSystemEvent& event) {
		switch (event.Type) {
			case SceneEventType::EntityDestroyed:
				// Could cleanup physics body here if needed
				break;
			default:
				break;
		}
	}

	// ========================================================================
	// Physics3D Specific API
	// ========================================================================

	void PhysicsSystem3D::SetSettings(const Physics3DSettings& settings) {
		m_Settings = settings;
		
		if (m_Initialized) {
			PhysicsCore::Get().GetWorld()->SetGravity(m_Settings.Gravity);
		}
	}

	// ========================================================================
	// Internal Methods
	// ========================================================================

	void PhysicsSystem3D::InitializePhysics() {
		// Read current global PhysicsCore config (set by SettingsPanel presets)
		const PhysicsConfig& globalConfig = PhysicsCore::Get().GetConfig();
		
		// Use global gravity if our local settings haven't been explicitly changed
		// (i.e., if they're still at the default value)
		m_Settings.Gravity = globalConfig.Gravity;
		m_Settings.FixedTimestep = globalConfig.FixedTimestep;
		
		PhysicsConfig config;
		config.Gravity = m_Settings.Gravity;
		config.FixedTimestep = m_Settings.FixedTimestep;
		config.MaxSubSteps = m_Settings.MaxSubsteps;
		config.SolverIterations = globalConfig.SolverIterations;
		config.DefaultCcdMotionThreshold = globalConfig.DefaultCcdMotionThreshold;
		config.DefaultCcdSweptSphereRadius = globalConfig.DefaultCcdSweptSphereRadius;
		config.EnableDebugDraw = globalConfig.EnableDebugDraw;
		PhysicsCore::Get().Initialize(config);
		
		m_Initialized = true;
		m_TimeAccumulator = 0.0f;
	}

	void PhysicsSystem3D::AddTick(PhysicsTick* tick) {
		if (std::find(m_Ticks.begin(), m_Ticks.end(), tick) == m_Ticks.end()) m_Ticks.push_back(tick);
	}

	void PhysicsSystem3D::RemoveTick(PhysicsTick* tick) { std::erase(m_Ticks, tick); }

	void PhysicsSystem3D::SetCarried(const std::vector<entt::entity>& entities) {
		if (!m_Initialized || (m_Carried.empty() && entities.empty())) return;
		btDiscreteDynamicsWorld& world = *PhysicsCore::Get().GetWorld()->GetDynamicsWorld();
		entt::registry& registry = *m_Context->Registry;
		const auto bodyOf = [&registry](entt::entity e) -> btRigidBody* {
			const auto* rb3d = registry.valid(e) ? registry.try_get<Rigidbody3DComponent>(e) : nullptr;
			return rb3d && rb3d->RuntimeBody ? static_cast<RigidBodyComponent*>(rb3d->RuntimeBody)->GetRigidBody() : nullptr;
		};
		for (auto it = m_Carried.begin(); it != m_Carried.end();) {
			const bool same = bodyOf(it->first) == it->second.Body();   // (else it is gone: nothing to give back)
			if (same && std::find(entities.begin(), entities.end(), it->first) != entities.end()) { ++it; continue; }
			if (same) it->second.Release(world);
			it = m_Carried.erase(it);
		}
		for (entt::entity e : entities) {
			btRigidBody* body = bodyOf(e);
			if (body && !body->isKinematicObject() && body->hasContactResponse() && !m_Carried.contains(e)) m_Carried[e].Take(world, *body);
		}
	}

	void PhysicsSystem3D::ReplaceBody(entt::entity e) {
		auto* rb3d = m_Context->Registry->try_get<Rigidbody3DComponent>(e);
		if (!rb3d) return;
		DestroyJointsOf(e);
		DestroyBody(*rb3d);
		rb3d->Replaced = true;
	}

	void PhysicsSystem3D::ShutdownPhysics() {
		m_Terrains.clear();
		m_Carried.clear();
		const std::vector<PhysicsTick*> ticks = m_Ticks;   // (some leave when it closes)
		if (PhysicsWorld* world = PhysicsCore::Get().GetWorld(); m_Initialized && world)
			for (PhysicsTick* tick : ticks) tick->WorldClosing(*world->GetDynamicsWorld());
		PhysicsCore::Get().Shutdown();
		m_Initialized = false;
	}

	void PhysicsSystem3D::CreateRigidBodies() {
		if (!m_Context || !m_Context->Registry) return;
		
		auto view = m_Context->Registry->view<TransformComponent, Rigidbody3DComponent>();
		for (auto e : view) CreateBodyFor(e);
	}

	// Bodies for entities spawned while running (particles, prefabs instantiated by scripts)
	void PhysicsSystem3D::CreatePendingBodies() {
		auto view = m_Context->Registry->view<TransformComponent, Rigidbody3DComponent>();
		for (auto e : view)
			if (const auto& rb3d = view.get<Rigidbody3DComponent>(e); !rb3d.RuntimeBody && !rb3d.Replaced) CreateBodyFor(e);
	}

	void PhysicsSystem3D::FollowTerrains() {
		for (auto it = m_Terrains.begin(); it != m_Terrains.end();) {
			const entt::entity e = it->first;
			auto* terrain = m_Context->Registry->valid(e) ? m_Context->Registry->try_get<TerrainComponent>(e) : nullptr;
			auto* rb3d = terrain ? m_Context->Registry->try_get<Rigidbody3DComponent>(e) : nullptr;
			if (!rb3d || !rb3d->RuntimeBody) { it = m_Terrains.erase(it); continue; }
			const std::shared_ptr<TerrainShape> shape = it->second;
			++it;
			if (shape->GetRevision() == terrain->Heights.GetRevision()) continue;
			const Terrain::Heightfield& heights = terrain->Heights;
			Terrain::SampleRect changed;
			if (!shape->Update(heights, changed)) {
				DestroyJointsOf(e);
				DestroyBody(*rb3d);
				m_Terrains.erase(e);   // (when it gets no other shape, the old one must not be tried again)
				CreateBodyFor(e);
				changed = heights.All();
				it = m_Terrains.begin();   // (it changed; the ones already done are up to date)
			}
			if (changed.IsEmpty()) continue;
			// What is over the place that changed: awake, and never under the ground that came up
			const glm::mat4 world = m_Context->OwningScene->GetWorldTransform({ e, m_Context->OwningScene }), inverse = glm::inverse(world);
			const glm::vec2 lo = heights.SampleToLocal(static_cast<float>(changed.Min.x), static_cast<float>(changed.Min.y)), hi = heights.SampleToLocal(static_cast<float>(changed.Max.x), static_cast<float>(changed.Max.y));
			for (auto other : m_Context->Registry->view<Rigidbody3DComponent>()) {
				auto& body3d = m_Context->Registry->get<Rigidbody3DComponent>(other);
				btRigidBody* body = body3d.RuntimeBody ? static_cast<RigidBodyComponent*>(body3d.RuntimeBody)->GetRigidBody() : nullptr;
				if (!body || body->isStaticOrKinematicObject()) continue;
				btVector3 low, high;
				body->getAabb(low, high);
				const glm::vec3 middle = PhysicsUtils::ToGLM((low + high) * 0.5f);
				const glm::vec3 local(inverse * glm::vec4(middle, 1.0f));
				const float reach = 0.5f * (high - low).length();
				if (local.x < glm::min(lo.x, hi.x) - reach || local.x > glm::max(lo.x, hi.x) + reach || local.z < glm::min(lo.y, hi.y) - reach || local.z > glm::max(lo.y, hi.y) + reach) continue;
				const float ground = (world * glm::vec4(local.x, heights.HeightAt({ local.x, local.z }), local.z, 1.0f)).y;
				// (its middle was over the ground, and now it is not)
				if (middle.y < ground && middle.y > ground - 4.0f) body->translate({ 0.0f, ground - static_cast<float>(low.y()), 0.0f });
				body->activate(true);
			}
		}
	}

	void PhysicsSystem3D::DestroyBody(Rigidbody3DComponent& rb3d) {
		if (rb3d.RuntimeBody) {
			RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
			body->Destroy(PhysicsCore::Get().GetWorld());
			delete body;
			rb3d.RuntimeBody = nullptr;
		}
		if (rb3d.RuntimeCollider) {
			delete static_cast<ColliderComponent*>(rb3d.RuntimeCollider);
			rb3d.RuntimeCollider = nullptr;
		}
	}

	void PhysicsSystem3D::OnRigidbodyDestroyed(entt::registry& registry, entt::entity e) {
		// Entity destroyed while running: its body must leave the world with it (and the joints that use it)
		if (m_Initialized) DestroyJointsOf(e);
		if (m_Initialized) DestroyBody(registry.get<Rigidbody3DComponent>(e));
	}

	bool PhysicsSystem3D::MeshShapeOf(entt::entity e, MeshShapes::Key& key) {
		Scene& scene = *m_Context->OwningScene;
		Entity entity{ e, &scene };
		if (!entity.HasComponent<Rigidbody3DComponent>() || !entity.HasComponent<MeshCollider3DComponent>() || !entity.HasComponent<MeshComponent>()) return false;
		// (the first of these is the one that counts)
		if (entity.HasComponent<BoxCollider3DComponent>() || entity.HasComponent<SphereCollider3DComponent>() || entity.HasComponent<CapsuleCollider3DComponent>()
			|| entity.HasComponent<CylinderCollider3DComponent>() || entity.HasComponent<ConeCollider3DComponent>()) return false;
		const auto& collider = entity.GetComponent<MeshCollider3DComponent>();
		const auto& mesh = entity.GetComponent<MeshComponent>();
		if (!collider.UseEntityMesh || mesh.Generated || !mesh.Asset) return false;
		key = { mesh.MeshModel, scene.GetWorldPose(entity).Scale, collider.Type == MeshCollider3DComponent::CollisionType::Convex };
		return key.Source != nullptr;
	}

	void PhysicsSystem3D::CreateBodyFor(entt::entity e) {
		{
			const TransformComponent transform = m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene });
			auto& rb3d = m_Context->Registry->get<Rigidbody3DComponent>(e);
			
			// Create collider
			ColliderComponent* collider = new ColliderComponent();
			
			if (m_Context->Registry->all_of<BoxCollider3DComponent>(e)) {
				auto& bc3d = m_Context->Registry->get<BoxCollider3DComponent>(e);
				glm::vec3 scaledHalfExtents = bc3d.HalfExtents * transform.Scale;
				collider->CreateBoxShape(scaledHalfExtents);
				collider->SetOffset(bc3d.Offset * transform.Scale);
			}
			else if (m_Context->Registry->all_of<SphereCollider3DComponent>(e)) {
				auto& sc3d = m_Context->Registry->get<SphereCollider3DComponent>(e);
				float scaledRadius = sc3d.Radius * std::max({ 
					transform.Scale.x, 
					transform.Scale.y, 
					transform.Scale.z 
				});
				collider->CreateSphereShape(scaledRadius);
				collider->SetOffset(sc3d.Offset * transform.Scale);
			}
			else if (m_Context->Registry->all_of<CapsuleCollider3DComponent>(e)) {
				auto& cc3d = m_Context->Registry->get<CapsuleCollider3DComponent>(e);
				float scaledRadius = cc3d.Radius * std::max(transform.Scale.x, transform.Scale.z);
				float scaledHeight = cc3d.Height * transform.Scale.y;
				collider->CreateCapsuleShape(scaledRadius, scaledHeight);
				collider->SetOffset(cc3d.Offset * transform.Scale);
			}
			else if (m_Context->Registry->all_of<CylinderCollider3DComponent>(e)) {
				auto& cy3d = m_Context->Registry->get<CylinderCollider3DComponent>(e);
				glm::vec3 scaledHalfExtents = cy3d.HalfExtents * transform.Scale;
				collider->CreateCylinderShape(scaledHalfExtents);
				collider->SetOffset(cy3d.Offset * transform.Scale);
			}
			else if (m_Context->Registry->all_of<ConeCollider3DComponent>(e)) {
				auto& cn3d = m_Context->Registry->get<ConeCollider3DComponent>(e);
				float scaledRadius = cn3d.Radius * std::max(transform.Scale.x, transform.Scale.z);
				float scaledHeight = cn3d.Height * transform.Scale.y;
				collider->CreateConeShape(scaledRadius, scaledHeight);
				collider->SetOffset(cn3d.Offset * transform.Scale);
			}
			else if (m_Context->Registry->all_of<MeshCollider3DComponent>(e)) {
				auto& mc3d = m_Context->Registry->get<MeshCollider3DComponent>(e);
				bool created = false;
				
				if (mc3d.UseEntityMesh && m_Context->Registry->all_of<MeshComponent>(e)) {
					auto& meshComp = m_Context->Registry->get<MeshComponent>(e);
					MeshShapes::Key key;
					const auto* terrain = m_Context->Registry->try_get<TerrainComponent>(e);
					if (auto ground = terrain && !meshComp.Generated && mc3d.Type == MeshCollider3DComponent::CollisionType::Concave ? TerrainShape::Make(terrain->Heights, transform.Scale) : nullptr) {
						collider->UseShape({ ground, ground->GetShape() }, ColliderComponent::ShapeType::TriangleMesh);
						collider->SetOffset({ 0.0f, ground->GetMiddle(), 0.0f });
						m_Terrains[e] = std::move(ground);
						created = true;
					}
					else if (const auto* nature = m_Context->Registry->try_get<NatureComponent>(e); nature && nature->Shown) {
						// (only its trunks and its stone: nobody bumps into a leaf)
						std::vector<glm::vec3> points = nature->Shown->SolidPoints;
						for (glm::vec3& p : points) p *= transform.Scale;
						if (!points.empty()) {
							if (mc3d.Type == MeshCollider3DComponent::CollisionType::Convex) collider->CreateConvexHullShape(points);
							else collider->CreateTriangleMeshShape(points, nature->Shown->SolidIndices);
							created = true;
						}
					}
					else if (auto shape = MeshShapeOf(e, key) ? MeshShapes::Get(key) : nullptr) {
						collider->UseShape(std::move(shape), mc3d.Type == MeshCollider3DComponent::CollisionType::Convex
							? ColliderComponent::ShapeType::ConvexHull : ColliderComponent::ShapeType::TriangleMesh);
						created = true;
					}
					else if (meshComp.MeshModel) {
						std::vector<glm::vec3> vertices;
						std::vector<uint32_t> indices;
						for (const auto& submesh : meshComp.MeshModel->GetMeshes()) {
							uint32_t offset = static_cast<uint32_t>(vertices.size());
							for (const auto& v : submesh->GetVertices()) {
								vertices.push_back(v.Position * transform.Scale);
							}
							for (const auto& idx : submesh->GetIndices()) {
								indices.push_back(idx + offset);
							}
						}
						if (!vertices.empty()) {
							if (mc3d.Type == MeshCollider3DComponent::CollisionType::Convex) {
								collider->CreateConvexHullShape(vertices);
							} else {
								collider->CreateTriangleMeshShape(vertices, indices);
							}
							created = true;
						}
					}
				}
				else if (!mc3d.Vertices.empty()) {
					if (mc3d.Type == MeshCollider3DComponent::CollisionType::Convex) {
						collider->CreateConvexHullShape(mc3d.Vertices);
					} else {
						collider->CreateTriangleMeshShape(mc3d.Vertices, mc3d.Indices);
					}
					created = true;
				}
				
				if (!created) {
					collider->CreateBoxShape(glm::vec3(0.5f) * transform.Scale);
				}
			}
			else {
				// Default box collider
				collider->CreateBoxShape(glm::vec3(0.5f) * transform.Scale);
			}
			
			rb3d.RuntimeCollider = collider;
			
			// Create physics material
			PhysicsMaterial material;
			material.Mass = rb3d.Mass;
			material.Friction = rb3d.Friction;
			material.Restitution = rb3d.Restitution;
			material.LinearDamping = rb3d.LinearDamping;
			material.AngularDamping = rb3d.AngularDamping;
			material.IsStatic = (rb3d.Type == Rigidbody3DComponent::BodyType::Static);
			material.IsKinematic = (rb3d.Type == Rigidbody3DComponent::BodyType::Kinematic);
			material.IsTrigger = rb3d.IsTrigger;
			material.UseCCD = rb3d.UseCCD;
			material.CcdMotionThreshold = rb3d.CcdMotionThreshold;
			material.CcdSweptSphereRadius = rb3d.CcdSweptSphereRadius;
			
			glm::quat rotation = glm::quat(transform.Rotation);
			
			// Create rigid body
			RigidBodyComponent* body = new RigidBodyComponent();
			const int layer = std::clamp(rb3d.Layer, 0, PhysicsLayers::kCount - 1);
			body->SetCollisionGroup(PhysicsLayers::Group(layer));
			body->SetCollisionMask(PhysicsLayers::Mask(layer));
			body->Create(
				PhysicsCore::Get().GetWorld(),
				collider,
				material,
				transform.Translation,
				rotation
			);
			
			// Apply constraints
			body->SetLinearFactor(rb3d.LinearFactor);
			body->SetAngularFactor(rb3d.AngularFactor);
			if (rb3d.Type == Rigidbody3DComponent::BodyType::Dynamic && !rb3d.Launched) {
				rb3d.Launched = true;
				if (rb3d.StartVelocity != glm::vec3(0.0f)) body->SetLinearVelocity(rb3d.StartVelocity);
				if (rb3d.StartSpin != glm::vec3(0.0f)) body->SetAngularVelocity(rb3d.StartSpin);
			}
			
			// Store user pointer for collision callbacks
			BodyOwner::Set(*body->GetRigidBody(), e);
			
			rb3d.RuntimeBody = body;
			RememberPose(e, rb3d);
		}
	}

	// ========================================================================
	// JOINTS
	// ========================================================================

	static btRigidBody* RawBody(entt::registry& registry, entt::entity e) {
		auto* rb = registry.try_get<Rigidbody3DComponent>(e);
		return rb && rb->RuntimeBody ? static_cast<RigidBodyComponent*>(rb->RuntimeBody)->GetRigidBody() : nullptr;
	}

	// Where the entity of a body is: the body is at the center of its collider, and anchors are relative to the entity
	static btTransform EntityFrame(entt::registry& registry, entt::entity e) {
		return static_cast<RigidBodyComponent*>(registry.get<Rigidbody3DComponent>(e).RuntimeBody)->GetEntityFrame();
	}

	void* PhysicsSystem3D::BodyOf(uint64_t uuid) const {
		auto it = m_JointLookup.find(uuid);
		if (it == m_JointLookup.end() || !m_Context->Registry->valid(it->second)) return nullptr;
		return RawBody(*m_Context->Registry, it->second);
	}

	btRigidBody* PhysicsSystem3D::BodyOf(entt::entity e, btTransform& place) const {
		auto& registry = *m_Context->Registry;
		if (!registry.valid(e) || !registry.all_of<Rigidbody3DComponent>(e)) return nullptr;
		btRigidBody* body = RawBody(registry, e);
		if (body) place = EntityFrame(registry, e);
		return body;
	}

	void PhysicsSystem3D::CreatePendingJoints() {
		auto& registry = *m_Context->Registry;
		auto view = registry.view<JointComponent, TransformComponent>();
		m_JointLookup.clear();
		if (view.begin() == view.end()) return;
		for (auto e : registry.view<IDComponent, Rigidbody3DComponent>()) m_JointLookup[static_cast<uint64_t>(registry.get<IDComponent>(e).ID)] = e;

		for (auto e : view) {
			auto& joint = view.get<JointComponent>(e);
			joint.BrokeThisFrame = false;
			if (joint.Created || joint.Broken) continue;
			btRigidBody* a = RawBody(registry, e);
			btRigidBody* b = joint.ConnectedEntity ? static_cast<btRigidBody*>(BodyOf(joint.ConnectedEntity)) : &btTypedConstraint::getFixedBody();
			if (!a || !b || a == b) continue;   // needs a Rigidbody 3D on both sides

			const glm::vec3 scale = m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene }).Scale;
			const btTransform entityA = EntityFrame(registry, e), xfA = a->getWorldTransform(), xfB = b->getWorldTransform();
			const btVector3 anchor = entityA * btVector3(joint.Anchor.x * scale.x, joint.Anchor.y * scale.y, joint.Anchor.z * scale.z);
			// Joint frame in the world: Z = axis
			btVector3 axis = entityA.getBasis() * btVector3(joint.Axis.x, joint.Axis.y, joint.Axis.z);
			if (axis.length2() < 1e-8f) axis = btVector3(0, 1, 0);
			axis.normalize();
			btVector3 side, up;
			btPlaneSpace1(axis, side, up);
			const btTransform frame(btMatrix3x3(side.x(), up.x(), axis.x(), side.y(), up.y(), axis.y(), side.z(), up.z(), axis.z()), anchor);
			const btTransform frameA = xfA.inverse() * frame, frameB = xfB.inverse() * frame;

			btTypedConstraint* constraint = nullptr;
			switch (joint.Type) {
				case JointComponent::JointType::Fixed:
					constraint = new btFixedConstraint(*a, *b, frameA, frameB);
					break;
				case JointComponent::JointType::BallSocket:
					if (joint.UseLimits) {
						// Cone-twist axis = X of its frames
						const btTransform cone(btMatrix3x3(axis.x(), side.x(), up.x(), axis.y(), side.y(), up.y(), axis.z(), side.z(), up.z()), anchor);
						auto* c = new btConeTwistConstraint(*a, *b, xfA.inverse() * cone, xfB.inverse() * cone);
						const float limit = glm::radians(std::max(std::abs(joint.LowerLimit), std::abs(joint.UpperLimit)));
						c->setLimit(limit, limit, SIMD_PI);
						constraint = c;
					}
					else constraint = new btPoint2PointConstraint(*a, *b, xfA.inverse() * anchor, xfB.inverse() * anchor);
					break;
				case JointComponent::JointType::Hinge: {
					auto* c = new btHingeConstraint(*a, *b, frameA, frameB);
					if (joint.UseLimits) c->setLimit(glm::radians(joint.LowerLimit), glm::radians(joint.UpperLimit));
					if (joint.UseMotor) c->enableAngularMotor(true, glm::radians(joint.MotorSpeed), joint.MotorForce / 60.0f);
					constraint = c;
					break;
				}
				case JointComponent::JointType::Slider: {
					// Slider axis = X of its frames
					const btTransform rail(btMatrix3x3(axis.x(), side.x(), up.x(), axis.y(), side.y(), up.y(), axis.z(), side.z(), up.z()), anchor);
					auto* c = new btSliderConstraint(*a, *b, xfA.inverse() * rail, xfB.inverse() * rail, false);   // (this body along the axis, not the other one)
					c->setLowerLinLimit(joint.UseLimits ? joint.LowerLimit : 1.0f);   // lower > upper = free
					c->setUpperLinLimit(joint.UseLimits ? joint.UpperLimit : -1.0f);
					c->setLowerAngLimit(0.0f);
					c->setUpperAngLimit(0.0f);
					if (joint.UseMotor) { c->setPoweredLinMotor(true); c->setTargetLinMotorVelocity(joint.MotorSpeed); c->setMaxLinMotorForce(joint.MotorForce); }
					constraint = c;
					break;
				}
				case JointComponent::JointType::Spring: {
					auto* c = new btGeneric6DofSpring2Constraint(*a, *b, frameA, frameB);
					for (int i = 0; i < 3; i++) {
						c->setLimit(i, 1.0f, -1.0f);       // free, held by the spring
						c->setLimit(i + 3, 1.0f, -1.0f);
						c->enableSpring(i, true);
						c->setStiffness(i, joint.Stiffness);
						c->setDamping(i, joint.SpringDamping);
						c->setEquilibriumPoint(i, 0.0f);
					}
					constraint = c;
					break;
				}
				case JointComponent::JointType::Rope:
					// Solved by SolveRopes: the anchor of the other body is where its entity is (or the start point in the world)
					joint.RuntimeAnchorB = joint.ConnectedEntity ? glm::vec3(0.0f) : glm::vec3(anchor.x(), anchor.y(), anchor.z());
					if (!joint.ConnectedEntity && joint.RopeLength > 0.0f) joint.RuntimeAnchorB.y += joint.RopeLength;
					joint.RuntimeLength = joint.RopeLength > 0.0f ? joint.RopeLength : (anchor - (joint.ConnectedEntity ? EntityFrame(registry, m_JointLookup[joint.ConnectedEntity]) : xfB).getOrigin()).length();
					break;
			}
			joint.Created = true;
			a->activate();
			if (!constraint) continue;
			if (joint.Breakable) constraint->setBreakingImpulseThreshold(std::max(joint.BreakForce, 0.0f) * m_Settings.FixedTimestep);
			PhysicsCore::Get().GetWorld()->GetDynamicsWorld()->addConstraint(constraint, !joint.CollideConnected);
			joint.Runtime = constraint;
		}
	}

	void PhysicsSystem3D::SolveRopes(float dt) {
		if (!m_Context || dt <= 0.0f) return;
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<JointComponent, TransformComponent>()) {
			auto& joint = registry.get<JointComponent>(e);
			if (joint.Type != JointComponent::JointType::Rope || !joint.Created || joint.Broken) continue;
			btRigidBody* a = RawBody(registry, e);
			btRigidBody* b = joint.ConnectedEntity ? static_cast<btRigidBody*>(BodyOf(joint.ConnectedEntity)) : nullptr;
			if (!a || (joint.ConnectedEntity && !b)) continue;
			const glm::vec3 scale = m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene }).Scale;
			const btVector3 pa = EntityFrame(registry, e) * btVector3(joint.Anchor.x * scale.x, joint.Anchor.y * scale.y, joint.Anchor.z * scale.z);
			const btVector3 local(joint.RuntimeAnchorB.x, joint.RuntimeAnchorB.y, joint.RuntimeAnchorB.z);
			const btVector3 pb = b ? EntityFrame(registry, m_JointLookup[joint.ConnectedEntity]) * local : local;
			const float most = joint.Breakable ? std::max(joint.BreakForce * dt, 1e-6f) : 0.0f;
			if (HoldWithRope(a, pa, b, pb, joint.RuntimeLength, dt, most) > most && joint.Breakable) joint.Broken = joint.BrokeThisFrame = true;
		}
	}

	void PhysicsSystem3D::UpdateBrokenJoints() {
		auto& registry = *m_Context->Registry;
		for (auto e : registry.view<JointComponent>()) {
			auto& joint = registry.get<JointComponent>(e);
			auto* constraint = static_cast<btTypedConstraint*>(joint.Runtime);
			if (joint.BreakRequested && joint.Created) {
				joint.BreakRequested = false;
				if (!constraint) { joint.Broken = joint.BrokeThisFrame = true; continue; }   // rope
				constraint->setEnabled(false);
			}
			if (!constraint || constraint->isEnabled()) continue;
			// Bullet disables a constraint whose impulse passed the threshold
			constraint->getRigidBodyA().activate();
			constraint->getRigidBodyB().activate();
			DestroyJoint(joint);
			joint.Created = joint.Broken = joint.BrokeThisFrame = true;
		}
	}

	void PhysicsSystem3D::DestroyJoint(JointComponent& joint) {
		if (auto* constraint = static_cast<btTypedConstraint*>(joint.Runtime)) {
			if (PhysicsWorld* world = PhysicsCore::Get().GetWorld()) world->GetDynamicsWorld()->removeConstraint(constraint);
			delete constraint;
		}
		joint.Runtime = nullptr;
		joint.Created = false;
	}

	void PhysicsSystem3D::DestroyJointsOf(entt::entity e) {
		auto& registry = *m_Context->Registry;
		btRigidBody* body = RawBody(registry, e);
		if (!body) return;
		for (auto j : registry.view<JointComponent>()) {
			auto& joint = registry.get<JointComponent>(j);
			auto* constraint = static_cast<btTypedConstraint*>(joint.Runtime);
			if (constraint && (&constraint->getRigidBodyA() == body || &constraint->getRigidBodyB() == body)) DestroyJoint(joint);
		}
	}

	void PhysicsSystem3D::OnJointDestroyed(entt::registry& registry, entt::entity e) {
		if (m_Initialized) DestroyJoint(registry.get<JointComponent>(e));
	}

	// What tells that something moved the entity since the last step. A static or kinematic body goes where its
	// parent takes it, so its place in the world counts; a dynamic one is moved by the physics, whatever its
	// parent does, until somebody changes its own transform
	TransformComponent PhysicsSystem3D::TrackedPose(entt::entity e, const Rigidbody3DComponent& rb3d) const {
		if (rb3d.Type == Rigidbody3DComponent::BodyType::Dynamic) return m_Context->Registry->get<TransformComponent>(e);
		return m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene });
	}

	void PhysicsSystem3D::RememberPose(entt::entity e, Rigidbody3DComponent& rb3d) const {
		const TransformComponent pose = TrackedPose(e, rb3d);
		rb3d.LastSyncedTranslation = pose.Translation;
		rb3d.LastSyncedRotation = pose.Rotation;
	}

	bool PhysicsSystem3D::HasParent(entt::entity e) const {
		const auto* relation = m_Context->Registry->try_get<RelationshipComponent>(e);
		return relation && relation->HasParent();
	}

	static bool Vec3Changed(const glm::vec3& a, const glm::vec3& b, float eps = 1e-5f) {
		return std::abs(a.x - b.x) > eps || std::abs(a.y - b.y) > eps || std::abs(a.z - b.z) > eps;
	}

	void PhysicsSystem3D::PushTransformsToPhysics() {
		if (!m_Context || !m_Context->Registry) return;

		auto view = m_Context->Registry->view<TransformComponent, Rigidbody3DComponent>();
		for (auto e : view) {
			auto& rb3d = view.get<Rigidbody3DComponent>(e);
			if (!rb3d.RuntimeBody) continue;

			const TransformComponent tracked = TrackedPose(e, rb3d);
			const float eps = HasParent(e) ? 1e-4f : 1e-5f;   // (worked out through the parent: less exact)
			if (!Vec3Changed(tracked.Translation, rb3d.LastSyncedTranslation, eps) &&
				!Vec3Changed(tracked.Rotation, rb3d.LastSyncedRotation, eps)) {
				continue;
			}
			const TransformComponent transform = m_Context->OwningScene->GetWorldPose({ e, m_Context->OwningScene });

			// Kinematic: this becomes the target pose (Bullet derives velocity for contacts).
			// Dynamic/static: teleport, velocities are kept so scripted pushes still feel right.
			auto* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
			body->SetTransform(transform.Translation, glm::quat(transform.Rotation));

			rb3d.LastSyncedTranslation = tracked.Translation;
			rb3d.LastSyncedRotation = tracked.Rotation;
		}
	}

	void PhysicsSystem3D::SyncTransformsFromPhysics() {
		if (!m_Context || !m_Context->Registry) return;
		
		auto view = m_Context->Registry->view<TransformComponent, Rigidbody3DComponent>();
		std::vector<entt::entity> entities, children;
		for (auto e : view) (HasParent(e) ? children : entities).push_back(e);
		
		// Parallel sync
		auto counter = JobSystem::Get().ParallelFor(
			0,
			static_cast<uint32_t>(entities.size()),
			[this, &entities, &view](uint32_t index) {
				entt::entity e = entities[index];
				
				if (!m_Context->Registry->valid(e)) return;
				
				auto& transform = view.get<TransformComponent>(e);
				auto& rb3d = view.get<Rigidbody3DComponent>(e);
				
				if (!rb3d.RuntimeBody) return;
				// Static bodies never move: don't rewrite their euler angles every frame
				if (rb3d.Type == Rigidbody3DComponent::BodyType::Static) return;

				RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);

				glm::vec3 position = body->GetPosition();
				glm::quat rotation = body->GetRotation();

				transform.Translation = position;
				transform.Rotation = glm::eulerAngles(rotation);
				rb3d.LastSyncedTranslation = transform.Translation;
				rb3d.LastSyncedRotation = transform.Rotation;
			},
			32,  // Grain size
			JobPriority::High
		);
		
		JobSystem::Get().Wait(counter);
		SyncChildrenFromPhysics(children);
	}

	// Their transform is relative to a parent that may be a body too: after it, parents first
	void PhysicsSystem3D::SyncChildrenFromPhysics(const std::vector<entt::entity>& children) {
		if (children.empty()) return;
		Scene& scene = *m_Context->OwningScene;
		std::vector<std::pair<int, entt::entity>> ordered;
		for (entt::entity e : children) {
			int depth = 0;
			for (Entity parent = scene.GetParent({ e, &scene }); parent; parent = scene.GetParent(parent)) depth++;
			ordered.emplace_back(depth, e);
		}
		std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

		for (const auto& [depth, e] : ordered) {
			auto& rb3d = m_Context->Registry->get<Rigidbody3DComponent>(e);
			if (!rb3d.RuntimeBody || rb3d.Type == Rigidbody3DComponent::BodyType::Static) continue;
			auto* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
			// A kinematic body is where its entity put it: nothing to bring back (unless it has a velocity of its own)
			if (rb3d.Type == Rigidbody3DComponent::BodyType::Kinematic && !Vec3Changed(body->GetPosition(), rb3d.LastSyncedTranslation, 1e-4f)
				&& std::abs(glm::dot(body->GetRotation(), glm::quat(rb3d.LastSyncedRotation))) > 1.0f - 1e-6f) continue;
			scene.SetWorldPose({ e, &scene }, body->GetPosition(), body->GetRotation());
			RememberPose(e, rb3d);
		}
	}

	void PhysicsSystem3D::ClampVelocities() {
		if (!m_Context || !m_Context->Registry) return;
		
		auto view = m_Context->Registry->view<Rigidbody3DComponent>();
		for (auto e : view) {
			auto& rb3d = view.get<Rigidbody3DComponent>(e);
			
			if (!rb3d.RuntimeBody || rb3d.Mass <= 10.0f) continue;
			
			RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
			
			glm::vec3 velocity = body->GetLinearVelocity();
			float speed = glm::length(velocity);
			
			// Max speed based on mass
			float maxSpeed = m_Settings.MaxVelocity / std::sqrt(rb3d.Mass / 10.0f);
			
			if (speed > maxSpeed) {
				glm::vec3 clampedVelocity = glm::normalize(velocity) * maxSpeed;
				body->SetLinearVelocity(clampedVelocity);
			}
		}
	}

	void PhysicsSystem3D::CleanupRuntimeBodies() {
		if (!m_Context || !m_Context->Registry) return;
		if (m_Initialized)
			for (auto e : m_Context->Registry->view<JointComponent>()) DestroyJoint(m_Context->Registry->get<JointComponent>(e));
		
		auto view = m_Context->Registry->view<Rigidbody3DComponent>();
		for (auto e : view) {
			auto& rb3d = view.get<Rigidbody3DComponent>(e);
			rb3d.Replaced = false;
			
			if (rb3d.RuntimeBody) {
				RigidBodyComponent* body = static_cast<RigidBodyComponent*>(rb3d.RuntimeBody);
				body->Destroy(PhysicsCore::Get().GetWorld());
				delete body;
				rb3d.RuntimeBody = nullptr;
			}
			
			if (rb3d.RuntimeCollider) {
				delete static_cast<ColliderComponent*>(rb3d.RuntimeCollider);
				rb3d.RuntimeCollider = nullptr;
			}
		}
	}

} // namespace Lunex
