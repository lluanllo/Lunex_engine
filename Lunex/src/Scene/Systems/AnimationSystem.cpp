#include "stpch.h"
#include "AnimationSystem.h"

#include "Scene/Components.h"
#include "Resources/Mesh/Model.h"
#include "Resources/Animation/Animation.h"
#include "Resources/Animation/IKSolver.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Project/Project.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Animation/Rig/SkeletonRig.h"
#include "Assets/Animation/RigAsset.h"
#include "AnimatorClips.h"
#include "Assets/Animation/AnimGraphAsset.h"
#include "Assets/Animation/ActionAsset.h"
#include "Animation/Skin/SkinBinding.h"
#include "Physics/PhysicsCore.h"
#include "Physics/PhysicsWorld.h"
#include "Animation/Shape/ShapeKeys.h"

#include <cstring>
#include <unordered_set>

namespace Lunex {

	namespace {
		// A linked .lurig: its setup replaces the component's whenever the file changes
		void SyncRigAsset(RigComponent& rig) {
			if (rig.RigAsset.empty()) return;
			const auto asset = RigAsset::GetOrLoad(Project::ResolveAssetPath(rig.RigAsset));
			if (!asset || asset->GetVersion() == rig.LinkedVersion) return;
			rig.CopySetup(asset->Setup);
			rig.LinkedVersion = asset->GetVersion();
			rig.Revision++;
		}

		// Rebuilds the runtime rig when the skeleton or the rig settings changed
		void SyncRig(RigComponent& rig, const Skeleton& skeleton) {
			if (!rig.Bridge || rig.BuiltFor != &skeleton) {
				rig.Bridge = Anim::SkeletonRig::Build(skeleton);
				rig.Instance = std::make_shared<Anim::RigInstance>();
				rig.Instance->SetArmature(rig.Bridge->GetArmature());
				rig.BuiltFor = &skeleton;
				rig.BuiltRevision = ~0u;
			}
			if (rig.BuiltRevision == rig.Revision) return;
			Anim::RigInstance& inst = *rig.Instance;
			const Anim::Armature& arm = *rig.Bridge->GetArmature();
			rig.Errors.clear();
			inst.Constraints.assign(arm.Bones.size(), {});
			for (auto& ch : inst.PoseData.Channels) ch.Mode = Anim::RotationMode::Quaternion;
			for (const auto& setup : rig.Bones) {
				const int b = arm.Find(setup.Bone);
				if (b < 0) { rig.Errors.push_back("No bone named " + setup.Bone); continue; }
				inst.Constraints[b].List = setup.Constraints;
				inst.Constraints[b].IK = setup.IK;
				inst.PoseData.Channels[b].Mode = setup.Mode;
			}
			inst.Drivers = rig.Drivers;
			inst.Properties.clear();
			for (const auto& p : rig.Properties) inst.SetProperty(p.Bone, p.Name, p.Value);
			inst.Prepare();
			for (const auto& e : inst.DriverErrors()) rig.Errors.push_back(e);
			rig.BuiltRevision = rig.Revision;
		}

		// The graph's named clips, resolved on the entity's model
		class ClipSource : public Anim::MotionSource {
		public:
			const Skeleton* Skel = nullptr;
			std::vector<AnimatorClip> Clips;
			float Duration(int slot) const override { return slot >= 0 && slot < int(Clips.size()) ? Clips[slot].Duration : 0.0f; }
			void Sample(int slot, float seconds, bool loop, std::vector<NodeTRS>& out) const override {
				if (slot >= 0 && slot < int(Clips.size()) && Clips[slot]) Clips[slot].Sample(*Skel, seconds, loop, out);
				else BindPose(out);
			}
			void BindPose(std::vector<NodeTRS>& out) const override {
				if (m_Bind.size() != Skel->Nodes.size()) AnimationSampler::SampleLocalPose(*Skel, nullptr, 0.0f, false, m_Bind);
				out = m_Bind;
			}
			// Curves of actions: their custom properties (["name"])
			void SampleCurves(int slot, float seconds, bool loop, const std::function<void(const std::string&, float)>& sink) const override {
				if (slot < 0 || slot >= int(Clips.size()) || !Clips[slot].Action) return;
				const ActionAsset& action = *Clips[slot].Action;
				const float frame = action.FrameAt(seconds, loop);
				for (const auto& curve : action.Data.Curves) {
					const std::string& path = curve.DataPath;
					if (path.size() < 5 || path.compare(0, 2, "[\"") != 0 || path.compare(path.size() - 2, 2, "\"]") != 0) continue;
					sink(path.substr(2, path.size() - 4), curve.Evaluate(frame));
				}
			}
		private:
			mutable std::vector<NodeTRS> m_Bind;
		};

