#include "stpch.h"
#include "HairCombSession.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/HairSystem.h"

namespace Lunex {

	HairCombSession& HairCombSession::Get() {
		static HairCombSession session;
		return session;
	}

	bool HairCombSession::CanComb(Entity entity) {
		// (one from a .luhair is combed in the Hair Studio: here it would be lost)
		if (!entity || !entity.HasComponent<HairComponent>() || !entity.GetComponent<HairComponent>().Asset.empty()) return false;
		return HairSystem::SkinOf(entity.GetScene()->GetParent(entity)) != nullptr;
	}

	void HairCombSession::Begin(Entity entity) {
		if (m_Entity) End();
		if (!CanComb(entity)) return;
		m_Entity = entity;
		Sync();
	}

	void HairCombSession::End() {
		m_Stroking = false;
		m_Entity = {};
		m_Groom = {};
		m_Lengths.clear();
		m_Style = {};
		m_Skin = {};
		m_Model = nullptr;
	}

	void HairCombSession::Update() {
		if (!m_Entity) return;
		if (!m_Entity.GetScene() || !m_Entity.GetScene()->IsEntityValid(m_Entity) || !CanComb(m_Entity)) { End(); return; }
		Sync();
	}

	void HairCombSession::Sync() {
		Entity entity = m_Entity;
		Entity host = entity.GetScene()->GetParent(entity);
		const Nature::HairStyle& style = entity.GetComponent<HairComponent>().Style;
		const Ref<Model> model = HairSystem::SkinOf(host);
		const uint64_t weights = host.HasComponent<SkinWeightsComponent>() ? host.GetComponent<SkinWeightsComponent>().Revision : 0;
		const glm::mat4 hostWorld = entity.GetScene()->GetWorldTransform(host);
		const bool skinChanged = model != m_Model || weights != m_Weights || hostWorld != m_HostWorld ||
			style.DensityGroup != m_Style.DensityGroup || style.DensityInvert != m_Style.DensityInvert ||
			style.LengthGroup != m_Style.LengthGroup || style.LengthInvert != m_Style.LengthInvert;
		if (!skinChanged && style == m_Style) return;

		if (skinChanged) {
			HairSystem::SkinFor(entity, m_Skin);
			m_Outside = Nature::HairOutside(Nature::SeatsOf(m_Skin, 4000), 0.0015f * m_Skin.Meter);
			m_Model = model;
			m_Weights = weights;
			m_HostWorld = hostWorld;
		}
		if (!style.Groom) m_Groom = Nature::MakeGroom(style, m_Skin);
		else if (style.Groom != m_Style.Groom) m_Groom = *style.Groom;
		m_Lengths = Nature::LengthsOf(m_Groom, style, m_Skin);
		m_Style = style;
	}

	glm::mat4 HairCombSession::World() const {
		Entity entity = m_Entity;
		return entity.GetScene()->GetWorldTransform(entity);
	}

	bool HairCombSession::Dab(Nature::HairStroke stroke, const std::function<bool(const Nature::HairGuide&)>& takes) {
		Nature::HairGroom part;
		std::vector<size_t> ids;
		stroke.Lengths.clear();
		for (size_t g = 0; g < m_Groom.Guides.size(); g++) {
			if (!takes(m_Groom.Guides[g])) continue;
			ids.push_back(g);
			part.Guides.push_back(m_Groom.Guides[g]);
			stroke.Lengths.push_back(m_Lengths[g]);
		}
		if (m_Outside) stroke.Outside = std::cref(m_Outside);
		if (!Nature::Brush(part, stroke)) return false;
		for (size_t i = 0; i < ids.size(); i++) m_Groom.Guides[ids[i]] = part.Guides[i];
		return true;
	}

	void HairCombSession::Publish() {
		if (!m_Entity) return;
		Entity entity = m_Entity;
		m_Style.Groom = std::make_shared<const Nature::HairGroom>(m_Groom);
		entity.GetComponent<HairComponent>().Style.Groom = m_Style.Groom;
	}

	void HairCombSession::Reset() {
		if (!m_Entity) return;
		Entity entity = m_Entity;
		entity.GetComponent<HairComponent>().Style.Groom.reset();
		Sync();
	}

}
