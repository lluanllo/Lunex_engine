#include "stpch.h"
#include "NavigationSystem.h"

#include "AI/Steering.h"
#include "Core/JobSystem/JobSystem.h"
#include "Log/Log.h"
#include "Navigation/NavGeometry.h"
#include "Physics/Components/RigidBodyComponent.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <DetourCommon.h>
#include <DetourCrowd.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshQuery.h>

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <filesystem>

namespace Lunex {

	using namespace Navigation;

	struct NavigationSystem::Agent {
		int Index = -1;
		AgentState State = AgentState::Idle;
		glm::vec3 Target{ 0.0f };
		bool HasTarget = false;
		float BaseOffset = 0.0f;           // from the mesh to the entity
		bool OnLink = false;
		glm::vec3 LinkFrom{ 0.0f }, LinkTo{ 0.0f }, LastNav{ 0.0f };
		float LinkJump = 0.0f;
		float Speed = -1.0f, Acceleration = 0.0f, Radius = 0.0f, Height = 0.0f, Separation = 0.0f;
		bool Avoid = true;
		int Quality = 0;
		bool WasDriving = false;           // it moved the entity last frame
		float Override = 0.0f;             // speed asked for by a route; 0: none
	};

	struct NavigationSystem::Obstacle {
		NavBox Carved, Seen;
		bool HasHole = false;
		float Still = 0.0f;
	};

	namespace {
		constexpr float kExtents[3] = { 2.0f, 4.0f, 2.0f };
		constexpr float kOffMesh = 3.0f;      // farther than Register looks for the mesh (2)

		bool SameBox(const NavBox& a, const NavBox& b) {
			return glm::length(a.Center - b.Center) < 0.01f && glm::length(a.Half - b.Half) < 0.01f
				&& glm::length(a.Rotation[0] - b.Rotation[0]) < 0.01f && glm::length(a.Rotation[2] - b.Rotation[2]) < 0.01f;
		}

		glm::vec3 Flat(const glm::vec3& v) { return { v.x, 0.0f, v.z }; }

		CharacterController3DComponent* Character(Entity e) { return e.HasComponent<CharacterController3DComponent>() ? &e.GetComponent<CharacterController3DComponent>() : nullptr; }

		RigidBodyComponent* DynamicBody(Entity e) {
			if (!e.HasComponent<Rigidbody3DComponent>()) return nullptr;
			auto& rb = e.GetComponent<Rigidbody3DComponent>();
			return rb.Type == Rigidbody3DComponent::BodyType::Dynamic ? static_cast<RigidBodyComponent*>(rb.RuntimeBody) : nullptr;
		}

	}

	NavigationSystem::NavigationSystem() = default;

	NavigationSystem::~NavigationSystem() { dtFreeCrowd(m_Crowd); }

	NavigationSystem* NavigationSystem::Of(Scene& scene) { return scene.GetSystem<NavigationSystem>(); }

	std::string NavigationSystem::BakedPath() const {
		Scene& scene = *m_Context->OwningScene;
		for (auto id : scene.GetAllEntitiesWith<NavMeshVolumeComponent>()) {
			const std::string& baked = Entity{ id, &scene }.GetComponent<NavMeshVolumeComponent>().Baked;
			return baked.empty() ? std::string() : Project::ResolveAssetPath(baked).string();
		}
		return {};
	}

	struct NavigationSystem::Making {
		std::unique_ptr<NavMesh> Mesh = std::make_unique<NavMesh>();
		BuildStats Stats;
		Ref<JobCounter> Pending;
	};

	void NavigationSystem::TakeMade(bool wait) {
		if (!m_Making) return;
		if (wait) JobSystem::Get().Wait(m_Making->Pending);
		else if (!JobSystem::Get().Poll(m_Making->Pending)) return;
		const auto made = std::move(m_Making);
		if (!made->Mesh->IsValid()) { LNX_LOG_WARN("Navigation: the mesh could not be made: {0}", made->Stats.Error); return; }
		m_Mesh = std::move(made->Mesh);
		LNX_LOG_INFO("Navigation: mesh made in the background ({0} tiles, {1} polygons, {2:.0f} ms)", made->Stats.Tiles, made->Stats.Polygons, made->Stats.Milliseconds);
	}