		// In the list of what to preload, instead of a clip: the animator's graph, a model of its own to write into
		constexpr int kGraph = -1, kOwnModel = -2;

		// Loads / reloads the graph and resolves its clips. Returns false when there is none to run.
		bool SyncGraph(AnimatorComponent& animator, const Model& model, bool recheck) {
			auto& run = animator.GraphRun;
			// The file is looked up a few times a second (each animator in a frame of its own: all at once is a hitch);
			// edits of the loaded graph are seen every frame
			if (recheck || !run.Asset || run.ModelPtr != &model) {
				const auto asset = AnimGraphAsset::GetOrLoad(Project::ResolveAssetPath(animator.Graph));
				if (!asset) return run.Instance != nullptr;
				run.Asset = asset;
			}
			const auto asset = std::static_pointer_cast<AnimGraphAsset>(run.Asset);
			const bool rebind = !run.Instance || asset->GetVersion() != run.Version;
			if (rebind) {
				if (!run.Instance) run.Instance = std::make_shared<Anim::AnimGraphInstance>();
				run.Instance->Bind(asset->Get());   // keeps the values the game set and the states
				for (const auto& [name, value] : animator.PendingValues) run.Instance->SetFloat(name, value);
				for (const auto& [name, value] : animator.PendingVectors) run.Instance->SetVector(name, value);
				animator.PendingValues.clear();
				animator.PendingVectors.clear();
				for (const auto& m : run.Instance->Messages()) LNX_LOG_WARN("Anim graph {0}: {1}", animator.Graph, m.Text);
				run.Version = asset->GetVersion();
			}
			for (const auto& m : animator.PendingMontages) run.Instance->PlayMontage(m.Clip, m.Settings);
			animator.PendingMontages.clear();
			// Clips: all again when the graph or the model changed, the new ones (montages) otherwise
			auto source = std::static_pointer_cast<ClipSource>(run.Source);
			const auto& names = run.Instance->ClipNames();
			if (rebind || recheck || run.ModelPtr != &model || !source) {
				source = std::make_shared<ClipSource>();
				source->Skel = model.GetSkeleton().get();
				run.Source = source;
				run.ClipCount = 0;
				run.ModelPtr = &model;
			}
			for (size_t i = run.ClipCount; i < names.size(); i++) {
				source->Clips.push_back(AnimatorClips::ResolveName(model, animator, names[i]));
				if (!source->Clips.back() && (rebind || i >= run.ClipCount)) LNX_LOG_WARN("Anim graph {0}: no clip '{1}'", animator.Graph, names[i]);
			}
			run.ClipCount = names.size();
			return run.Instance && run.Source;
		}

		UUID ParseUUID(const std::string& s) {
			try { return UUID(std::stoull(s)); }
			catch (...) { return UUID(0); }
		}
	}

	void AnimationSystem::OnRuntimeStart(SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		auto view = m_Context->Registry->view<AnimatorComponent>();
		for (auto e : view) {
			auto& animator = view.get<AnimatorComponent>(e);
			animator.Time = 0.0f;
			animator.Playing = animator.PlayOnStart;
			// (made ahead: new, and it may already have what a script asked for in its Start)
			if (animator.GraphRun.Instance && !m_Preloading) animator.GraphRun.Instance->Reset();
		}
	}

	void AnimationSystem::OnRuntimeStop() {
		if (!m_Context || !m_Context->Registry) return;
		auto view = m_Context->Registry->view<AnimatorComponent>();
		for (auto e : view) {
			auto& animator = view.get<AnimatorComponent>(e);
			animator.Playing = false;
			animator.Time = 0.0f;
		}
	}

