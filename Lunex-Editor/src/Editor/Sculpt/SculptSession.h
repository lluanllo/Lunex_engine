#pragma once

/**
 * @file SculptSession.h
 * @brief The interaction mode of the viewport (Blender's Object / Sculpt Mode) and the sculpt
 * brushes: the one in use and the settings of each (every brush keeps its own radius, strength,
 * falloff, texture...). Shared by the viewport (mode selector and brush settings, brush toolbar,
 * texture bar, brush cursor) and the terrain inspector.
 */

#include "Scene/Entity.h"
#include "Terrain/Brushes/TerrainBrush.h"

#include <array>

namespace Lunex {

	enum class InteractionMode { Object = 0, Sculpt };

	class SculptSession {
	public:
		static SculptSession& Get();

		InteractionMode GetMode() const { return m_Mode; }
		bool IsSculpting() const { return m_Mode == InteractionMode::Sculpt; }
		// Sculpt only on an entity that can be sculpted (else it stays in Object mode)
		void SetMode(InteractionMode mode, Entity active);
		// The mode holds while the scene is edited and the active entity has a terrain
		void Validate(bool editing, Entity active);

		Terrain::BrushType GetBrushType() const { return m_Current; }
		void SelectBrush(Terrain::BrushType type) { m_Current = type; }
		Terrain::BrushSettings& GetBrush() { return Settings(m_Current); }
		Terrain::BrushSettings& Settings(Terrain::BrushType type) { return m_Brushes[static_cast<size_t>(type)]; }

		static bool CanSculpt(Entity entity);

	private:
		SculptSession();

		InteractionMode m_Mode = InteractionMode::Object;
		Terrain::BrushType m_Current = Terrain::BrushType::Draw;
		std::array<Terrain::BrushSettings, static_cast<size_t>(Terrain::BrushType::Count)> m_Brushes;
	};

}
