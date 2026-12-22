#include "stpch.h"
#include "SculptSession.h"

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
	}

	bool SculptSession::CanSculpt(Entity entity) {
		return entity && entity.HasComponent<TerrainComponent>();
	}

	bool SculptSession::CanEnter(InteractionMode mode, Entity entity) {
		switch (mode) {
			case InteractionMode::Sculpt: return CanSculpt(entity);
			case InteractionMode::Pose: return PoseSession::CanPose(entity);
			case InteractionMode::WeightPaint: return WeightPaintSession::CanPaint(entity);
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
		m_Mode = mode;
	}

	void SculptSession::Validate(bool editing, Entity active) {
		if (m_Mode == InteractionMode::Object) return;
		if (!editing || !CanEnter(m_Mode, active)) { SetMode(InteractionMode::Object, active); return; }
		// Pose mode follows the active entity (another rigged model picked in the hierarchy)
		if (m_Mode == InteractionMode::Pose && PoseSession::Get().GetEntity() != active) PoseSession::Get().Begin(active);
		if (m_Mode == InteractionMode::WeightPaint && WeightPaintSession::Get().GetEntity() != active) WeightPaintSession::Get().Begin(active);
	}

}