	PreloadStep NavigationSystem::OnPreload() {
		Scene& scene = *m_Context->OwningScene;
		NavSettings settings;
		if (!m_Mesh && !m_Tried) {
			if (!GatherSettings(scene, settings)) return PreloadStep::Done;
			if (GetNavMesh()) return PreloadStep::More;   // it was baked
			m_Tried = true;
			m_MadeFor = InputSignature(scene);
			m_Making = std::make_shared<Making>();
			m_Making->Pending = JobSystem::Get().CreateCounter(1);
			JobSystem::Get().ScheduleIO([making = m_Making, settings, input = GatherInputLater(scene)] { making->Mesh->Build(input(), settings, &making->Stats); }, m_Making->Pending);
			return PreloadStep::More;
		}
		TakeMade(false);
		if (m_Making) return PreloadStep::Waiting;
		if (!m_Mesh) return PreloadStep::Done;
		if (!m_Carved) {
			UpdateObstacles(0.0f);
			m_Carved = true;
			return PreloadStep::More;
		}
		m_Mesh->Update();
		return m_Mesh->IsRebuilding() ? PreloadStep::Waiting : PreloadStep::Done;
	}

	NavMesh* NavigationSystem::GetNavMesh() {
		TakeMade(true);
		if (m_Running && m_MadeFor) {
			// Made ahead from the file: a loaded game or the Start of a script may have changed the ground since
			const bool same = *m_MadeFor == InputSignature(*m_Context->OwningScene);
			m_MadeFor.reset();
			if (!same) { ForgetMesh(); m_Obstacles.clear(); }
		}
		if (m_Mesh && m_Mesh->IsValid()) return m_Mesh.get();
		if (m_Tried || !m_Context) return nullptr;
		m_Tried = true;
		NavSettings settings;
		if (!GatherSettings(*m_Context->OwningScene, settings)) return nullptr;
		const std::string path = BakedPath();
		std::error_code ec;
		if (!path.empty() && std::filesystem::exists(path, ec)) {
			auto mesh = std::make_unique<NavMesh>();
			if (mesh->Load(path)) {
				m_Mesh = std::move(mesh);
				return m_Mesh.get();
			}
			LNX_LOG_WARN("Navigation: cannot read {0}; it is made again", path);
		}
		// In the editor it waits for Bake; the game makes it
		if (!m_Running) return nullptr;
		const BuildStats stats = Build();
		if (!stats.Error.empty()) return nullptr;
		LNX_LOG_INFO("Navigation: mesh made when the game started ({0} tiles, {1} polygons, {2:.0f} ms). Bake it in the editor to start faster",
			stats.Tiles, stats.Polygons, stats.Milliseconds);
		return m_Mesh.get();
	}

	BuildStats NavigationSystem::Build(const std::string& savePath) {
		BuildStats stats;
		Scene& scene = *m_Context->OwningScene;
		NavSettings settings;
		if (!GatherSettings(scene, settings)) { stats.Error = "there is no Nav Mesh Volume"; return stats; }
		auto mesh = std::make_unique<NavMesh>();
		if (!mesh->Build(GatherInput(scene), settings, &stats)) {
			LNX_LOG_WARN("Navigation: the mesh could not be made: {0}", stats.Error);
			return stats;
		}
		if (!savePath.empty()) {
			std::error_code ec;
			std::filesystem::create_directories(std::filesystem::path(savePath).parent_path(), ec);
			if (!mesh->Save(savePath)) stats.Error = "cannot write " + savePath;
		}
		dtFreeCrowd(m_Crowd);
		m_Crowd = nullptr;
		m_Agents.clear();
		m_Mesh = std::move(mesh);
		m_Tried = true;
		return stats;
	}