	PreloadStep AnimationSystem::OnPreload() {
		if (!m_Preloading) {
			m_Preloading = true;
			std::unordered_set<std::string> seen;
			for (auto e : m_Context->Registry->view<MeshComponent, AnimatorComponent>()) {
				const auto& mesh = m_Context->Registry->get<MeshComponent>(e);
				const auto& animator = m_Context->Registry->get<AnimatorComponent>(e);
				if (!mesh.MeshModel || !mesh.MeshModel->GetSkeleton()) continue;
				const int own = static_cast<int>(mesh.MeshModel->GetAnimations().size());
				if (!animator.Graph.empty()) m_ToPreload.push_back({ e, kGraph });
				for (int i = 0; i < static_cast<int>(animator.AnimationAssets.size()); i++)
					if (seen.insert(animator.AnimationAssets[i] + "|" + std::to_string(reinterpret_cast<uintptr_t>(mesh.MeshModel.get()))).second) m_ToPreload.push_back({ e, own + i });
			}
			// (the last ones go first: what comes after looks at the model they are left with)
			for (auto e : m_Context->Registry->view<MeshComponent, ShapeKeysComponent>()) m_ToPreload.push_back({ e, kOwnModel });
		}
		if (m_ToPreload.empty()) return PreloadStep::Done;
		const auto [e, clip] = m_ToPreload.back();
		m_ToPreload.pop_back();
		auto* mesh = m_Context->Registry->valid(e) ? m_Context->Registry->try_get<MeshComponent>(e) : nullptr;
		if (!mesh || !mesh->MeshModel) return PreloadStep::More;
		if (clip == kOwnModel) { mesh->OwnModel(); return PreloadStep::More; }
		if (!m_Context->Registry->all_of<AnimatorComponent>(e)) return PreloadStep::More;
		const Model& model = *mesh->MeshModel;
		auto& animator = m_Context->Registry->get<AnimatorComponent>(e);
		if (clip == kGraph) SyncGraph(animator, model, false);
		else AnimatorClips::Resolve(model, animator, clip);
		return PreloadStep::More;
	}

	void AnimationSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		m_Frame++;

		const bool runtime = (mode == SceneMode::Play || mode == SceneMode::Simulate || mode == SceneMode::Paused);   // paused: ts is 0

		// Armatures made in the engine: the model takes the skeleton (before its weights below)
		auto armatures = m_Context->Registry->view<MeshComponent, ArmatureComponent>();
		for (auto e : armatures) {
			auto& mesh = armatures.get<MeshComponent>(e);
			auto& arm = armatures.get<ArmatureComponent>(e);
			if (!mesh.MeshModel || (arm.AppliedModel == mesh.MeshModel.get() && arm.AppliedRevision == arm.Revision)) continue;
			arm.AppliedModel = mesh.MeshModel.get();
			arm.AppliedRevision = arm.Revision;
			arm.Error.clear();
			if (mesh.MeshModel->HasImportedSkeleton()) { arm.Error = "The model has its own skeleton (the Armature is not used)"; continue; }
			if (arm.Bones.empty()) continue;
			mesh.OwnModel();      // the skeleton is of this entity
			arm.AppliedModel = mesh.MeshModel.get();
			mesh.MeshModel->SetSkeleton(Anim::BuildSkeleton(arm.Bones));
			// The weights go on again, onto the new bones
			if (auto* skin = m_Context->Registry->try_get<SkinWeightsComponent>(e)) skin->AppliedRevision = 0;
		}

		// Vertex groups into the meshes: after painting, undo, loading, or a model that was reloaded
		auto skins = m_Context->Registry->view<MeshComponent, SkinWeightsComponent>();
		for (auto e : skins) {
			auto& mesh = skins.get<MeshComponent>(e);
			auto& skin = skins.get<SkinWeightsComponent>(e);
			if (!mesh.MeshModel || !mesh.MeshModel->IsSkinned()) continue;
			if (skin.Weights.Groups.empty() && skin.Weights.Meshes.empty()) {
				// New: starts as the model's own weights (already in the meshes)
				skin.Weights = Anim::ReadSkinWeights(*mesh.MeshModel);
				skin.Locked.assign(skin.Weights.Groups.size(), 0);
				skin.Changed();
				skin.AppliedModel = mesh.MeshModel.get();
				skin.AppliedRevision = skin.Revision;
				continue;
			}
			if (skin.AppliedModel == mesh.MeshModel.get() && skin.AppliedRevision == skin.Revision) continue;
			skin.Errors.clear();
			mesh.OwnModel();      // so are the painted weights
			if (!Anim::ApplySkinWeights(*mesh.MeshModel, skin.Weights, &skin.Errors))
				for (const auto& error : skin.Errors) LNX_LOG_WARN("Skin weights of '{0}': {1}", Entity{ e, m_Context->OwningScene }.GetName(), error);
			skin.AppliedModel = mesh.MeshModel.get();
			skin.AppliedRevision = skin.Revision;
		}

