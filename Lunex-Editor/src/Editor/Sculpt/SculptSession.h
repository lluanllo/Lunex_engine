#pragma once

/**
 * @file SculptSession.h
 * @brief The interaction mode of the viewport (Blender's Object / Sculpt / Pose / Weight Paint Mode, and Hair Comb) and the sculpt
 * brushes: the one in use and the settings of each (every brush keeps its own radius, strength,
 * falloff, texture...). Shared by the viewport (mode selector and brush settings, brush toolbar,
 * texture bar, brush cursor, veil of the mask) and the terrain inspector.
 */

#include "Scene/Entity.h"
#include "Terrain/Brushes/SculptStroke.h"

#include <array>
#include <functional>
#include <string>

namespace Lunex {

	enum class InteractionMode { Object = 0, Sculpt, Pose, WeightPaint, EditArmature, Scatter, HairComb, Count };

	class SculptSession {
	public:
		static SculptSession& Get();

		InteractionMode GetMode() const { return m_Mode; }
		bool IsSculpting() const { return m_Mode == InteractionMode::Sculpt; }
		bool IsPosing() const { return m_Mode == InteractionMode::Pose; }
		bool IsWeightPainting() const { return m_Mode == InteractionMode::WeightPaint; }
		bool IsScattering() const { return m_Mode == InteractionMode::Scatter; }
		bool IsHairCombing() const { return m_Mode == InteractionMode::HairComb; }
		// Sculpt only on a terrain, Pose only on a skinned model with an Animator, Weight Paint on a skinned
		// model, Hair Comb on hair that grows on a mesh (else it stays in Object mode)
		void SetMode(InteractionMode mode, Entity active);
		// The mode holds while the scene is edited and the active entity can still be sculpted / posed
		void Validate(bool editing, Entity active);
		static bool CanEnter(InteractionMode mode, Entity entity);

		// Paints that vertex group of a mesh (made when it has none of that name, every vertex with `fresh`), for what uses
		// it: FinishPainting goes back to `user`
		void PaintGroup(Entity mesh, const std::string& group, float fresh, Entity user);
		void FinishPainting();
		std::function<void(Entity)> OnSelect;   // (of the editor: selects it)

		Terrain::BrushType GetBrushType() const { return m_Current; }
		void SelectBrush(Terrain::BrushType type) { m_Current = type; m_Preset = -1; }
		// The Mask brush, or back to the one there was before
		void SwitchToMask();
		// A ready-made brush (Brushes::Presets); -1 none
		void UsePreset(int index, float terrainSize);   // sizes for that ground (m)
		int GetPreset() const { return m_Preset; }
		Terrain::BrushSettings& GetBrush() { return Settings(m_Current); }
		Terrain::BrushSettings& Settings(Terrain::BrushType type) { return m_Brushes[static_cast<size_t>(type)]; }

		// Copies of every stroke
		Terrain::SculptSymmetry Symmetry;
		// The brush follows the mouse on a string this long (in radii): long, calm lines
		bool Steady = false;
		float SteadyLength = 0.5f;
		bool ShowMask = true;

		// The shape the Restore brush goes back to: that of the terrain when it was last kept, or when Sculpt mode began
		void KeepShape(Entity terrain);
		const std::vector<float>* StoredShape(Entity terrain) const;

		static bool CanSculpt(Entity entity);

	private:
		SculptSession();

		InteractionMode m_Mode = InteractionMode::Object;
		Entity m_PaintsFor;
		Terrain::BrushType m_Current = Terrain::BrushType::Draw, m_BeforeMask = Terrain::BrushType::Draw;
		int m_Preset = -1;
		std::vector<float> m_Stored;
		uint64_t m_StoredOf = 0;
		std::array<Terrain::BrushSettings, static_cast<size_t>(Terrain::BrushType::Count)> m_Brushes;
	};

}