	void NavigationSystem::ForgetMesh() {
		dtFreeCrowd(m_Crowd);
		m_Crowd = nullptr;
		m_Agents.clear();
		m_Mesh.reset();
		m_Tried = false;
	}

	// (the mesh is made when the first one asks for it, or after the scripts have started)
	void NavigationSystem::OnRuntimePrepare(SceneMode mode) { m_Running = mode == SceneMode::Play; }

	void NavigationSystem::OnRuntimeStart(SceneMode mode) {
		m_Running = mode == SceneMode::Play;
		m_FirstUpdate = true;
		if (m_Running) Prepare();
	}

	void NavigationSystem::OnRuntimeStop() {
		m_Running = false;
		dtFreeCrowd(m_Crowd);
		m_Crowd = nullptr;
		m_Agents.clear();
		m_Obstacles.clear();
		m_Carved = false;
	}

	bool NavigationSystem::Prepare() {
		NavMesh* mesh = GetNavMesh();
		if (!mesh) return false;
		if (m_Crowd) return true;
		m_Crowd = dtAllocCrowd();
		if (!m_Crowd || !m_Crowd->init(256, 4.0f, mesh->GetMesh())) {
			dtFreeCrowd(m_Crowd);
			m_Crowd = nullptr;
			return false;
		}
		*m_Crowd->getEditableFilter(0) = mesh->GetFilter();
		// The four qualities of avoidance (the ones of the Recast demo)
		static constexpr unsigned char kDivs[4] = { 5, 5, 7, 7 }, kRings[4] = { 2, 2, 2, 3 }, kDepth[4] = { 1, 2, 3, 3 };
		for (int i = 0; i < 4; i++) {
			dtObstacleAvoidanceParams params = *m_Crowd->getObstacleAvoidanceParams(i);
			params.velBias = 0.5f;
			params.adaptiveDivs = kDivs[i];
			params.adaptiveRings = kRings[i];
			params.adaptiveDepth = kDepth[i];
			m_Crowd->setObstacleAvoidanceParams(i, &params);
		}
		return true;
	}