		auto view = m_Context->Registry->view<MeshComponent, AnimatorComponent>();

		for (auto e : view) {
			auto& mesh = view.get<MeshComponent>(e);
			auto& animator = view.get<AnimatorComponent>(e);

			if (!mesh.MeshModel || !mesh.MeshModel->IsSkinned()) {
				animator.BoneMatrices.clear();
				animator.Pose.clear();
				continue;
			}

			const Skeleton& skel = *mesh.MeshModel->GetSkeleton();

			// Model clips first, then the .luanim / .luaction assets
			const int clipCount = AnimatorClips::Count(*mesh.MeshModel, animator);
			if (clipCount > 0) animator.ClipIndex = glm::clamp(animator.ClipIndex, 0, clipCount - 1);
			const AnimatorClip clip = AnimatorClips::Resolve(*mesh.MeshModel, animator, animator.ClipIndex);

			const bool advance = runtime ? animator.Playing : (animator.PreviewInEditor || animator.EditorPlaying);
			const bool nla = !animator.NlaTracks.empty();
			if (advance && (clip || nla)) {
				animator.Time += static_cast<float>(ts) * animator.Speed;
				// With NLA tracks the length is the end of the last strip (or the clip on top, if longer)
				float duration = (!nla || animator.NlaPlayActive) ? clip.Duration : 0.0f;
				for (const auto& track : animator.NlaTracks)
					for (const auto& strip : track.Strips) duration = std::max(duration, strip.End());
				if (!animator.Loop && duration > 0.0f && animator.Time >= duration) {
					animator.Time = duration;
					if (runtime) animator.Playing = false;
				}
				else if (nla && animator.Loop && duration > 0.0f && animator.Time > duration)
					animator.Time = std::fmod(animator.Time, duration);
			}

			const Skeleton& skeleton = skel;
			std::vector<NodeTRS> pose;
			const bool editing = animator.UseEditPose && animator.EditPose.size() == skeleton.Nodes.size();
			animator.Events.clear();
			// A graph picks and blends the clips itself
			const bool graph = !editing && !animator.Graph.empty() && SyncGraph(animator, *mesh.MeshModel, ((m_Frame + entt::to_entity(e)) % 32) == 0);
			if (editing) pose = animator.EditPose;
			else if (graph) {
				auto& run = animator.GraphRun;
				Entity owner{ e, m_Context->OwningScene };
				const glm::mat4 world = m_Context->OwningScene ? m_Context->OwningScene->GetWorldTransform(owner) : glm::mat4(1.0f);
				run.Instance->SetRootMotion(animator.RootMotion, animator.RootMotionBone, animator.RootMotionRotation);
				run.Instance->SetModelToWorld(world);
				// The ground for Foot Placement / Procedural Legs: physics, not the character's own bodies
				if (run.RaycastFor != run.Instance.get()) {
					run.RaycastFor = run.Instance.get();
					const uint32_t self = static_cast<uint32_t>(e);
					run.Instance->SetRaycast([self](const glm::vec3& from, const glm::vec3& to, glm::vec3& hit, glm::vec3& normal) {
						PhysicsWorld* physics = PhysicsCore::Get().GetWorld();
						if (!physics) return false;
						const auto r = physics->RaycastIgnoring(from, to, self);
						if (!r.Hit) return false;
						hit = r.HitPoint;
						normal = r.HitNormal;
						return true;
					});
				}
				const bool advanceGraph = runtime ? animator.Playing : (animator.PreviewInEditor || animator.EditorPlaying);
				if (advanceGraph) {
					run.Instance->Update(static_cast<float>(ts) * animator.Speed, *run.Source);
					animator.Events = run.Instance->Events();
				}
				run.Instance->Evaluate(skeleton, *run.Source, pose);
				// Root motion: into world space, and onto the entity when it applies it
				animator.RootMotionDelta = advanceGraph ? glm::vec3(world * glm::vec4(run.Instance->RootMotionTranslation(), 0.0f)) : glm::vec3(0.0f);
				animator.RootMotionYaw = advanceGraph ? run.Instance->RootMotionYaw() : 0.0f;
				if (runtime && advanceGraph && animator.RootMotion == Anim::RootMotionMode::Apply && m_Context->OwningScene) {
					auto& tc = owner.GetComponent<TransformComponent>();
					glm::vec3 delta = animator.RootMotionDelta;
					if (owner.HasComponent<RelationshipComponent>() && owner.GetComponent<RelationshipComponent>().HasParent()) {
						const glm::mat4 parentWorld = world * glm::inverse(tc.GetTransform());
						delta = glm::vec3(glm::inverse(parentWorld) * glm::vec4(delta, 0.0f));
					}
					tc.Translation += delta;
					tc.Rotation.y += animator.RootMotionYaw;
				}
			}
			else if (nla) {
				// Tracks bottom to top over the bind pose, then the active clip on top
				std::vector<NodeTRS> bind;
				AnimatorClip{}.Sample(skeleton, 0.0f, false, bind);
				pose = bind;
				const Model& model = *mesh.MeshModel;
				Anim::EvaluateNla(animator.NlaTracks, animator.Time, bind,
					[&](const std::string& name, float seconds, std::vector<NodeTRS>& out) {
						if (AnimatorClip strip = AnimatorClips::ResolveName(model, animator, name)) strip.Sample(skeleton, seconds, false, out);
					}, pose);
				if (animator.NlaPlayActive && clip) {
					std::vector<NodeTRS> top;
					clip.Sample(skeleton, animator.Time, animator.Loop, top);
					Anim::BlendNla(animator.ActiveBlend, animator.ActiveInfluence, bind, top, pose);
				}
			}
			else clip.Sample(skeleton, animator.Time, animator.Loop, pose);

			// Crossfade from the previous clip
			const AnimatorClip previousClip = (!editing && !graph && animator.PreviousClip >= 0)
				? AnimatorClips::Resolve(*mesh.MeshModel, animator, animator.PreviousClip) : AnimatorClip{};
			if (previousClip && animator.BlendDuration > 0.0f && animator.BlendElapsed < animator.BlendDuration)
			{
				if (advance) {
					animator.BlendElapsed += static_cast<float>(ts);
					animator.PreviousTime += static_cast<float>(ts) * animator.Speed;
				}
				std::vector<NodeTRS> previous;
				previousClip.Sample(skeleton, animator.PreviousTime, true, previous);
				float w = animator.BlendElapsed / animator.BlendDuration;
				w = w * w * (3.0f - 2.0f * w); // smoothstep
				AnimationSampler::BlendPoses(previous, pose, w, pose);
			}
			else {
				animator.PreviousClip = -1;
			}

			// Clips of a sequence
			if (!editing)
				for (const auto& layer : animator.Cinematic) {
					const AnimatorClip shown = AnimatorClips::ResolveName(*mesh.MeshModel, animator, layer.Clip);
					if (!shown) continue;
					std::vector<NodeTRS> over;
					shown.Sample(skeleton, layer.Time, layer.Loop, over);
					if (layer.Weight >= 1.0f) pose = std::move(over);
					else AnimationSampler::BlendPoses(pose, over, layer.Weight, pose);
				}

			// Runtime IK (applied on top of the animation; skipped while editing a pose)
			if (!editing && !animator.IKChains.empty() && m_Context->OwningScene) {
				Scene* scene = m_Context->OwningScene;
				glm::mat4 world = scene->GetWorldTransform(Entity{ e, scene });
				glm::mat4 invWorld = glm::inverse(world);
				for (const auto& chain : animator.IKChains) {
					if (!chain.Enabled || chain.TargetEntity == 0 || chain.Weight <= 0.0f) continue;
					auto node = skeleton.NodeIndexByName.find(chain.EndBone);
					if (node == skeleton.NodeIndexByName.end()) continue;
					Entity target = scene->GetEntityByUUID(UUID(chain.TargetEntity));
					if (!target) continue;
					glm::vec3 targetModel = glm::vec3(invWorld * scene->GetWorldTransform(target)[3]);
					IK::SolveCCD(skeleton, pose, node->second, chain.ChainLength, targetModel, 12, 1e-3f, chain.Weight);
				}
			}

			// Blender-style rig: constraints, IK and drivers on top of the clip
			if (Entity owner{ e, m_Context->OwningScene }; m_Context->OwningScene && owner.HasComponent<RigComponent>()) {
				auto& rig = owner.GetComponent<RigComponent>();
				if (rig.Enabled) EvaluateRig(owner, rig, skeleton, pose, animator.Time);
			}

			AnimationSampler::ComputePalette(skeleton, pose, animator.BoneMatrices, &animator.NodeTransforms);
			if (!animator.HiddenBones.empty()) AnimationSampler::HideNodes(skeleton, animator.HiddenBones, animator.NodeTransforms, animator.BoneMatrices);
			animator.Pose = std::move(pose);
		}

