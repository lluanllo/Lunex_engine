#include "stpch.h"
#include "WeightPaintSession.h"

#include "Animation/Skin/VertexGroups.h"

#include "Animation/Rig/BoneNames.h"
#include "Animation/Skin/SkinBinding.h"
#include "Resources/Mesh/Mesh.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace Lunex {

	namespace {
		constexpr double kCommitInterval = 1.0 / 20.0;   // the meshes take the weights at most this often while painting

		uint64_t StrokeKey(size_t vertex, int group) { return (static_cast<uint64_t>(vertex) << 20) | static_cast<uint64_t>(group & 0xFFFFF); }

		float BlendWeight(WeightBlend mode, float base, float target, float a) {
			float out = base;
			switch (mode) {
				case WeightBlend::Mix:      out = base + (target - base) * a; break;
				case WeightBlend::Add:      out = base + target * a; break;
				case WeightBlend::Subtract: out = base - target * a; break;
				case WeightBlend::Lighten:  out = base < target ? base + (target - base) * a : base; break;
				case WeightBlend::Darken:   out = base > target ? base + (target - base) * a : base; break;
				case WeightBlend::Multiply: out = base + (base * target - base) * a; break;
				default: break;
			}
			return std::clamp(out, 0.0f, 1.0f);
		}

		bool RayTriangle(const glm::vec3& o, const glm::vec3& d, const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, float& t, glm::vec3& bary) {
			const glm::vec3 e1 = p1 - p0, e2 = p2 - p0;
			const glm::vec3 h = glm::cross(d, e2);
			const float det = glm::dot(e1, h);
			if (std::abs(det) < 1e-12f) return false;
			const float f = 1.0f / det;
			const glm::vec3 s = o - p0;
			const float u = f * glm::dot(s, h);
			if (u < 0.0f || u > 1.0f) return false;
			const glm::vec3 q = glm::cross(s, e1);
			const float v = f * glm::dot(d, q);
			if (v < 0.0f || u + v > 1.0f) return false;
			t = f * glm::dot(e2, q);
			bary = glm::vec3(1.0f - u - v, u, v);
			return t > 0.0f;
		}
	}

	WeightPaintSession& WeightPaintSession::Get() {
		static WeightPaintSession session;
		return session;
	}

	bool WeightPaintSession::CanPaint(Entity entity) {
		if (!entity || !entity.HasComponent<MeshComponent>()) return false;
		const auto& mesh = entity.GetComponent<MeshComponent>();
		if (!mesh.MeshModel) return false;
		if (!mesh.MeshModel->IsSkinned()) {
			// (what these show is made again and again: nothing painted on it would stay)
			if (mesh.Generated || entity.HasComponent<TerrainComponent>() || entity.HasComponent<NatureComponent>() || entity.HasComponent<HairComponent>()) return false;
			if (entity.HasComponent<ClothComponent>() && entity.GetComponent<ClothComponent>().GenerateGrid) return false;
			const auto& meshes = mesh.MeshModel->GetMeshes();
			if (meshes.empty() || meshes.front()->GetVertices().empty()) return false;
		}
		if (entity.HasComponent<SkinWeightsComponent>()) {
			const Anim::SkinWeights& weights = entity.GetComponent<SkinWeightsComponent>().Weights;
			if (!weights.Meshes.empty() && !Anim::Fits(weights, *mesh.MeshModel)) return false;   // made for another mesh
		}
		return true;
	}

	std::shared_ptr<const std::vector<std::pair<uint64_t, std::vector<float>>>> WeightPaintSession::StaticValues() const {
		const SkinWeightsComponent* skin = Weights();
		if (!skin || !m_Model || m_Model->IsSkinned()) return nullptr;
		auto out = std::make_shared<std::vector<std::pair<uint64_t, std::vector<float>>>>();
		const std::string group = GroupName(skin->ActiveGroup);
		const auto& meshes = m_Model->GetMeshes();
		for (size_t m = 0; m < meshes.size(); m++) {
			const size_t count = meshes[m]->GetVertices().size();
			out->emplace_back(meshes[m]->GetUniqueID(), group.empty() ? std::vector<float>(count, 0.0f) : Anim::GroupValues(skin->Weights, m, group, false, count));
		}
		return out;
	}

	// ============================================================================
	// SESSION
	// ============================================================================

	bool WeightPaintSession::MakeGroup(Entity entity, const std::string& group, float fresh) {
		if (group.empty() || !CanPaint(entity)) return false;
		if (!entity.HasComponent<SkinWeightsComponent>()) entity.AddComponent<SkinWeightsComponent>();
		auto& skin = entity.GetComponent<SkinWeightsComponent>();
		const auto& model = entity.GetComponent<MeshComponent>().MeshModel;
		if (model->IsSkinned() && skin.Weights.Groups.empty() && skin.Weights.Meshes.empty()) {
			skin.Weights = Anim::ReadSkinWeights(*model);
			skin.AppliedModel = model.get();
		}
		Anim::Shape(skin.Weights, Anim::VertexCounts(*model));
		const bool isNew = skin.Weights.FindGroup(group) < 0;
		skin.ActiveGroup = skin.Weights.AddGroup(group);
		skin.Locked.resize(skin.Weights.Groups.size(), 0);
		if (isNew && fresh > 0.0f) {
			Anim::GroupLayer values;
			for (const size_t count : Anim::VertexCounts(*model)) values.emplace_back(count, fresh);
			Anim::WriteGroup(skin.Weights, skin.ActiveGroup, values);
		}
		if (isNew) skin.Changed();
		return true;
	}

	void WeightPaintSession::Begin(Entity entity) {
		if (m_Entity) End();
		if (!CanPaint(entity)) return;
		m_Entity = entity;
		m_PreviousDebugBone = entity.HasComponent<AnimatorComponent>() ? entity.GetComponent<AnimatorComponent>().DebugWeightsBone : -1;
		if (!entity.HasComponent<SkinWeightsComponent>()) entity.AddComponent<SkinWeightsComponent>();
		auto& skin = entity.GetComponent<SkinWeightsComponent>();
		const auto& model = entity.GetComponent<MeshComponent>().MeshModel;
		if (!model->IsSkinned()) {
			Anim::Shape(skin.Weights, Anim::VertexCounts(*model));
			if (skin.Weights.Groups.empty()) {
				skin.ActiveGroup = skin.Weights.AddGroup("Group");
				skin.Locked.assign(1, 0);
				skin.Changed();
			}
		}
		else if (skin.Weights.Groups.empty() && skin.Weights.Meshes.empty()) {
			// Right away (not on the system's next update): the groups are listed on entering
			skin.Weights = Anim::ReadSkinWeights(*model);
			skin.Locked.assign(skin.Weights.Groups.size(), 0);
			skin.Changed();
			skin.AppliedModel = model.get();
			skin.AppliedRevision = skin.Revision;
		}
		skin.ActiveGroup = std::clamp(skin.ActiveGroup, 0, std::max(0, static_cast<int>(skin.Weights.Groups.size()) - 1));
		m_Model = nullptr;
		m_Stroking = false;
		m_Dirty = false;
		Update();
	}

	void WeightPaintSession::End() {
		if (m_Stroking) EndStroke();
		if (m_Entity && m_Entity.GetScene() && m_Entity.GetScene()->IsEntityValid(m_Entity)) {
			Commit(true);
			Entity e = m_Entity;
			if (e.HasComponent<AnimatorComponent>()) e.GetComponent<AnimatorComponent>().DebugWeightsBone = m_PreviousDebugBone;
		}
		m_Entity = {};
		m_Model = nullptr;
		m_World.clear();
		m_Normals.clear();
		m_Neighbors.clear();
		m_Mirror.clear();
		m_LastBones.clear();
		m_StrokeStart.clear();
	}

	SkinWeightsComponent* WeightPaintSession::Weights() const {
		if (!m_Entity || !m_Entity.GetScene() || !m_Entity.GetScene()->IsEntityValid(m_Entity)) return nullptr;
		Entity e = m_Entity;
		return e.HasComponent<SkinWeightsComponent>() ? &e.GetComponent<SkinWeightsComponent>() : nullptr;
	}

	void WeightPaintSession::Rebuild() {
		Entity e = m_Entity;
		const auto& model = e.GetComponent<MeshComponent>().MeshModel;
		m_Model = model.get();
		const auto& meshes = model->GetMeshes();
		m_Neighbors.assign(meshes.size(), {});
		m_Mirror.assign(meshes.size(), {});
		for (size_t m = 0; m < meshes.size(); m++) {
			const auto& vertices = meshes[m]->GetVertices();
			const auto& indices = meshes[m]->GetIndices();
			std::vector<std::set<uint32_t>> ring(vertices.size());
			for (size_t i = 0; i + 2 < indices.size(); i += 3) {
				const uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
				if (a >= vertices.size() || b >= vertices.size() || c >= vertices.size()) continue;
				ring[a].insert(b); ring[a].insert(c);
				ring[b].insert(a); ring[b].insert(c);
				ring[c].insert(a); ring[c].insert(b);
			}
			m_Neighbors[m].resize(vertices.size());
			for (size_t v = 0; v < vertices.size(); v++) m_Neighbors[m][v].assign(ring[v].begin(), ring[v].end());

			// Mirror across the model's X (rest pose), within a hair of the model's size
			std::vector<glm::vec3> positions;
			positions.reserve(vertices.size());
			glm::vec3 lo(1e30f), hi(-1e30f);
			for (const Vertex& v : vertices) { positions.push_back(v.Position); lo = glm::min(lo, v.Position); hi = glm::max(hi, v.Position); }
			m_Mirror[m] = Anim::BuildMirrorMap(positions, 0, std::max(glm::length(hi - lo) * 1e-4f, 1e-6f));
		}
		m_LastBones.clear();
		m_LastSkin = ~0ull;
	}

	void WeightPaintSession::Update() {
		if (!m_Entity) return;
		if (!m_Entity.GetScene() || !m_Entity.GetScene()->IsEntityValid(m_Entity) || !CanPaint(m_Entity)) { End(); return; }
		Entity e = m_Entity;
		if (!e.HasComponent<SkinWeightsComponent>()) e.AddComponent<SkinWeightsComponent>();   // removed by undo: back (the system fills it)
		const auto& model = e.GetComponent<MeshComponent>().MeshModel;
		if (model.get() != m_Model) Rebuild();
		// (undo can leave no lists; a skinned model's are filled by the AnimationSystem)
		if (auto& skin = e.GetComponent<SkinWeightsComponent>(); !model->IsSkinned() && !skin.Weights.Groups.empty())
			Anim::Shape(skin.Weights, Anim::VertexCounts(*model));

		// The mesh as shown: the Animator's palette (or the rest pose) and the entity's transform
		const std::vector<glm::mat4>* bones = nullptr;
		if (e.HasComponent<AnimatorComponent>() && !e.GetComponent<AnimatorComponent>().BoneMatrices.empty())
			bones = &e.GetComponent<AnimatorComponent>().SkinPalette();
		const glm::mat4 world = e.GetScene()->GetWorldTransform(e);
		uint64_t skinVersion = 0;
		for (const auto& mesh : model->GetMeshes()) skinVersion = skinVersion * 31 + mesh->GetSkinVersion();
		const bool same = world == m_LastWorld && skinVersion == m_LastSkin &&
			(bones ? (m_LastBones.size() == bones->size() && std::equal(m_LastBones.begin(), m_LastBones.end(), bones->begin())) : m_LastBones.empty());
		if (!same) {
			m_LastWorld = world;
			m_LastSkin = skinVersion;
			if (bones) m_LastBones = *bones; else m_LastBones.clear();
			const auto& meshes = model->GetMeshes();
			const bool dual = bones && Anim::IsDualQuat(bones->front());   // Preserve Volume
			m_World.assign(meshes.size(), {});
			m_Normals.assign(meshes.size(), {});
			for (size_t m = 0; m < meshes.size(); m++) {
				const Mesh& mesh = *meshes[m];
				const auto& vertices = mesh.GetVertices();
				m_World[m].resize(vertices.size());
				m_Normals[m].resize(vertices.size());
				const bool skinned = bones && mesh.IsSkinned() && mesh.GetBoneIDs().size() == vertices.size();
				for (size_t v = 0; v < vertices.size(); v++) {
					glm::mat4 skin(0.0f);
					Anim::DualQuatBlend blend;
					float total = 0.0f;
					if (skinned)
						for (int slot = 0; slot < MAX_BONE_INFLUENCES; slot++) {
							float w = 0.0f;
							const int bone = mesh.GetInfluence(v, slot, w);
							if (w <= 0.0f || bone < 0 || bone >= static_cast<int>(bones->size())) continue;
							if (dual) blend.Add((*bones)[static_cast<size_t>(bone)], w);
							else skin += (*bones)[static_cast<size_t>(bone)] * w;
							total += w;
						}
					if (dual && total > 0.0f) skin = blend.Matrix();
					const glm::mat4 m4 = total > 0.0f ? world * skin : world;
					m_World[m][v] = glm::vec3(m4 * glm::vec4(vertices[v].Position, 1.0f));
					const glm::vec3 n = glm::mat3(m4) * vertices[v].Normal;
					const float len = glm::length(n);
					m_Normals[m][v] = len > 1e-12f ? n / len : glm::vec3(0.0f, 1.0f, 0.0f);
				}
			}
		}
		// OpenGL shows weights through the Animator's debug bone (Vulkan through the render view)
		if (e.HasComponent<AnimatorComponent>()) {
			const int bone = ActiveBone();
			e.GetComponent<AnimatorComponent>().DebugWeightsBone = bone >= 0 ? bone : 0x7FFF;
		}
		if (!m_Stroking) Commit(true);
		else Commit(false);
	}

	// ============================================================================
	// GROUPS
	// ============================================================================

	int WeightPaintSession::GetActiveGroup() const {
		const SkinWeightsComponent* skin = Weights();
		return skin ? skin->ActiveGroup : -1;
	}

	void WeightPaintSession::SetActiveGroup(int group) {
		if (SkinWeightsComponent* skin = Weights())
			if (group >= 0 && group < static_cast<int>(skin->Weights.Groups.size())) skin->ActiveGroup = group;
	}

	std::string WeightPaintSession::GroupName(int group) const {
		const SkinWeightsComponent* skin = Weights();
		return skin && group >= 0 && group < static_cast<int>(skin->Weights.Groups.size()) ? skin->Weights.Groups[static_cast<size_t>(group)] : std::string();
	}

	int WeightPaintSession::GroupCount() const {
		const SkinWeightsComponent* skin = Weights();
		return skin ? static_cast<int>(skin->Weights.Groups.size()) : 0;
	}

	int WeightPaintSession::ActiveBone() const {
		if (!m_Entity || !m_Model) return -1;
		const auto skeleton = m_Model->GetSkeleton();
		if (!skeleton) return -1;
		auto it = skeleton->BoneIndexByName.find(GroupName(GetActiveGroup()));
		return it != skeleton->BoneIndexByName.end() ? it->second : -1;
	}

	int WeightPaintSession::MirrorGroup(int group) const {
		SkinWeightsComponent* skin = Weights();
		if (!skin) return -1;
		const std::string name = GroupName(group);
		const std::string other = Anim::MirrorBoneName(name);
		if (other == name) return group;
		return skin->Weights.FindGroup(other);
	}

	// ============================================================================
	// PICKING
	// ============================================================================

	std::optional<WeightPaintSession::Hit> WeightPaintSession::Raycast(const glm::vec3& origin, const glm::vec3& direction) const {
		if (!m_Model) return std::nullopt;
		std::optional<Hit> best;
		const auto& meshes = m_Model->GetMeshes();
		for (size_t m = 0; m < meshes.size() && m < m_World.size(); m++) {
			const auto& indices = meshes[m]->GetIndices();
			const auto& p = m_World[m];
			for (size_t i = 0; i + 2 < indices.size(); i += 3) {
				const uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
				if (a >= p.size() || b >= p.size() || c >= p.size()) continue;
				float t;
				glm::vec3 bary;
				if (!RayTriangle(origin, direction, p[a], p[b], p[c], t, bary)) continue;
				if (best && t >= best->Distance) continue;
				best = Hit{ origin + direction * t, m, static_cast<uint32_t>(i / 3), bary, t };
			}
		}
		return best;
	}

	float WeightPaintSession::WeightAt(const Hit& hit, int group) const {
		const SkinWeightsComponent* skin = Weights();
		if (!skin || !m_Model || hit.Mesh >= m_Model->GetMeshes().size()) return 0.0f;
		const auto& indices = m_Model->GetMeshes()[hit.Mesh]->GetIndices();
		const size_t base = static_cast<size_t>(hit.Triangle) * 3;
		if (base + 2 >= indices.size()) return 0.0f;
		float w = 0.0f;
		for (int k = 0; k < 3; k++) w += hit.Barycentric[k] * skin->Weights.Get(hit.Mesh, indices[base + static_cast<size_t>(k)], group);
		return w;
	}

	int WeightPaintSession::StrongestGroupAt(const Hit& hit) const {
		const SkinWeightsComponent* skin = Weights();
		if (!skin || !m_Model || hit.Mesh >= m_Model->GetMeshes().size()) return -1;
		const auto& indices = m_Model->GetMeshes()[hit.Mesh]->GetIndices();
		const size_t base = static_cast<size_t>(hit.Triangle) * 3;
		if (base + 2 >= indices.size() || !Anim::Fits(skin->Weights, *m_Model)) return -1;
		// The vertex nearest to the point, its largest group
		int corner = 0;
		for (int k = 1; k < 3; k++) if (hit.Barycentric[k] > hit.Barycentric[corner]) corner = k;
		const auto& v = skin->Weights.Meshes[hit.Mesh][indices[base + static_cast<size_t>(corner)]];
		int best = -1;
		float weight = 0.0f;
		for (const auto& i : v) if (i.Weight > weight) { weight = i.Weight; best = i.Group; }
		return best;
	}

	std::vector<WeightPaintSession::BoneLine> WeightPaintSession::BoneLines() const {
		std::vector<BoneLine> lines;
		if (!m_Model || !m_Model->GetSkeleton()) return lines;
		const Skeleton& skeleton = *m_Model->GetSkeleton();
		for (const Anim::BoneSegment& b : Anim::DeformBones(skeleton)) {
			auto it = skeleton.BoneIndexByName.find(b.Name);
			glm::mat4 pose = it != skeleton.BoneIndexByName.end() && it->second < static_cast<int>(m_LastBones.size())
				? m_LastBones[static_cast<size_t>(it->second)] : glm::mat4(1.0f);
			if (Anim::IsDualQuat(pose)) { Anim::DualQuatBlend one; one.Add(pose, 1.0f); pose = one.Matrix(); }
			const glm::mat4 m = m_LastWorld * pose;
			lines.push_back({ b.Name, glm::vec3(m * glm::vec4(b.Head, 1.0f)), glm::vec3(m * glm::vec4(b.Tail, 1.0f)) });
		}
		return lines;
	}

	// ============================================================================
	// STROKES
	// ============================================================================

	float WeightPaintSession::Falloff(float t) const {
		t = std::clamp(t, 0.0f, 1.0f);
		switch (m_Brush.Falloff) {
			case WeightFalloff::Smooth:   { const float s = 1.0f - t; return s * s * (3.0f - 2.0f * s); }
			case WeightFalloff::Sphere:   return std::sqrt(std::max(0.0f, 1.0f - t * t));
			case WeightFalloff::Linear:   return 1.0f - t;
			case WeightFalloff::Sharp:    return (1.0f - t) * (1.0f - t);
			case WeightFalloff::Constant: return 1.0f;
			default: return 1.0f - t;
		}
	}

	void WeightPaintSession::BeginStroke() {
		m_Stroking = true;
		m_StrokeStart.assign(m_World.size(), {});
		// Painting a mesh without groups makes one (Blender)
		if (SkinWeightsComponent* skin = Weights(); skin && m_Model && !m_Model->IsSkinned() && skin->Weights.Groups.empty()) {
			Anim::Shape(skin->Weights, Anim::VertexCounts(*m_Model));
			skin->ActiveGroup = skin->Weights.AddGroup("Group");
			skin->Locked.assign(1, 0);
			skin->Changed();
		}
	}

	void WeightPaintSession::EndStroke() {
		m_Stroking = false;
		m_StrokeStart.clear();
		Commit(true);
	}

	void WeightPaintSession::Changed(size_t mesh, size_t vertex, int group) {
		SkinWeightsComponent* skin = Weights();
		if (!skin) return;
		if (AutoNormalize && m_Model && m_Model->IsSkinned()) {   // (only groups that deform are normalized)
			const std::vector<bool> locks = skin->LockMask();
			skin->Weights.Normalize(mesh, vertex, &locks, group);
		}
		m_Dirty = true;
	}

	void WeightPaintSession::PaintVertex(size_t mesh, size_t vertex, int group, float alpha, bool invert) {
		SkinWeightsComponent* skin = Weights();
		if (!skin || group < 0 || skin->IsLocked(group) || mesh >= m_StrokeStart.size()) return;
		const float current = skin->Weights.Get(mesh, vertex, group);
		auto [it, added] = m_StrokeStart[mesh].try_emplace(StrokeKey(vertex, group), Start{ current, 0.0f });
		float base = current, a = alpha;
		if (!m_Brush.Accumulate) {
			// A stroke goes no further than its strongest dab over this vertex
			it->second.Alpha = std::max(it->second.Alpha, alpha);
			base = it->second.Weight;
			a = it->second.Alpha;
		}
		const WeightBlend mode = invert ? (m_Brush.Blend == WeightBlend::Subtract ? WeightBlend::Add : WeightBlend::Subtract) : m_Brush.Blend;
		const float value = BlendWeight(mode, base, m_Brush.Weight, a);
		if (value == current) return;
		skin->Weights.Set(mesh, vertex, group, value);
		Changed(mesh, vertex, group);
	}

	void WeightPaintSession::Dab(const DabArea& area) {
		SkinWeightsComponent* skin = Weights();
		if (!skin || !m_Model) return;
		const int group = skin->ActiveGroup;
		if (group < 0 || group >= static_cast<int>(skin->Weights.Groups.size()) || skin->IsLocked(group)) return;
		const int mirrorGroup = MirrorX ? MirrorGroup(group) : -1;
		const float radiusPx = std::max(m_Brush.Radius, 1.0f);

		auto toScreen = [&](const glm::vec3& p, glm::vec2& out) {
			const glm::vec4 clip = area.ViewProjection * glm::vec4(p, 1.0f);
			if (clip.w <= 1e-6f) return false;
			const glm::vec2 ndc = glm::vec2(clip) / clip.w;
			out = glm::vec2(area.ViewportMin.x + (ndc.x * 0.5f + 0.5f) * area.ViewportSize.x, area.ViewportMin.y + (0.5f - ndc.y * 0.5f) * area.ViewportSize.y);
			return true;
		};

		// The vertices under the brush and how strongly
		struct Touch { size_t Mesh, Vertex; float Alpha; };
		std::vector<Touch> touched;
		for (size_t m = 0; m < m_World.size(); m++)
			for (size_t v = 0; v < m_World[m].size(); v++) {
				const glm::vec3& p = m_World[m][v];
				float t;
				if (m_Brush.Projected) {
					glm::vec2 s;
					if (!toScreen(p, s)) continue;
					t = glm::length(s - area.Screen) / radiusPx;
				}
				else t = glm::length(p - area.Center) / std::max(area.WorldRadius, 1e-6f);
				if (t >= 1.0f) continue;
				if (m_Brush.FrontFacesOnly) {
					const glm::vec3 toVertex = area.Orthographic ? area.ViewDirection : p - area.CameraPosition;
					if (glm::dot(m_Normals[m][v], toVertex) > 0.0f) continue;
				}
				const float alpha = m_Brush.Strength * Falloff(t);
				if (alpha > 0.0f) touched.push_back({ m, v, alpha });
			}
		if (touched.empty()) return;

		auto weightOf = [&](size_t m, size_t v) { return skin->Weights.Get(m, v, group); };
		auto mirrorOf = [&](size_t m, size_t v) { return m < m_Mirror.size() && v < m_Mirror[m].size() ? m_Mirror[m][v] : -1; };

		// Writes a value (Blur / Average / Smear), mirrored too
		auto write = [&](size_t m, size_t v, int g, float value) {
			if (skin->IsLocked(g)) return;
			value = std::clamp(value, 0.0f, 1.0f);
			if (value == skin->Weights.Get(m, v, g)) return;
			skin->Weights.Set(m, v, g, value);
			Changed(m, v, g);
		};
		auto writeBoth = [&](size_t m, size_t v, float value) {
			write(m, v, group, value);
			if (mirrorGroup >= 0) {
				const int mv = mirrorOf(m, v);
				if (mv >= 0 && !(static_cast<size_t>(mv) == v && mirrorGroup == group)) write(m, static_cast<size_t>(mv), mirrorGroup, value);
			}
		};

		switch (m_Tool) {
			case WeightTool::Draw:
				for (const Touch& t : touched) {
					PaintVertex(t.Mesh, t.Vertex, group, t.Alpha, area.Invert);
					if (mirrorGroup >= 0) {
						const int mv = mirrorOf(t.Mesh, t.Vertex);
						if (mv >= 0 && !(static_cast<size_t>(mv) == t.Vertex && mirrorGroup == group)) PaintVertex(t.Mesh, static_cast<size_t>(mv), mirrorGroup, t.Alpha, area.Invert);
					}
				}
				break;
			case WeightTool::Blur: {
				std::vector<float> next(touched.size());
				for (size_t i = 0; i < touched.size(); i++) {
					const Touch& t = touched[i];
					const auto& ring = m_Neighbors[t.Mesh][t.Vertex];
					float sum = 0.0f;
					for (uint32_t n : ring) sum += weightOf(t.Mesh, n);
					const float avg = ring.empty() ? weightOf(t.Mesh, t.Vertex) : sum / static_cast<float>(ring.size());
					next[i] = weightOf(t.Mesh, t.Vertex) + (avg - weightOf(t.Mesh, t.Vertex)) * t.Alpha;
				}
				for (size_t i = 0; i < touched.size(); i++) writeBoth(touched[i].Mesh, touched[i].Vertex, next[i]);
				break;
			}
			case WeightTool::Average: {
				float sum = 0.0f, total = 0.0f;
				for (const Touch& t : touched) { sum += weightOf(t.Mesh, t.Vertex) * t.Alpha; total += t.Alpha; }
				const float avg = total > 0.0f ? sum / total : 0.0f;
				std::vector<float> next(touched.size());
				for (size_t i = 0; i < touched.size(); i++) next[i] = weightOf(touched[i].Mesh, touched[i].Vertex) + (avg - weightOf(touched[i].Mesh, touched[i].Vertex)) * touched[i].Alpha;
				for (size_t i = 0; i < touched.size(); i++) writeBoth(touched[i].Mesh, touched[i].Vertex, next[i]);
				break;
			}
			case WeightTool::Smear: {
				const float len = glm::length(area.StrokeDirection);
				if (len < 1e-4f) break;
				const glm::vec2 back = -area.StrokeDirection / len;
				std::vector<float> next(touched.size());
				for (size_t i = 0; i < touched.size(); i++) {
					const Touch& t = touched[i];
					// The neighbour behind the motion: its weight is pulled along
					glm::vec2 here;
					next[i] = weightOf(t.Mesh, t.Vertex);
					if (!toScreen(m_World[t.Mesh][t.Vertex], here)) continue;
					float bestDot = 0.3f;
					int from = -1;
					for (uint32_t n : m_Neighbors[t.Mesh][t.Vertex]) {
						glm::vec2 there;
						if (!toScreen(m_World[t.Mesh][n], there)) continue;
						const glm::vec2 d = there - here;
						const float l = glm::length(d);
						if (l < 1e-4f) continue;
						const float dot = glm::dot(d / l, back);
						if (dot > bestDot) { bestDot = dot; from = static_cast<int>(n); }
					}
					if (from >= 0) next[i] += (weightOf(t.Mesh, static_cast<size_t>(from)) - next[i]) * t.Alpha;
				}
				for (size_t i = 0; i < touched.size(); i++) writeBoth(touched[i].Mesh, touched[i].Vertex, next[i]);
				break;
			}
			default:
				break;
		}
	}

	void WeightPaintSession::Gradient(const DabArea& area, const glm::vec2& a, const glm::vec2& b) {
		SkinWeightsComponent* skin = Weights();
		if (!skin || !m_Model || m_StrokeStart.size() != m_World.size()) return;
		const int group = skin->ActiveGroup;
		if (group < 0 || group >= static_cast<int>(skin->Weights.Groups.size()) || skin->IsLocked(group)) return;
		const int mirrorGroup = MirrorX ? MirrorGroup(group) : -1;
		const glm::vec2 ab = b - a;
		const float len2 = glm::dot(ab, ab);
		if (len2 < 4.0f) return;

		// Every vertex (front facing), from its weight when the drag began
		auto apply = [&](size_t m, size_t v, int g, float t) {
			if (skin->IsLocked(g)) return;
			const float current = skin->Weights.Get(m, v, g);
			auto [it, added] = m_StrokeStart[m].try_emplace(StrokeKey(v, g), Start{ current, 0.0f });
			const float target = m_Brush.Weight * (1.0f - std::clamp(t, 0.0f, 1.0f));
			const float value = BlendWeight(m_Brush.Blend, it->second.Weight, target, m_Brush.Strength);
			if (value == current) return;
			skin->Weights.Set(m, v, g, value);
			Changed(m, v, g);
		};
		for (size_t m = 0; m < m_World.size(); m++)
			for (size_t v = 0; v < m_World[m].size(); v++) {
				const glm::vec3& p = m_World[m][v];
				if (m_Brush.FrontFacesOnly) {
					const glm::vec3 toVertex = area.Orthographic ? area.ViewDirection : p - area.CameraPosition;
					if (glm::dot(m_Normals[m][v], toVertex) > 0.0f) continue;
				}
				const glm::vec4 clip = area.ViewProjection * glm::vec4(p, 1.0f);
				if (clip.w <= 1e-6f) continue;
				const glm::vec2 ndc = glm::vec2(clip) / clip.w;
				const glm::vec2 s(area.ViewportMin.x + (ndc.x * 0.5f + 0.5f) * area.ViewportSize.x, area.ViewportMin.y + (0.5f - ndc.y * 0.5f) * area.ViewportSize.y);
				const float t = m_Brush.RadialGradient ? glm::length(s - a) / std::sqrt(len2) : glm::dot(s - a, ab) / len2;
				apply(m, v, group, t);
				if (mirrorGroup >= 0 && m < m_Mirror.size() && v < m_Mirror[m].size() && m_Mirror[m][v] >= 0)
					apply(m, static_cast<size_t>(m_Mirror[m][v]), mirrorGroup, t);
			}
	}

	void WeightPaintSession::Commit(bool force) {
		if (!m_Dirty) return;
		const double now = ImGui::GetTime();
		if (!force && now - m_LastCommit < kCommitInterval) return;
		if (SkinWeightsComponent* skin = Weights()) skin->Changed();
		m_Dirty = false;
		m_LastCommit = now;
	}

}