	void NavigationSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (mode != SceneMode::Play || !m_Running) return;
		const float dt = static_cast<float>(ts);
		if (!Prepare() || dt <= 0.0f) return;
		UpdateObstacles(dt);
		// The game starts with its doors closed; the holes that change later take a moment
		if (m_FirstUpdate) m_Mesh->FinishRebuild();
		else m_Mesh->Update();
		m_FirstUpdate = false;
		SyncAgents();
		m_Crowd->update(dt, nullptr);
		ApplyAgents(dt);
	}

	// ============================================================================
	// OBSTACLES
	// ============================================================================

	std::vector<NavBox> NavigationSystem::GetHoles() const {
		std::vector<NavBox> holes;
		for (const auto& [id, o] : m_Obstacles) if (o->HasHole) holes.push_back(o->Carved);
		return holes;
	}

	void NavigationSystem::UpdateObstacles(float dt) {
		Scene& scene = *m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		glm::vec3 dirtyMin(1e30f), dirtyMax(-1e30f);
		bool dirty = false;
		auto grow = [&](const NavBox& box) { glm::vec3 a, b; box.Bounds(a, b); dirtyMin = glm::min(dirtyMin, a); dirtyMax = glm::max(dirtyMax, b); dirty = true; };

		for (auto it = m_Obstacles.begin(); it != m_Obstacles.end();) {
			if (!registry.valid(it->first) || !registry.all_of<NavObstacleComponent>(it->first)) {
				if (it->second->HasHole) grow(it->second->Carved);
				it = m_Obstacles.erase(it);
			}
			else ++it;
		}
		for (auto id : registry.view<NavObstacleComponent>()) {
			Entity e{ id, &scene };
			const auto& c = e.GetComponent<NavObstacleComponent>();
			auto& slot = m_Obstacles[id];
			if (!slot) slot = std::make_unique<Obstacle>();
			Obstacle& o = *slot;
			if (!c.Enabled) {
				if (o.HasHole) { grow(o.Carved); o.HasHole = false; }
				continue;
			}
			const NavBox box = ObstacleBox(scene, e);
			if (SameBox(box, o.Seen)) o.Still += dt;
			else { o.Seen = box; o.Still = 0.0f; }
			if (!o.HasHole || (!SameBox(box, o.Carved) && (o.Still >= c.StillTime || m_FirstUpdate))) {
				if (o.HasHole) grow(o.Carved);
				grow(box);
				o.Carved = box;
				o.HasHole = true;
			}
		}
		if (!dirty) return;
		if (!m_Mesh->HasInput()) m_Mesh->SetInput(GatherInputLater(scene));
		const float margin = m_Mesh->GetSettings().AgentRadius * 1.5f + m_Mesh->GetSettings().CellSize;
		m_Mesh->RebuildTiles(dirtyMin - glm::vec3(margin), dirtyMax + glm::vec3(margin), GetHoles());
	}

	// ============================================================================
	// AGENTS
	// ============================================================================

	NavigationSystem::Agent* NavigationSystem::Register(Entity entity) {
		auto& slot = m_Agents[entity];
		if (!slot) slot = std::make_unique<Agent>();
		Agent& a = *slot;
		if (a.Index >= 0 || !m_Crowd) return &a;
		Scene& scene = *m_Context->OwningScene;
		const glm::vec3 at = AI::Steering::PositionOf(scene, entity);
		glm::vec3 onMesh;
		if (!m_Mesh->ClosestPoint(at, 2.0f, onMesh)) return &a;   // tried again next frame
		a.BaseOffset = at.y - onMesh.y;
		a.LastNav = onMesh;
		a.Speed = -1.0f;
		dtCrowdAgentParams params{};
		params.radius = 0.4f; params.height = 1.8f; params.maxSpeed = 1.0f; params.maxAcceleration = 1.0f;
		params.collisionQueryRange = 4.0f; params.pathOptimizationRange = 10.0f;
		a.Index = m_Crowd->addAgent(glm::value_ptr(onMesh), &params);
		if (a.Index >= 0) Configure(a, entity);
		return &a;
	}

	void NavigationSystem::Unregister(entt::entity entity) {
		auto it = m_Agents.find(entity);
		if (it == m_Agents.end()) return;
		if (m_Crowd && it->second->Index >= 0) m_Crowd->removeAgent(it->second->Index);
		m_Agents.erase(it);
	}

	void NavigationSystem::Configure(Agent& a, Entity entity) {
		const auto& c = entity.GetComponent<NavAgentComponent>();
		const NavSettings& mesh = m_Mesh->GetSettings();
		const float speed = a.Override > 0.0f ? a.Override : c.Speed > 0.0f ? c.Speed : AI::Steering::OwnSpeed(entity);
		const float radius = c.Radius > 0.0f ? c.Radius : mesh.AgentRadius, height = c.Height > 0.0f ? c.Height : mesh.AgentHeight;
		const int quality = std::clamp(c.AvoidanceQuality, 0, 3);
		if (a.Speed == speed && a.Acceleration == c.Acceleration && a.Radius == radius && a.Height == height && a.Separation == c.Separation
			&& a.Avoid == c.AvoidOthers && a.Quality == quality) return;
		a.Speed = speed; a.Acceleration = c.Acceleration; a.Radius = radius; a.Height = height; a.Separation = c.Separation;
		a.Avoid = c.AvoidOthers; a.Quality = quality;
		dtCrowdAgentParams params{};
		params.radius = std::max(radius, 0.05f);
		params.height = std::max(height, 0.1f);
		params.maxSpeed = std::max(speed, 0.0f);
		params.maxAcceleration = std::max(c.Acceleration, 0.1f);
		params.collisionQueryRange = params.radius * 12.0f;
		params.pathOptimizationRange = params.radius * 30.0f;
		params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO
			| (c.AvoidOthers ? DT_CROWD_OBSTACLE_AVOIDANCE : 0) | (c.AvoidOthers && c.Separation > 0.0f ? DT_CROWD_SEPARATION : 0);
		params.obstacleAvoidanceType = static_cast<unsigned char>(quality);
		params.separationWeight = std::max(c.Separation, 0.0f);
		params.queryFilterType = 0;
		m_Crowd->updateAgentParameters(a.Index, &params);
	}

	void NavigationSystem::SyncAgents() {
		Scene& scene = *m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		std::vector<entt::entity> gone;
		for (const auto& [id, a] : m_Agents)
			if (!registry.valid(id) || !registry.all_of<NavAgentComponent>(id)) gone.push_back(id);
		for (entt::entity id : gone) Unregister(id);

		for (auto id : registry.view<NavAgentComponent>()) {
			Entity e{ id, &scene };
			if (!e.GetComponent<NavAgentComponent>().Enabled) { Unregister(id); continue; }
			Agent* a = Register(e);
			if (!a || a->Index < 0) continue;
			Configure(*a, e);
			dtCrowdAgent* ag = m_Crowd->getEditableAgent(a->Index);
			if (!ag || !ag->active || ag->state != DT_CROWDAGENT_STATE_WALKING) continue;
			// Where the entity really is, when something else moves it: physics, or a script while it has nothing to do
			const bool physical = Character(e) || DynamicBody(e);
			if (!physical && a->HasTarget) continue;
			const glm::vec3 at = AI::Steering::PositionOf(scene, e) - glm::vec3(0.0f, a->BaseOffset, 0.0f);
			if (glm::length(at - glm::vec3(ag->npos[0], ag->npos[1], ag->npos[2])) < 1e-4f) continue;
			ag->corridor.movePosition(glm::value_ptr(at), m_Mesh->GetQuery(), &m_Mesh->GetFilter());
			dtVcopy(ag->npos, ag->corridor.getPos());
			// Taken away from the mesh (kept under the map, on a roof): the others must not find it where it was.
			// It comes back when it is near the mesh again (Register)
			const glm::vec3 off = at - glm::vec3(ag->npos[0], ag->npos[1], ag->npos[2]);
			if (!a->HasTarget && glm::length(off) > kOffMesh) {
				m_Crowd->removeAgent(a->Index);
				a->Index = -1;
			}
		}
	}

	void NavigationSystem::ApplyAgents(float dt) {
		Scene& scene = *m_Context->OwningScene;
		for (auto& [id, slot] : m_Agents) {
			Agent& a = *slot;
			if (a.Index < 0) continue;
			const dtCrowdAgent* ag = m_Crowd->getAgent(a.Index);
			if (!ag || !ag->active) continue;
			Entity e{ id, &scene };
			const auto& c = e.GetComponent<NavAgentComponent>();
			const glm::vec3 nav(ag->npos[0], ag->npos[1], ag->npos[2]);
			const glm::vec3 velocity(ag->vel[0], ag->vel[1], ag->vel[2]);

			// Where it goes
			if (a.HasTarget) {
				const float stop = std::max(c.StopDistance, 0.05f);
				const float left = glm::length(Flat(a.Target - nav));
				bool atEnd = false;
				if (ag->targetState == DT_CROWDAGENT_TARGET_VALID && ag->state == DT_CROWDAGENT_STATE_WALKING) {
					const int n = ag->ncorners;
					// (no corners just after a link: they come in the next update)
					atEnd = (n == 0 && !a.OnLink) || (n == 1 && (ag->cornerFlags[0] & DT_STRAIGHTPATH_END)
						&& glm::length(Flat(glm::vec3(ag->cornerVerts[0], ag->cornerVerts[1], ag->cornerVerts[2]) - nav)) <= stop);
				}
				if (ag->targetState == DT_CROWDAGENT_TARGET_FAILED) a.State = AgentState::Failed;
				else if (left <= stop) a.State = AgentState::Arrived;
				else if (atEnd) a.State = AgentState::Failed;   // as close as it can get
				if (a.State != AgentState::Moving) { a.HasTarget = false; m_Crowd->resetMoveTarget(a.Index); }
			}

			// Crossing a link: along an arc
			const bool onLink = ag->state == DT_CROWDAGENT_STATE_OFFMESH;
			float lift = 0.0f;
			if (onLink && !a.OnLink) {
				a.OnLink = true;
				a.LinkFrom = a.LastNav;
				a.LinkTo = nav;
				a.LinkJump = 0.0f;
				float best = 1e30f;
				for (auto linkId : scene.GetAllEntitiesWith<NavLinkComponent>()) {
					Entity l{ linkId, &scene };
					const auto& link = l.GetComponent<NavLinkComponent>();
					const glm::mat4 world = scene.GetWorldTransform(l);
					const glm::vec3 s = glm::vec3(world * glm::vec4(link.Start, 1.0f)), t = glm::vec3(world * glm::vec4(link.End, 1.0f));
					const float ds = glm::length(s - a.LinkFrom), de = glm::length(t - a.LinkFrom);
					if (std::min(ds, de) < best) { best = std::min(ds, de); a.LinkTo = ds <= de ? t : s; a.LinkJump = link.JumpHeight; }
				}
			}
			else if (!onLink) a.OnLink = false;
			if (a.OnLink) {
				const float whole = glm::length(Flat(a.LinkTo - a.LinkFrom));
				const float t = whole > 1e-4f ? std::clamp(glm::length(Flat(nav - a.LinkFrom)) / whole, 0.0f, 1.0f) : 1.0f;
				lift = 4.0f * a.LinkJump * t * (1.0f - t);
			}

			// The entity follows
			CharacterController3DComponent* character = Character(e);
			RigidBodyComponent* body = DynamicBody(e);
			const glm::vec3 flatVelocity = Flat(velocity);
			const bool driving = a.HasTarget || onLink || glm::length(flatVelocity) > 0.05f;
			if (driving || a.WasDriving) {
				if (onLink || (!character && !body)) {
					if (driving) scene.SetWorldPosition(e, nav + glm::vec3(0.0f, a.BaseOffset + lift, 0.0f));
					if (character) character->MoveInput = glm::vec3(0.0f);
				}
				else if (character) character->MoveInput = driving ? flatVelocity : glm::vec3(0.0f);
				else if (body) {
					body->Activate();
					const glm::vec3 v = driving ? flatVelocity : glm::vec3(0.0f);
					body->SetLinearVelocity({ v.x, body->GetLinearVelocity().y, v.z });
				}
				if (c.FaceMovement && glm::length(flatVelocity) > 0.2f)
					AI::Steering::TurnTo(scene, e, AI::Steering::PositionOf(scene, e) + flatVelocity, c.TurnSpeed, dt);
				if (!c.AnimatorSpeed.empty() && e.HasComponent<AnimatorComponent>())
					e.GetComponent<AnimatorComponent>().SetParameter(c.AnimatorSpeed, driving ? glm::length(flatVelocity) : 0.0f);
			}
			a.WasDriving = driving;
			a.LastNav = nav;
		}
	}

	bool NavigationSystem::MoveAgent(Entity entity, const glm::vec3& target) {
		if (!m_Running || !entity || !entity.HasComponent<NavAgentComponent>() || !entity.GetComponent<NavAgentComponent>().Enabled || !Prepare()) return false;
		Agent* a = Register(entity);
		if (!a || a->Index < 0) return false;
		dtPolyRef ref = 0;
		float p[3];
		m_Mesh->GetQuery()->findNearestPoly(glm::value_ptr(target), kExtents, &m_Mesh->GetFilter(), &ref, p);
		a->Target = target;
		if (!ref || !m_Crowd->requestMoveTarget(a->Index, ref, p)) {
			a->State = AgentState::Failed;
			a->HasTarget = false;
			return false;
		}
		a->HasTarget = true;
		a->State = AgentState::Moving;
		return true;
	}

	void NavigationSystem::StopAgent(Entity entity) {
		auto it = m_Agents.find(entity);
		if (it == m_Agents.end()) return;
		Agent& a = *it->second;
		if (a.Index >= 0 && m_Crowd) {
			m_Crowd->resetMoveTarget(a.Index);
			// It stops where it is, without slowing down
			if (dtCrowdAgent* ag = m_Crowd->getEditableAgent(a.Index)) { dtVset(ag->vel, 0, 0, 0); dtVset(ag->dvel, 0, 0, 0); dtVset(ag->nvel, 0, 0, 0); }
		}
		if (a.HasTarget) a.State = AgentState::Idle;
		a.HasTarget = false;
	}

	void NavigationSystem::SetSpeedOverride(Entity entity, float speed) {
		auto it = m_Agents.find(entity);
		if (it != m_Agents.end()) it->second->Override = std::max(speed, 0.0f);
	}

	void NavigationSystem::WarpAgent(Entity entity, const glm::vec3& position) {
		if (!m_Running || !entity) return;
		Scene& scene = *m_Context->OwningScene;
		Unregister(entity);
		scene.SetWorldPosition(entity, position);
		if (entity.HasComponent<NavAgentComponent>() && entity.GetComponent<NavAgentComponent>().Enabled && Prepare()) Register(entity);
	}

	bool NavigationSystem::IsAgentOnMesh(Entity entity) {
		glm::vec3 closest;
		return entity && GetNavMesh() && m_Mesh->ClosestPoint(AI::Steering::PositionOf(*m_Context->OwningScene, entity), 2.0f, closest);
	}

	bool NavigationSystem::GetAgent(Entity entity, AgentInfo& info) {
		info = {};
		auto it = m_Agents.find(entity);
		if (it == m_Agents.end() || !m_Crowd) return false;
		const Agent& a = *it->second;
		info.State = a.OnLink ? AgentState::OffMesh : a.State;
		info.Target = a.Target;
		if (a.Index < 0) return true;
		const dtCrowdAgent* ag = m_Crowd->getAgent(a.Index);
		if (!ag || !ag->active) return true;
		info.Velocity = { ag->vel[0], ag->vel[1], ag->vel[2] };
		glm::vec3 from(ag->npos[0], ag->npos[1], ag->npos[2]);
		for (int i = 0; i < ag->ncorners; i++) {
			const glm::vec3 corner(ag->cornerVerts[i * 3], ag->cornerVerts[i * 3 + 1], ag->cornerVerts[i * 3 + 2]);
			info.Corners.push_back(corner);
			info.Remaining += glm::length(corner - from);
			from = corner;
		}
		// (beyond the corners it knows: straight to the target)
		if (a.HasTarget) info.Remaining += glm::length(a.Target - from) * (ag->ncorners > 0 && (ag->cornerFlags[ag->ncorners - 1] & DT_STRAIGHTPATH_END) ? 0.0f : 1.0f);
		return true;
	}

	void NavigationSystem::GetDebugAgents(std::vector<DebugAgent>& out) {
		out.clear();
		if (!m_Crowd) return;
		for (const auto& [id, a] : m_Agents) {
			if (a->Index < 0) continue;
			const dtCrowdAgent* ag = m_Crowd->getAgent(a->Index);
			if (!ag || !ag->active) continue;
			DebugAgent d;
			d.Position = { ag->npos[0], ag->npos[1], ag->npos[2] };
			d.Target = a->Target;
			d.Radius = ag->params.radius;
			d.Moving = a->HasTarget;
			for (int i = 0; i < ag->ncorners; i++) d.Corners.emplace_back(ag->cornerVerts[i * 3], ag->cornerVerts[i * 3 + 1], ag->cornerVerts[i * 3 + 2]);
			out.push_back(std::move(d));
		}
	}

}
