#pragma once

/**
 * @file SculptStroke.h
 * @brief One stroke of a sculpt brush, from the button going down to it going up: the dabs along the way, their
 * copies by symmetry, what the brush needs to remember of the ground before it (Layer, Ramp and Stamp work from it),
 * and at the end what the active layer keeps. It knows nothing of the mouse: the editor gives it points of the terrain.
 */

#include "Terrain/Brushes/TerrainBrush.h"
#include "Terrain/TerrainLayers.h"
#include "Terrain/TerrainMask.h"

#include <vector>

namespace Lunex::Terrain {

	struct SculptSymmetry {
		bool MirrorX = false, MirrorZ = false;
		int Radial = 1;     // copies around the middle of the terrain

		int Count() const { return (Radial < 1 ? 1 : Radial) * (MirrorX ? 2 : 1) * (MirrorZ ? 2 : 1); }
		// Copy `i` (0 is the point itself); `direction`: turned, not placed
		glm::vec2 Copy(const glm::vec2& p, int i) const;
	};

	// What a stroke works on: parts of one terrain, looked up again every call (components move in memory)
	struct SculptTarget {
		Heightfield& Heights;
		TerrainMask& Mask;
		TerrainLayers& Layers;
		const std::vector<float>* Stored = nullptr;   // what Restore goes back to
	};

	class SculptStroke {
	public:
		// False when the brush cannot work now (Problem says why)
		bool Begin(const SculptTarget& on, const BrushSettings& settings, const SculptSymmetry& symmetry, const glm::vec2& at, bool invert, float pressure = 1.0f);
		// The brush went to a point: dabs along the way, or the ramp or the stamp up to there
		void To(const SculptTarget& on, const glm::vec2& at, float pressure = 1.0f);
		// It stays where it is and keeps working (erosion, smoothing...)
		void Hold(const SculptTarget& on, float pressure = 1.0f);
		// Grab: the ground where it began goes up by some units
		void Lift(const SculptTarget& on, float by);
		void End(const SculptTarget& on);
		// As if it never happened
		void Cancel(const SculptTarget& on);

		bool IsActive() const { return m_Active; }
		const char* Problem() const { return m_Problem; }
		const glm::vec2& Last() const { return m_Last; }
		const glm::vec2& From() const { return m_From; }
		const BrushSettings& Settings() const { return m_Settings; }

	private:
		void Dab(const SculptTarget& on, const glm::vec2& at, const glm::vec2& motion, float pressure, float lift);
		void PutBack(const SculptTarget& on, const SampleRect& rect);

		BrushSettings m_Settings;
		SculptSymmetry m_Symmetry;
		bool m_Active = false, m_Invert = false;
		const char* m_Problem = nullptr;
		glm::vec2 m_From{ 0.0f }, m_Last{ 0.0f };
		std::vector<float> m_Before;        // the heights when it began
		std::vector<float> m_MaskBefore;
		bool m_HadMask = false;
		std::vector<float> m_Cover;
		SampleRect m_Changed, m_Shape;      // m_Shape: of the last ramp or stamp
		uint32_t m_Seed = 1;
	};

	namespace Brushes {
		// A brush on the whole terrain at once (what the mask leaves): `times` dabs everywhere
		void ApplyEverywhere(const SculptTarget& on, const BrushSettings& settings, bool invert, int times);
	}

}
