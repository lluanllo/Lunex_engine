#include "stpch.h"
#include "HairSystem.h"

#include "Animation/Skin/VertexGroups.h"
#include "Core/JobSystem/JobSystem.h"
#include "Physics/BodyOwner.h"
#include "Physics/Physics.h"
#include "Nature/Chance.h"
#include "Nature/Grown.h"
#include "Nature/NatureAsset.h"
#include "Nature/NatureGeometry.h"
#include "Project/Project.h"
#include "Scene/Components/HairAsset.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/DrawnMesh.h"
#include "Scene/Scene.h"
#include "Scene/Systems/Cloth/ClothColliders.h"
#include "Scene/Systems/ClothSystem.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace Lunex {

	namespace {
		// One growth, on a worker
		struct Growing {
			Nature::HairStyle Style;
			Nature::HairPhysics Physics;
			Nature::HairSkin Skin;
			Nature::Recipe Of;
			Nature::HairGrowth Result;
			std::atomic<bool> Done{ false }, Stop{ false };

			static std::shared_ptr<Growing> Start(std::shared_ptr<Growing> job) {
				// (it holds itself alive until it ends)
				if (JobSystem::IsInitialized()) JobSystem::Get().Schedule([job] { job->Run(); }, nullptr, nullptr, JobPriority::Normal);
				else job->Run();
				return job;
			}
			void Run() {
				if (!Stop) Result = Nature::GrowHair(Style, Skin, Of, [this] { return Stop.load(std::memory_order_relaxed); }, Physics);
				Done.store(true, std::memory_order_release);
				Done.notify_all();
			}
			void Wait() const { Done.wait(false, std::memory_order_acquire); }
		};

		const Ref<Model>& Nothing() {
			static const Ref<Model> model = CreateRef<Model>();
			return model;
		}

		Nature::HairSkin MakeSkin(const Model& model, const Nature::HairStyle& style, const SkinWeightsComponent* groups, bool bones, const Nature::HairPhysics* physics = nullptr) {
			Nature::HairSkin skin;
			const auto meshes = Anim::GroupMeshes(model);
			const auto counts = Anim::VertexCounts(meshes);
			const bool fits = groups && Anim::Fits(groups->Weights, counts);
			const auto layer = [&](const std::string& name, bool invert, std::vector<float>& out) {
				if (name.empty() || !fits) return;
				for (const auto& values : Anim::GroupValues(groups->Weights, counts, name, invert)) out.insert(out.end(), values.begin(), values.end());
			};
			layer(style.DensityGroup, style.DensityInvert, skin.Density);
			layer(style.LengthGroup, style.LengthInvert, skin.Length);
			if (physics && physics->On) layer(physics->HoldGroup, physics->HoldInvert, skin.Hold);
			for (size_t m = 0; m < meshes.size(); m++) {
				const uint32_t first = static_cast<uint32_t>(skin.Positions.size());
				skin.Positions.insert(skin.Positions.end(), meshes[m].Positions.begin(), meshes[m].Positions.end());
				skin.Normals.insert(skin.Normals.end(), meshes[m].Normals.begin(), meshes[m].Normals.end());
				if (meshes[m].Indices) for (const uint32_t i : *meshes[m].Indices) skin.Indices.push_back(first + i);
				if (!bones) continue;
				const Mesh& mesh = *model.GetMeshes()[m];
				for (size_t v = 0; v < meshes[m].Positions.size(); v++) {
					const bool has = v < mesh.GetBoneIDs().size() && v < mesh.GetBoneWeights().size(), more = v < mesh.GetBoneIDs2().size() && v < mesh.GetBoneWeights2().size();
					skin.Bones.push_back({ has ? mesh.GetBoneIDs()[v] : glm::ivec4(0), more ? mesh.GetBoneIDs2()[v] : glm::ivec4(0) });
					skin.Weights.push_back({ has ? mesh.GetBoneWeights()[v] : glm::vec4(0.0f), more ? mesh.GetBoneWeights2()[v] : glm::vec4(0.0f) });
				}
			}
			return skin;
		}

		float MeterOf(const glm::mat4& at) {
			const float size = (glm::length(glm::vec3(at[0])) + glm::length(glm::vec3(at[1])) + glm::length(glm::vec3(at[2]))) / 3.0f;
			return size > 1e-6f ? 1.0f / size : 1.0f;
		}

		glm::vec3 FromBt(const btVector3& v) { return { v.x(), v.y(), v.z() }; }
		btVector3 ToBt(const glm::vec3& v) { return btVector3(v.x, v.y, v.z); }

		struct Around : public btBroadphaseAabbCallback {
			std::vector<btCollisionObject*> Objects;
			bool process(const btBroadphaseProxy* proxy) override {
				auto* object = static_cast<btCollisionObject*>(proxy->m_clientObject);
				if (object && object->hasContactResponse() && !BodyOwner::IsLooseFirm(object) && !BodyOwner::IsSoft(object)) Objects.push_back(object);
				return true;
			}
		};
	}

	struct HairRuntime {
		// What it was grown from, or is growing
		Nature::HairStyle Style;
		std::string Material;
		const Model* Skin = nullptr;
		uint64_t Version = 0, Groups = 0, File = 0;
		uint64_t Seen = 0;                     // the version of the mesh in the last frame
		std::shared_ptr<Growing> Job;
		std::shared_ptr<MeshPieces> Posed;     // on a skinned mesh
		float Meter = 1.0f;
		int Palette = 1;                       // matrices of the skin, before those of its strands
		bool Boned = false, Started = false;
		Nature::HairPhysics Physics;           // what of it makes it grow again
		std::unique_ptr<Nature::HairChains> Chains;
		std::vector<glm::mat4> Roots;
		// What was last taken from its .luhair
		struct { uint64_t Asset = 0, Version = 0; const Model* Skin = nullptr; float Meter = 1.0f; Nature::HairPlacement Placed; } Taken;

		~HairRuntime() { if (Job) Job->Stop = true; }
	};

	void HairSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		m_First = true;
		if (m_Context->Registry) m_Context->Registry->on_destroy<HairComponent>().connect<&HairSystem::OnRemoved>(this);
	}

	void HairSystem::OnDetach() {
		if (m_Context && m_Context->Registry) m_Context->Registry->on_destroy<HairComponent>().disconnect<&HairSystem::OnRemoved>(this);
		m_Context = nullptr;
	}

	// The component went away: the mesh is its own again
	void HairSystem::OnRemoved(entt::registry& registry, entt::entity e) {
		auto* mesh = registry.try_get<MeshComponent>(e);
		if (!mesh || !mesh->Generated) return;
		mesh->Generated = false;
		mesh->Wind = nullptr;
		mesh->Pieces.reset();
		mesh->GeneratedMaterials.clear();
		if (mesh->Type != ModelType::FromFile) mesh->CreatePrimitive(mesh->Type);
	}

	PreloadStep HairSystem::OnPreload() { return Show(false) ? PreloadStep::Waiting : PreloadStep::Done; }

	void HairSystem::OnRuntimePrepare(SceneMode) { Show(true); }

	void HairSystem::OnUpdate(Timestep ts, SceneMode mode) {
		m_Runs = mode != SceneMode::Edit;
		m_Step = mode == SceneMode::Paused ? 0.0f : std::min(static_cast<float>(ts), 1.0f / 15.0f);
		m_Time = std::fmod(m_Time + m_Step, 3600.0f);
		if (m_First) Show(false);
		Show(m_First);
		m_First = false;
	}

	Ref<Model> HairSystem::SkinOf(Entity host) {
		if (!host || !host.HasComponent<MeshComponent>()) return nullptr;
		const auto& mesh = host.GetComponent<MeshComponent>();
		if (host.HasComponent<GeometryNodesComponent>()) {
			const auto& state = host.GetComponent<GeometryNodesComponent>().State;
			if (state.Result && mesh.MeshModel == state.Result) return state.Source;
		}
		if (host.HasComponent<ClothComponent>()) {
			const auto& runtime = host.GetComponent<ClothComponent>().Runtime;
			if (runtime && mesh.MeshModel == runtime->Render) return runtime->Source;
		}
		return mesh.MeshModel;
	}

	bool HairSystem::SkinFor(Entity entity, Nature::HairSkin& skin) {
		if (!entity || !entity.HasComponent<HairComponent>()) return false;
		Entity host = entity.GetScene()->GetParent(entity);
		const Ref<Model> model = SkinOf(host);
		if (!model) return false;
		skin = MakeSkin(*model, entity.GetComponent<HairComponent>().Style, host.HasComponent<SkinWeightsComponent>() ? &host.GetComponent<SkinWeightsComponent>() : nullptr, false);
		skin.Meter = MeterOf(entity.GetScene()->GetWorldTransform(host));
		return true;
	}

	// Where the skin takes it, and where its own weight, the air and what it touches do
	void HairSystem::Pose(entt::entity e, HairComponent& hair, Entity host, const AnimatorComponent* animator, float dt, bool moves) {
		HairRuntime& rt = *hair.Runtime;
		auto& mesh = m_Context->Registry->get<MeshComponent>(e);
		Scene& scene = *m_Context->OwningScene;
		const glm::mat4 world = scene.GetWorldTransform(Entity{ e, &scene });
		const Nature::HairRig& rig = rt.Chains->Rig();
		if (!rt.Posed) rt.Posed = std::make_shared<MeshPieces>();
		MeshPieces& posed = *rt.Posed;

		// (not SkinPalette: packed ones do not mix with these)
		std::vector<glm::mat4> palette;
		palette.reserve(static_cast<size_t>(rt.Palette) + rig.Matrices());
		if (animator) palette = animator->BoneMatrices;
		palette.resize(rt.Palette, glm::mat4(1.0f));
		rt.Roots.resize(rig.Strands.size());
		for (size_t s = 0; s < rig.Strands.size(); s++) {
			glm::mat4 at(0.0f);
			for (int k = 0; k < 8; k++) if (const float weight = rig.Strands[s].Weights[k / 4][k % 4]; weight > 0.0f) at += palette[std::clamp(rig.Strands[s].Bones[k / 4][k % 4], 0, rt.Palette - 1)] * weight;
			rt.Roots[s] = world * at;
		}
		if (!moves) rt.Chains->Reset();
		else if (dt <= 0.0f && posed.Shown == mesh.MeshModel && !posed.Palette.empty()) return;   // (paused)

		Nature::HairForces forces;
		forces.Time = m_Time;
		if (mesh.Wind) forces.Wind = glm::vec3((*mesh.Wind)[0][0]);
		for (const Nature::HairRig::Limb& limb : rig.Limbs) forces.Limbs.push_back(world * palette[std::clamp(limb.Bone, 0, rt.Palette - 1)]);
		std::vector<Cloth::Collider> colliders;
		const float thickness = 0.01f;
		if (PhysicsWorld* pw = moves && dt > 0.0f ? PhysicsCore::Get().GetWorld() : nullptr) {
			btDiscreteDynamicsWorld* bullet = pw->GetDynamicsWorld();
			forces.Gravity = FromBt(bullet->getGravity());
			if (hair.Physics.Collide) {
				glm::vec3 low(FLT_MAX), high(-FLT_MAX);
				for (const glm::vec3& p : rt.Chains->Points()) { low = glm::min(low, p); high = glm::max(high, p); }
				const glm::vec3 margin(0.1f + 10.0f * dt);
				Around around;
				bullet->getBroadphase()->aabbTest(ToBt(low - margin), ToBt(high + margin), around);
				// (not with what it grows on, nor with the capsule of who wears it)
				const auto top = [&](Entity of) { while (Entity up = scene.GetParent(of)) of = up; return of; };
				const Entity wearer = top(host);
				std::erase_if(around.Objects, [&](btCollisionObject* o) { const entt::entity owner = BodyOwner::Of(o); return m_Context->Registry->valid(owner) && top(Entity{ owner, &scene }) == wearer; });
				colliders = Cloth::Gather(around.Objects, low - margin, high + margin, thickness);
			}
		}
		if (!colliders.empty()) forces.Collide = [&](const glm::vec3& before, glm::vec3& p) {
			for (const Cloth::Collider& collider : colliders) {
				if (collider.Type != Cloth::Collider::Kind::Primitive) {
					const glm::vec3 move = p - before;
					const float length = glm::length(move);
					const glm::vec3 way = length > 1e-6f ? move / length : glm::vec3(0.0f, -1.0f, 0.0f);
					glm::vec3 point, normal;
					if (!Cloth::Sweep(collider, before - way * thickness, p + way * thickness, point, normal)) continue;
					p = point + (glm::dot(normal, way) > 0.0f ? -normal : normal) * thickness;
					continue;
				}
				float distance;
				btVector3 normal;
				if (Cloth::PrimitiveDistance(collider.Shape, collider.Inverse * ToBt(p), distance, normal) && distance < thickness) p += FromBt(collider.Transform.getBasis() * normal) * (thickness - distance);
			}
		};
		rt.Chains->Step(hair.Physics, rt.Roots, forces, moves ? dt : 0.0f);
		const size_t first = palette.size();
		rt.Chains->Matrices(palette);
		const glm::mat4 back = glm::inverse(world);
		for (size_t i = first; i < palette.size(); i++) palette[i] = back * palette[i];

		glm::vec3 low(FLT_MAX), high(-FLT_MAX);
		for (const glm::vec3& p : rt.Chains->Points()) { low = glm::min(low, p); high = glm::max(high, p); }
		// (the hairs between the strands and those that are longer: as at rest. No more, or it would be drawn as if it were nearer)
		glm::vec3 restLow(FLT_MAX), restHigh(-FLT_MAX);
		for (const glm::vec3& p : rig.Points) { restLow = glm::min(restLow, p); restHigh = glm::max(restHigh, p); }
		const glm::vec3 beyond = glm::max(glm::max(restLow - hair.Shown->Min, hair.Shown->Max - restHigh), glm::vec3(0.0f));
		const glm::vec3 margin(std::max({ beyond.x, beyond.y, beyond.z }) / MeterOf(world));
		const bool same = posed.Shown == mesh.MeshModel && posed.Transform == world && posed.Palette == palette;
		if (!same) {
			posed.Shown = mesh.MeshModel;
			posed.Materials = mesh.GeneratedMaterials;
			posed.Transform = world;
			posed.Palette = std::move(palette);
			posed.Min = low - margin;
			posed.Max = high + margin;
			posed.Version++;
		}
		mesh.Pieces = rt.Posed;
	}

	bool HairSystem::Show(bool wait) {
		if (!m_Context || !m_Context->Registry || !m_Context->OwningScene) return false;
		Scene& scene = *m_Context->OwningScene;
		auto& registry = *m_Context->Registry;
		bool busy = false;
		for (auto e : registry.view<HairComponent, MeshComponent>()) {
			auto& hair = registry.get<HairComponent>(e);
			Entity entity{ e, &scene };
			if (!hair.Runtime) hair.Runtime = std::make_shared<HairRuntime>();
			HairRuntime& rt = *hair.Runtime;
			Entity host = scene.GetParent(entity);
			const Ref<Model> skin = SkinOf(host);
			const auto nothing = [&](const char* why) {
				auto& mesh = registry.get<MeshComponent>(e);
				hair.Trouble = why;
				hair.Shown = nullptr;
				if (rt.Job) rt.Job->Stop = true;
				rt.Job = nullptr;
				rt.Started = false;
				mesh.MeshModel = Nothing();
				mesh.Generated = true;
				mesh.Pieces.reset();
				mesh.GeneratedMaterials.clear();
			};
			if (!skin) { nothing("It grows on the mesh of its parent: put it under an entity with one"); continue; }

			const auto take = [&] {
				if (!rt.Job || !rt.Job->Done) return;
				const std::shared_ptr<Growing> job = std::move(rt.Job);
				rt.Job = nullptr;
				if (rt.Skin != skin.get()) return;   // (its bones are those of another mesh)
				auto bones = std::move(job->Result.Bones);
				auto weights = std::move(job->Result.Weights);
				rt.Chains = job->Result.Rig ? std::make_unique<Nature::HairChains>(job->Result.Rig) : nullptr;
				rt.Palette = job->Skin.Palette;
				std::vector<std::pair<uint32_t, Nature::Skin>> surfaces;
				for (const Nature::Surface& s : job->Result.Made.Surfaces) surfaces.push_back({ s.Part, s.Of });
				hair.Shown = Nature::Finish(job->Result.Of, std::move(job->Result.Made), hair.Shown.get());
				hair.Trouble = hair.Shown->Warning;
				if (hair.Shown->Shown && !bones.empty()) {
					const auto& meshes = hair.Shown->Shown->GetMeshes();
					for (size_t m = 0; m < meshes.size(); m++) {
						const size_t s = std::find(surfaces.begin(), surfaces.end(), hair.Shown->Parts[m]) - surfaces.begin();
						if (s >= bones.size() || bones[s].size() != meshes[m]->GetVertices().size()) continue;
						std::vector<glm::ivec4> ids[2];
						std::vector<glm::vec4> shares[2];
						for (int k = 0; k < 2; k++) {
							for (const auto& one : bones[s]) ids[k].push_back(one[k]);
							for (const auto& one : weights[s]) shares[k].push_back(one[k]);
						}
						meshes[m]->SetBoneData(ids[0], shares[0], ids[1], shares[1]);
					}
				}
			};
			take();   // (also when something changed meanwhile: it is newer than what is seen)

			const bool boned = host.HasComponent<AnimatorComponent>() && std::any_of(skin->GetMeshes().begin(), skin->GetMeshes().end(), [](const Ref<Mesh>& m) { return m->IsSkinned(); });
			uint64_t version = 0;
			for (const auto& mesh : skin->GetMeshes()) version = Nature::Mix(version, Nature::Mix(mesh->GetUniqueID(), mesh->GetVertexVersion()));
			// (a mesh that something deforms every frame: once it is still)
			const bool deforming = version != rt.Seen && hair.Shown && !wait;
			rt.Seen = version;
			const float meter = MeterOf(scene.GetWorldTransform(host));

			// A saved hairstyle: fitted to this head when it, the mesh or its place change
			if (hair.Asset.empty()) rt.Taken = {};
			else {
				const Ref<HairAsset> asset = HairAsset::GetOrLoad(Project::ResolveAssetPath(hair.Asset));
				if (!asset) { nothing("Its hairstyle (.luhair) is missing or cannot be read"); rt.Taken = {}; continue; }
				auto& taken = rt.Taken;
				if (taken.Asset != asset->Version() || taken.Skin != skin.get() || (taken.Version != version && !deforming) || !(taken.Placed == hair.Placed) || std::abs(meter / taken.Meter - 1.0f) >= 0.02f) {
					taken = { asset->Version(), version, skin.get(), meter, hair.Placed };
					Nature::HairStyle style = asset->Style;
					style.DensityGroup = hair.Style.DensityGroup; style.DensityInvert = hair.Style.DensityInvert;
					style.LengthGroup = hair.Style.LengthGroup; style.LengthInvert = hair.Style.LengthInvert;
					Nature::HairSkin on;
					if (style.Groom && SkinFor(entity, on)) style.Groom = std::make_shared<const Nature::HairGroom>(Nature::Fitted(*style.Groom, asset->Head, asset->Meter, on, hair.Placed));
					hair.Style = std::move(style);
					Nature::HairPhysics physics = asset->Physics;
					physics.HoldGroup = hair.Physics.HoldGroup; physics.HoldInvert = hair.Physics.HoldInvert;
					hair.Physics = std::move(physics);
					hair.Material = asset->Material;
				}
			}

			// Does it have to grow again?
			const auto* groups = host.HasComponent<SkinWeightsComponent>() ? &host.GetComponent<SkinWeightsComponent>() : nullptr;
			const bool grouped = !hair.Style.DensityGroup.empty() || !hair.Style.LengthGroup.empty() || (hair.Physics.On && !hair.Physics.HoldGroup.empty());
			// (painted bones change what it follows, a painted group where it grows)
			const uint64_t revision = groups && (grouped || boned) ? groups->Revision : 0;
			const uint64_t file = hair.Style.Is == Nature::HairShape::Nature && !hair.Style.Source.empty() ? Nature::VersionOf(hair.Style.Source) : 0;
			// (only these make it grow again)
			Nature::HairPhysics physics;
			if (hair.Physics.On) { physics.On = true; physics.Strands = hair.Physics.Strands; physics.Joints = hair.Physics.Joints; physics.Collide = hair.Physics.Collide; physics.HoldGroup = hair.Physics.HoldGroup; physics.HoldInvert = hair.Physics.HoldInvert; }
			const bool same = rt.Started && std::abs(meter / rt.Meter - 1.0f) < 0.02f && rt.Style == hair.Style && rt.Physics == physics && rt.Material == hair.Material && rt.Skin == skin.get() && (rt.Version == version || deforming) && rt.Groups == revision && rt.File == file && rt.Boned == boned;
			if (!same && (!rt.Job || wait)) {   // (one at a time: while a slider moves, the last ones shown are never far behind)
				if (rt.Job) rt.Job->Stop = true;
				rt.Job = nullptr;
				rt.Physics = physics; rt.Style = hair.Style; rt.Material = hair.Material; rt.Skin = skin.get(); rt.Version = version; rt.Groups = revision; rt.File = file; rt.Boned = boned; rt.Meter = meter;
				rt.Started = true;
				Ref<Nature::NatureAsset> plant;
				if (hair.Style.Is == Nature::HairShape::Nature) {
					plant = hair.Style.Source.empty() ? nullptr : Nature::NatureAsset::GetOrLoad(Project::ResolveAssetPath(hair.Style.Source));
					if (!plant) { nothing("Choose the thing of nature that grows"); rt.Started = true; continue; }
				}
				if (hair.Style.Is == Nature::HairShape::Models && hair.Style.Source.empty()) { nothing("Choose the model that grows"); rt.Started = true; continue; }
				auto job = std::make_shared<Growing>();
				job->Style = hair.Style;
				job->Skin = MakeSkin(*skin, hair.Style, groups, boned, &physics);
				job->Skin.Meter = meter;
				job->Physics = physics;
				for (const auto& bones : job->Skin.Bones) for (const glm::ivec4& four : bones) job->Skin.Palette = std::max({ job->Skin.Palette, four.x + 1, four.y + 1, four.z + 1, four.w + 1 });
				job->Of = Nature::HairRecipe(hair.Style, plant ? &plant->Of : nullptr);
				if (!hair.Material.empty()) for (Nature::Part& part : job->Of.Parts) part.Material = hair.Material;
				Nature::OpenAll(job->Of);
				rt.Job = Growing::Start(std::move(job));
			}
			if (rt.Job && wait) rt.Job->Wait();
			take();
			busy |= rt.Job != nullptr;

			auto& mesh = registry.get<MeshComponent>(e);
			const Ref<Model>& model = hair.Shown && hair.Shown->Shown ? hair.Shown->Shown : Nothing();
			if (mesh.MeshModel != model || !mesh.Generated) {
				mesh.MeshModel = model;
				mesh.Generated = true;
				mesh.GeneratedMaterials = hair.Shown ? hair.Shown->Materials : std::vector<Ref<MaterialAsset>>();
			}
			// In the pose of the skin
			const AnimatorComponent* animator = boned ? &host.GetComponent<AnimatorComponent>() : nullptr;
			if (animator && animator->BoneMatrices.empty()) animator = nullptr;
			if (rt.Chains && hair.Shown && hair.Shown->Shown && (m_Runs || animator)) { Pose(e, hair, host, animator, m_Step, m_Runs); continue; }
			if (!animator || animator->BoneMatrices.empty() || !hair.Shown || !hair.Shown->Shown) { mesh.Pieces.reset(); continue; }
			if (!rt.Posed) rt.Posed = std::make_shared<MeshPieces>();
			MeshPieces& posed = *rt.Posed;
			const glm::mat4 world = scene.GetWorldTransform(entity);
			const std::vector<glm::mat4>& palette = animator->SkinPalette();
			if (posed.Shown != model || posed.Transform != world || posed.Palette != palette) {
				posed.Shown = model;
				posed.Materials = mesh.GeneratedMaterials;
				posed.Transform = world;
				posed.Palette = palette;
				posed.Version++;
				// (the limbs may go beyond the rest pose: as much as it is large)
				const glm::vec3 middle = (hair.Shown->Min + hair.Shown->Max) * 0.5f, half = glm::vec3(glm::length(hair.Shown->Max - hair.Shown->Min));
				Mesh::TransformAABB(world, middle - half, middle + half, posed.Min, posed.Max);
			}
			mesh.Pieces = rt.Posed;
		}
		return busy;
	}

}
