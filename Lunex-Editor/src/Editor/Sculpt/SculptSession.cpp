#include "stpch.h"
#include "SculptSession.h"

#include "Editor/HairComb/HairCombSession.h"
#include "Editor/Pose/PoseSession.h"
#include "Editor/WeightPaint/WeightPaintSession.h"
#include "Scene/Components.h"

namespace Lunex {

	SculptSession& SculptSession::Get() {
		static SculptSession session;
		return session;
	}

	SculptSession::SculptSession() {
		using Terrain::BrushType;
		for (size_t i = 0; i < m_Brushes.size(); i++) m_Brushes[i].Type = static_cast<BrushType>(i);
		// Starting values that suit each brush
		Settings(BrushType::Smooth).Strength = 0.6f;
		Settings(BrushType::Level).Strength = 0.4f;
		Settings(BrushType::Noise).Strength = 0.3f;
		Settings(BrushType::Terrace).Strength = 0.4f;
		Settings(BrushType::Grab).Radius = 12.0f;
		Settings(BrushType::Grab).Falloff = Terrain::BrushFalloff::Smooth;
		Settings(BrushType::ThermalErosion).Strength = 0.7f;
		Settings(BrushType::HydraulicErosion).Strength = 0.8f;
		Settings(BrushType::HydraulicErosion).Radius = 12.0f;
		Settings(BrushType::Clay).Strength = 0.6f;
		Settings(BrushType::Clay).Hardness = 0.4f;
		Settings(BrushType::Layer).Strength = 1.0f;
		Settings(BrushType::Layer).Hardness = 0.7f;
		Settings(BrushType::Crease).Radius = 4.0f;
		Settings(BrushType::Crease).Spacing = 0.1f;
		Settings(BrushType::Pinch).Spacing = 0.1f;
		Settings(BrushType::Polish).Strength = 0.6f;
		Settings(BrushType::Polish).Hardness = 0.4f;
		Settings(BrushType::Smudge).Strength = 0.8f;
		Settings(BrushType::Smudge).Spacing = 0.06f;
		Settings(BrushType::Ramp).Strength = 1.0f;
		Settings(BrushType::Ramp).Radius = 5.0f;
		Settings(BrushType::Ramp).Hardness = 0.6f;
		Settings(BrushType::Stamp).Strength = 1.0f;
		Settings(BrushType::Stamp).Height = 10.0f;
		Settings(BrushType::Mask).Strength = 0.8f;
		Settings(BrushType::Mask).Hardness = 0.5f;
	}

	void SculptSession::SwitchToMask() {
		if (m_Current == Terrain::BrushType::Mask) { m_Current = m_BeforeMask; return; }
		m_BeforeMask = m_Current;
		SelectBrush(Terrain::BrushType::Mask);
	}

	void SculptSession::UsePreset(int index, float terrainSize) {
		const auto& presets = Terrain::Brushes::Presets();
		if (index < 0 || index >= static_cast<int>(presets.size())) return;
		Terrain::BrushSettings settings = presets[static_cast<size_t>(index)].Settings;
		// They are made for 200 m: smaller on a small ground, so that a mountain does not cover it
		const float scale = std::clamp(terrainSize / 200.0f, 0.1f, 4.0f);
		settings.Radius *= scale;
		settings.Height *= scale;
		settings.Texture.TileSize *= scale;
		Settings(settings.Type) = settings;
		m_Current = settings.Type;
		m_Preset = index;
	}

	void SculptSession::KeepShape(Entity terrain) {
		if (!CanSculpt(terrain)) return;
		m_Stored = terrain.GetComponent<TerrainComponent>().Heights.GetHeights();
		m_StoredOf = static_cast<uint64_t>(terrain.GetUUID());
	}

	const std::vector<float>* SculptSession::StoredShape(Entity terrain) const {
		return !m_Stored.empty() && terrain && static_cast<uint64_t>(terrain.GetUUID()) == m_StoredOf ? &m_Stored : nullptr;
	}

	bool SculptSession::CanSculpt(Entity entity) {
		return entity && entity.HasComponent<TerrainComponent>();
	}

	bool SculptSession::CanEnter(InteractionMode mode, Entity entity) {
		switch (mode) {
			case InteractionMode::Sculpt: return CanSculpt(entity);
			case InteractionMode::Pose: return PoseSession::CanPose(entity);
			case InteractionMode::WeightPaint: return WeightPaintSession::CanPaint(entity);
			case InteractionMode::HairComb: return HairCombSession::CanComb(entity);
			case InteractionMode::EditArmature: return entity && entity.HasComponent<ArmatureComponent>() && !entity.GetComponent<ArmatureComponent>().Bones.empty();
			default: return true;
		}
	}

	void SculptSession::SetMode(InteractionMode mode, Entity active) {
		if (!CanEnter(mode, active)) mode = InteractionMode::Object;
		PoseSession& pose = PoseSession::Get();
		if (mode == InteractionMode::Pose) { if (pose.GetEntity() != active) pose.Begin(active); }
		else if (pose.IsActive()) pose.End();
		WeightPaintSession& weights = WeightPaintSession::Get();
		if (mode == InteractionMode::WeightPaint) { if (weights.GetEntity() != active) weights.Begin(active); }
		else if (weights.IsActive()) weights.End();
		HairCombSession& comb = HairCombSession::Get();
		if (mode == InteractionMode::HairComb) { if (comb.GetEntity() != active) comb.Begin(active); }
		else if (comb.IsActive()) comb.End();
		if (mode == InteractionMode::Sculpt && !StoredShape(active)) KeepShape(active);
		if (mode != InteractionMode::WeightPaint) m_PaintsFor = {};
		m_Mode = mode;
	}

	void SculptSession::PaintGroup(Entity mesh, const std::string& group, float fresh, Entity user) {
		const bool isNew = !mesh.HasComponent<SkinWeightsComponent>() || mesh.GetComponent<SkinWeightsComponent>().Weights.FindGroup(group) < 0;
		if (!WeightPaintSession::MakeGroup(mesh, group, fresh)) return;
		// (a new one that is full is painted by taking away: the first stroke has to do something)
		if (isNew) WeightPaintSession::Get().Brush().Weight = fresh > 0.5f ? 0.0f : 1.0f;
		if (OnSelect) OnSelect(mesh);
		SetMode(InteractionMode::WeightPaint, mesh);
		m_PaintsFor = user;
	}

	void SculptSession::FinishPainting() {
		const Entity user = m_PaintsFor, mesh = WeightPaintSession::Get().GetEntity();
		SetMode(InteractionMode::Object, mesh);
		if (user && user != mesh && OnSelect) OnSelect(user);
	}

	void SculptSession::Validate(bool editing, Entity active) {
		if (m_Mode == InteractionMode::Object) return;
		if (!editing || !CanEnter(m_Mode, active)) { SetMode(InteractionMode::Object, active); return; }
		if (m_Mode == InteractionMode::Sculpt && !StoredShape(active)) KeepShape(active);
		// Pose mode follows the active entity (another rigged model picked in the hierarchy)
		if (m_Mode == InteractionMode::Pose && PoseSession::Get().GetEntity() != active) PoseSession::Get().Begin(active);
		if (m_Mode == InteractionMode::WeightPaint && WeightPaintSession::Get().GetEntity() != active) WeightPaintSession::Get().Begin(active);
		if (m_Mode == InteractionMode::HairComb && HairCombSession::Get().GetEntity() != active) HairCombSession::Get().Begin(active);
	}

}