		UpdateShapeKeys();
	}

	// Shape keys: the model's shapes listed once, values from the Animator's action and from
	// drivers (after the pose, so drivers read this frame's bones), then the mix into the
	// meshes when something changed
	void AnimationSystem::UpdateShapeKeys() {
		Scene* scene = m_Context->OwningScene;
		auto view = m_Context->Registry->view<MeshComponent, ShapeKeysComponent>();
		for (auto e : view) {
			auto& mc = view.get<MeshComponent>(e);
			auto& shapes = view.get<ShapeKeysComponent>(e);
			if (!mc.MeshModel) continue;
			mc.OwnModel();      // the mix is written into the meshes
			Model& model = *mc.MeshModel;
			Entity entity{ e, scene };

			if (!shapes.Filled) {
				for (const auto& mesh : model.GetMeshes())
					for (const MorphTarget& t : mesh->GetMorphTargets())
						if (shapes.Find(t.Name) < 0) {
							Anim::ShapeKey key;
							key.Name = t.Name;
							key.Value = t.DefaultWeight;
							key.Driver.DataPath = Anim::ShapeKeyPath(t.Name);
							shapes.Keys.push_back(std::move(key));
						}
				shapes.Filled = true;
				shapes.Changed();
			}

			// Animated and driven values are this frame's (Current), the authored ones stay in Value
			for (Anim::ShapeKey& key : shapes.Keys) key.Current = std::numeric_limits<float>::quiet_NaN();
			auto animate = [&](const std::string& name, float value) {
				const int i = shapes.Find(name);
				if (i >= 0) shapes.Keys[static_cast<size_t>(i)].Current = value;
			};
			AnimatorComponent* animator = entity.HasComponent<AnimatorComponent>() ? &entity.GetComponent<AnimatorComponent>() : nullptr;
			float frame = 0.0f;
			if (animator) {
				const AnimatorClip clip = AnimatorClips::Resolve(model, *animator, animator->ClipIndex);
				if (clip.Action) {
					frame = clip.Action->FrameAt(animator->Time, animator->Loop);
					clip.Action->Data.Evaluate(frame, [&](const Anim::FCurve& curve, float value) {
						std::string name;
						if (Anim::ParseShapeKeyPath(curve.DataPath, name)) animate(name, value);
					});
				}
				else {
					frame = animator->Time * 24.0f;
					// An imported clip that animates shape keys (glTF morph weights)
					if (clip.Clip && !clip.Clip->Morphs.empty()) {
						const float tps = clip.Clip->TicksPerSecond > 0.0f ? clip.Clip->TicksPerSecond : 25.0f;
						float ticks = animator->Time * tps;
						if (animator->Loop && clip.Clip->DurationTicks > 0.0f) ticks = std::fmod(ticks, clip.Clip->DurationTicks);
						for (const MorphChannel& morph : clip.Clip->Morphs) animate(morph.Key, morph.Sample(ticks));
					}
				}
			}

			// Drivers
			const auto skeleton = model.GetSkeleton();
			Anim::DriverContext ctx;
			ctx.Frame = frame;
			ctx.Property = [&](const Anim::DriverTarget& target, float& out) {
				std::string name;
				if (Anim::ParseShapeKeyPath(target.Path, name)) {
					const int i = shapes.Find(name);
					if (i < 0) return false;
					out = shapes.Keys[static_cast<size_t>(i)].Shown();
					return true;
				}
				const Anim::PropertyPath path = Anim::PropertyPath::Parse(target.Path);
				if (path.Prop == Anim::AnimProperty::Custom && entity.HasComponent<RigComponent>()) {
					out = entity.GetComponent<RigComponent>().GetProperty(path.CustomName, path.BoneName);
					return true;
				}
				return false;
			};
			ctx.Transform = [&](const Anim::DriverTarget& target, Anim::DriverTargetInfo& info) {
				if (!target.Object.empty()) return false;   // other objects: through a Rig's drivers
				const glm::mat4 world = scene->GetWorldTransform(entity);
				if (target.Bone.empty()) {
					info.World = info.RotationMatrix = world;
					info.LocalSpace = info.TransformSpace = entity.GetComponent<TransformComponent>().GetTransform();
					info.WorldLocation = glm::vec3(world[3]);
					info.TransformLocation = glm::vec3(info.LocalSpace[3]);
					return true;
				}
				if (!skeleton || !animator) return false;
				auto it = skeleton->NodeIndexByName.find(target.Bone);
				if (it == skeleton->NodeIndexByName.end()) return false;
				const size_t node = static_cast<size_t>(it->second);
				if (node >= animator->NodeTransforms.size() || node >= animator->Pose.size()) return false;
				const NodeTRS& p = animator->Pose[node];
				const glm::mat4 local = glm::translate(glm::mat4(1.0f), p.Translation) * glm::toMat4(p.Rotation) * glm::scale(glm::mat4(1.0f), p.Scale);
				// Bones' local space: the pose relative to the rest pose (Blender's pose channel)
				info.LocalSpace = info.TransformSpace = glm::inverse(skeleton->Nodes[node].LocalBindTransform) * local;
				info.RotationMatrix = animator->NodeTransforms[node];
				info.World = world * animator->NodeTransforms[node];
				info.WorldLocation = glm::vec3(info.World[3]);
				info.TransformLocation = glm::vec3(info.LocalSpace[3]);
				return true;
			};
			for (Anim::ShapeKey& key : shapes.Keys) {
				if (!key.UseDriver || key.Driver.Muted) continue;
				bool valid = true;
				const float raw = key.Driver.D.Evaluate(ctx, &valid);
				if (valid) key.Current = key.Driver.Map(raw);
			}

			// The mix, when it changed
			uint64_t hash = shapes.Revision * 1469598103934665603ull;
			for (const Anim::ShapeKey& key : shapes.Keys) {
				const float v = key.Effective();
				uint32_t bits;
				std::memcpy(&bits, &v, 4);
				hash = (hash ^ bits) * 1099511628211ull;
			}
			if (hash == shapes.MixedHash && shapes.MixedModel == &model) continue;
			shapes.MixedHash = hash;
			shapes.MixedModel = &model;

			// Vertex groups mask keys: the painted weights, or the model's own
			const SkinWeightsComponent* painted = entity.HasComponent<SkinWeightsComponent>() ? &entity.GetComponent<SkinWeightsComponent>() : nullptr;
			const auto& meshes = model.GetMeshes();
			for (size_t m = 0; m < meshes.size(); m++) {
				Mesh& mesh = *meshes[m];
				bool any = mesh.GetBasisVertices().data() != mesh.GetVertices().data();   // shows a mix already
				Anim::ShapeGeometry scratch;
				for (const auto& key : shapes.Keys) any |= key.Effective() != 0.0f && Anim::KeyGeometry(key, m, mesh, scratch);
				if (!any) continue;
				auto groupWeight = [&](const std::string& group, uint32_t v) -> float {
					if (painted) {
						const int g = painted->Weights.FindGroup(group);
						return g >= 0 ? painted->Weights.Get(m, v, g) : 0.0f;
					}
					if (!skeleton) return 0.0f;
					auto bone = skeleton->BoneIndexByName.find(group);
					if (bone == skeleton->BoneIndexByName.end()) return 0.0f;
					float total = 0.0f;
					for (int slot = 0; slot < MAX_BONE_INFLUENCES; slot++) {
						float w = 0.0f;
						if (mesh.GetInfluence(v, slot, w) == bone->second) total += w;
					}
					return total;
				};
				std::vector<Vertex> mixed;
				Anim::MixShapes(mesh.GetBasisVertices(), m, mesh, shapes.Keys, groupWeight, mixed);
				mesh.SetMixedVertices(std::move(mixed));
			}
		}
	}

	void AnimationSystem::EvaluateRig(Entity owner, RigComponent& rig, const Skeleton& skeleton, std::vector<NodeTRS>& pose, float time) {
		Scene* scene = m_Context->OwningScene;
		// The file is looked at on the first frame and then a few times a second
		if (rig.LinkedVersion == 0 || (m_Frame % 16) == 0) SyncRigAsset(rig);
		SyncRig(rig, skeleton);
		Anim::RigInstance& inst = *rig.Instance;

		// The object: its world matrix comes from the scene; the local transform feeds drivers
		const glm::mat4 world = scene->GetWorldTransform(owner);
		const auto& tc = owner.GetComponent<TransformComponent>();
		inst.Object.Location = tc.Translation;
		inst.Object.Euler = tc.Rotation;
		inst.Object.Scale = tc.Scale;
		inst.Object.Mode = Anim::RotationMode::XYZ;
		inst.ParentMatrix = world * glm::inverse(inst.Object.Matrix());
		inst.HasParent = owner.HasComponent<RelationshipComponent>() && owner.GetComponent<RelationshipComponent>().HasParent();

		// Other entities by UUID: their world matrix, or one of their rig's bones
		auto findEntity = [scene](const std::string& id) -> Entity {
			const UUID uuid = ParseUUID(id);
			return uint64_t(uuid) ? scene->GetEntityByUUID(uuid) : Entity{};
		};
		inst.ExternalTransform = [scene, findEntity](const std::string& object, const std::string& bone, Anim::DriverTargetInfo& info) -> bool {
			Entity target = findEntity(object);
			if (!target) return false;
			const glm::mat4 targetWorld = scene->GetWorldTransform(target);
			if (!bone.empty() && target.HasComponent<RigComponent>()) {
				auto& other = target.GetComponent<RigComponent>();
				if (!other.Instance || !other.Instance->Arm) return false;
				const int b = other.Instance->Arm->Find(bone);
				if (b < 0) return false;
				info = Anim::DriverInfoForBone(*other.Instance->Arm, other.Instance->PoseData, targetWorld, b);
				return true;
			}
			const auto& t = target.GetComponent<TransformComponent>();
			Anim::ObjectTransform ot;
			ot.Location = t.Translation; ot.Euler = t.Rotation; ot.Scale = t.Scale; ot.Mode = Anim::RotationMode::XYZ;
			const bool hasParent = target.HasComponent<RelationshipComponent>() && target.GetComponent<RelationshipComponent>().HasParent();
			const glm::mat4 parent = targetWorld * glm::inverse(ot.Matrix());
			info = Anim::DriverInfoForObject(ot, targetWorld, Anim::ObjectLocalSpace(ot, targetWorld, hasParent ? &parent : nullptr));
			return true;
		};
		inst.ExternalProperty = [findEntity](const std::string& object, const std::string& path, float& value) -> bool {
			Entity target = findEntity(object);
			if (!target) return false;
			const Anim::PropertyPath p = Anim::PropertyPath::Parse(path);
			if (!p.Valid()) return false;
			if (target.HasComponent<RigComponent>()) {
				auto& other = target.GetComponent<RigComponent>();
				if (other.Instance) {
					const float* v = other.Instance->State().Resolve(p, p.Index >= 0 ? p.Index : 0);
					if (v) { value = *v; return true; }
				}
			}
			auto& t = target.GetComponent<TransformComponent>();
			Anim::ObjectTransform ot;
			ot.Location = t.Translation; ot.Euler = t.Rotation; ot.Scale = t.Scale;
			Anim::AnimState state{ nullptr, nullptr, &ot, nullptr };
			const float* v = state.Resolve(p, p.Index >= 0 ? p.Index : 0);
			if (!v) return false;
			value = *v;
			return true;
		};
		inst.ExternalConstraintTarget = [scene, findEntity](const Anim::ConstraintTarget& t, glm::mat4& out) -> bool {
			Entity target = scene->GetEntityByUUID(UUID(t.Entity));
			if (!target) return false;
			out = scene->GetWorldTransform(target);
			if (!t.BoneName.empty() && target.HasComponent<RigComponent>()) {
				auto& other = target.GetComponent<RigComponent>();
				if (!other.Instance || !other.Instance->Arm) return false;
				const int b = other.Instance->Arm->Find(t.BoneName);
				if (b < 0) return false;
				const Anim::PoseChannel& ch = other.Instance->PoseData.Channels[b];
				glm::mat4 m = ch.PoseMatrix;
				if (t.HeadTail > 0.0f) m[3] = glm::vec4(glm::mix(ch.PoseHead, ch.PoseTail, t.HeadTail), 1.0f);
				out = out * m;
			}
			return true;
		};

		rig.Bridge->PoseFromNodes(skeleton, pose, inst.PoseData);
		inst.Evaluate(time * rig.FrameRate);

		std::vector<glm::mat4> model;
		rig.Bridge->NodesFromPose(inst.PoseData, model);
		AnimationSampler::LocalFromModelSpace(skeleton, model, pose);
	}

} // namespace Lunex
