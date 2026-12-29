#include "stpch.h"
#include "DecalSystem.h"

#include "Assets/Materials/MaterialRegistry.h"
#include "Project/Project.h"
#include "Renderer/Decals/DecalList.h"
#include "Resources/Render/MaterialInstance.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <algorithm>

namespace Lunex {

	namespace {
		Ref<MaterialInstance> LoadMaterial(const std::string& path) {
			if (path.empty()) return nullptr;
			const std::filesystem::path file = Project::ResolveAssetPath(path);
			if (!std::filesystem::exists(file)) { LNX_LOG_WARN("Decal: there is no material {0}", path); return nullptr; }
			return MaterialInstance::Create(MaterialRegistry::Get().LoadMaterial(file));   // (the one its editor changes)
		}
	}

	void DecalSystem::OnRuntimeStop() {
		m_Marks.clear();
		m_Materials.clear();
	}

	void DecalSystem::OnUpdate(Timestep ts, SceneMode mode) {
		if (!m_Context || !m_Context->Registry) return;
		// A file that was written again has another asset
		if (mode == SceneMode::Edit && (m_SinceLook += ts) > 0.5f) {
			m_SinceLook = 0.0f;
			for (auto& [path, material] : m_Materials) {
				if (path.empty()) continue;
				const Ref<MaterialAsset> now = MaterialRegistry::Get().GetMaterialByPath(Project::ResolveAssetPath(path));
				if (now && (!material || material->GetBaseAsset() != now)) {
					material = MaterialInstance::Create(now);
					for (auto [id, decal] : m_Context->Registry->view<DecalComponent>().each()) if (decal.Material == path) decal.RuntimeMaterial = material;
				}
			}
		}
		for (auto [id, decal] : m_Context->Registry->view<DecalComponent>().each()) {
			if (decal.LoadedMaterial == decal.Material) continue;
			decal.LoadedMaterial = decal.Material;
			decal.RuntimeMaterial = MaterialOf(decal.Material);
		}
		if (m_Marks.empty() || mode == SceneMode::Edit) return;
		const float dt = ts;
		for (Mark& mark : m_Marks) mark.Age += dt;
		std::erase_if(m_Marks, [&](const Mark& mark) {
			return (mark.Life > 0.0f && mark.Age >= mark.Life) || (mark.On != entt::null && !m_Context->Registry->valid(mark.On));
		});
	}

	Ref<MaterialInstance> DecalSystem::MaterialOf(const std::string& path) {
		auto [material, added] = m_Materials.try_emplace(path);
		if (added) material->second = LoadMaterial(path);
		return material->second;
	}

	uint32_t DecalSystem::Spawn(const Request& request) {
		if (!m_Context || !m_Context->OwningScene) return 0;
		const Ref<MaterialInstance> material = MaterialOf(request.Material);
		if (!material) return 0;
		Mark mark;
		mark.Local = DecalList::OnSurface(request.Point, request.Normal, glm::max(request.Size, glm::vec3(1e-3f)), request.Turn);
		if (request.On != entt::null && m_Context->Registry->valid(request.On)) {
			mark.On = request.On;
			mark.Local = glm::inverse(m_Context->OwningScene->GetWorldTransform(Entity{ request.On, m_Context->OwningScene })) * mark.Local;
		}
		mark.Material = material;
		mark.Tint = request.Tint;
		mark.Life = request.Life;
		mark.FadeOut = request.Life > 0.0f ? glm::min(request.FadeOut, request.Life) : request.FadeOut;
		mark.Order = request.Order;
		mark.Id = ++m_LastId;
		if (m_Marks.size() >= kMostMarks) m_Marks.erase(m_Marks.begin());
		m_Marks.push_back(std::move(mark));
		return m_LastId;
	}

	void DecalSystem::Remove(uint32_t id) {
		std::erase_if(m_Marks, [&](const Mark& mark) { return mark.Id == id; });
	}

	bool DecalSystem::WorldOf(const Mark& mark, glm::mat4& world) const {
		if (mark.On == entt::null) { world = mark.Local; return true; }
		if (!m_Context || !m_Context->Registry->valid(mark.On) || m_Context->OwningScene->IsHidden(mark.On)) return false;
		world = m_Context->OwningScene->GetWorldTransform(Entity{ mark.On, m_Context->OwningScene }) * mark.Local;
		return true;
	}

}
