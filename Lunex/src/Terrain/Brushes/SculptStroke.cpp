#include "stpch.h"
#include "SculptStroke.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Terrain {

	namespace {
		constexpr int kMostDabs = 64;   // of one move: more is a jump across the terrain

		float SampleGrid(const Heightfield& h, const std::vector<float>& values, const glm::vec2& xz) {
			const int n = static_cast<int>(h.GetResolution());
			const glm::vec2 s = glm::clamp(h.LocalToSample(xz), glm::vec2(0.0f), glm::vec2(static_cast<float>(n - 1)));
			const int x = std::min(static_cast<int>(s.x), n - 2), z = std::min(static_cast<int>(s.y), n - 2);
			const float u = s.x - x, v = s.y - z;
			return glm::mix(glm::mix(values[h.Index(x, z)], values[h.Index(x + 1, z)], u), glm::mix(values[h.Index(x, z + 1)], values[h.Index(x + 1, z + 1)], u), v);
		}
	}

	glm::vec2 SculptSymmetry::Copy(const glm::vec2& p, int i) const {
		glm::vec2 q = p;
		if (MirrorX) { if (i & 1) q.x = -q.x; i >>= 1; }
		if (MirrorZ) { if (i & 1) q.y = -q.y; i >>= 1; }
		if (i == 0) return q;
		const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(std::max(Radial, 1)), c = std::cos(a), s = std::sin(a);
		return { q.x * c - q.y * s, q.x * s + q.y * c };
	}

	bool SculptStroke::Begin(const SculptTarget& on, const BrushSettings& settings, const SculptSymmetry& symmetry, const glm::vec2& at, bool invert, float pressure) {
		m_Active = false;
		const bool heights = settings.Type != BrushType::Mask;
		m_Problem = heights ? on.Layers.Problem() : nullptr;
		if (!m_Problem && settings.Type == BrushType::Restore && (!on.Stored || on.Stored->size() != on.Heights.GetHeights().size()))
			m_Problem = "There is no stored shape to go back to";
		if (m_Problem) return false;
		m_Settings = settings;
		m_Symmetry = symmetry;
		m_Invert = invert;
		m_From = m_Last = at;
		m_Changed = m_Shape = {};
		m_Before = on.Heights.GetHeights();
		m_HadMask = !on.Mask.IsEmpty();
		m_MaskBefore = heights ? std::vector<float>() : on.Mask.Values();
		if (settings.Type == BrushType::Layer) m_Cover.assign(m_Before.size(), 0.0f);
		else m_Cover.clear();
		m_Active = true;
		const BrushInfo& info = Brushes::Info(settings.Type);
		if (info.Stroke == StrokeKind::Path && settings.Type != BrushType::Smudge) Dab(on, at, glm::vec2(0.0f), pressure, 0.0f);
		return true;
	}

	void SculptStroke::To(const SculptTarget& on, const glm::vec2& at, float pressure) {
		if (!m_Active || m_Before.size() != on.Heights.GetHeights().size()) return;
		const StrokeKind kind = Brushes::Info(m_Settings.Type).Stroke;
		if (kind == StrokeKind::Lift) return;
		if (kind != StrokeKind::Path) {
			// A ramp or a stamp is made again from the ground of before
			PutBack(on, m_Shape);
			m_Shape = {};
			const SampleRect all = m_Changed;
			m_Changed = {};
			Dab(on, at, glm::vec2(0.0f), pressure, 0.0f);
			m_Shape = m_Changed;
			m_Changed.Include(all);
			m_Last = at;
			return;
		}
		const float step = std::max(m_Settings.Spacing, 0.02f) * std::max(m_Settings.Radius, 1e-3f);
		float distance = glm::length(at - m_Last);
		if (distance < step) return;
		const glm::vec2 motion = (at - m_Last) / distance * step;
		for (int i = 0; distance >= step; distance -= step, i++) {
			if (i == kMostDabs) { m_Last = at; return; }
			m_Last += motion;
			Dab(on, m_Last, motion, pressure, 0.0f);
		}
	}

	void SculptStroke::Hold(const SculptTarget& on, float pressure) {
		if (m_Active && Brushes::Info(m_Settings.Type).KeepsWorking) Dab(on, m_Last, glm::vec2(0.0f), pressure, 0.0f);
	}

	void SculptStroke::Lift(const SculptTarget& on, float by) {
		if (m_Active && by != 0.0f) Dab(on, m_From, glm::vec2(0.0f), 1.0f, by);
	}

	void SculptStroke::Dab(const SculptTarget& on, const glm::vec2& at, const glm::vec2& motion, float pressure, float lift) {
		if (m_Before.size() != on.Heights.GetHeights().size()) return;
		const StrokeKind kind = Brushes::Info(m_Settings.Type).Stroke;
		BrushSettings settings = m_Settings;
		if (kind == StrokeKind::Stamp) {
			// As big as it was dragged, turned the way it was dragged
			const glm::vec2 drag = at - m_From;
			settings.Radius = std::max(glm::length(drag), on.Heights.GetSpacing() * 2.0f);
			settings.Texture.Mapping = BrushTextureMapping::Brush;
			if (glm::length(drag) > 1e-4f) settings.Texture.Angle += glm::degrees(std::atan2(drag.y, drag.x));
		}
		const glm::vec2 center = kind == StrokeKind::Stamp ? m_From : at;
		const float lean = settings.Texture.Angle;
		std::vector<glm::vec2> done;
		for (int i = 0; i < m_Symmetry.Count(); i++) {
			BrushDab dab;
			dab.Center = m_Symmetry.Copy(center, i);
			// (on the axis the copies fall on each other: once is enough)
			if (std::any_of(done.begin(), done.end(), [&](const glm::vec2& p) { return glm::length(p - dab.Center) < settings.Radius * 0.02f; })) continue;
			done.push_back(dab.Center);
			dab.From = m_Symmetry.Copy(m_From, i);
			dab.Motion = m_Symmetry.Copy(motion, i);
			dab.Pressure = pressure;
			dab.Invert = m_Invert;
			dab.GrabDelta = lift;
			dab.StrokeHeight = SampleGrid(on.Heights, m_Before, dab.From);
			dab.EndHeight = SampleGrid(on.Heights, m_Before, dab.Center);
			dab.Seed = m_Seed++;
			dab.Mask = on.Mask.Get();
			dab.Start = &m_Before;
			dab.Stored = on.Stored;
			dab.Cover = m_Cover.empty() ? nullptr : &m_Cover;
			if (kind == StrokeKind::Stamp && i > 0) {
				const glm::vec2 turned = m_Symmetry.Copy(glm::vec2(std::cos(glm::radians(lean)), std::sin(glm::radians(lean))), i);
				settings.Texture.Angle = glm::degrees(std::atan2(turned.y, turned.x));
			}
			if (settings.Type == BrushType::Mask) {
				dab.Mask = nullptr;
				m_Changed.Include(Brushes::PaintMask(on.Heights, on.Mask.Edit(on.Heights), settings, dab));
				on.Mask.Touch();
			}
			else m_Changed.Include(Brushes::Apply(on.Heights, settings, dab));
		}
	}

	void SculptStroke::PutBack(const SculptTarget& on, const SampleRect& rect) {
		if (rect.IsEmpty()) return;
		for (int z = rect.Min.y; z <= rect.Max.y; z++)
			for (int x = rect.Min.x; x <= rect.Max.x; x++) on.Heights.Set(x, z, m_Before[on.Heights.Index(x, z)]);
		on.Heights.MarkDirty(rect);
	}

	void SculptStroke::End(const SculptTarget& on) {
		if (!m_Active) return;
		m_Active = false;
		if (m_Settings.Type != BrushType::Mask) on.Layers.Record(on.Heights, m_Before, m_Changed);
		m_Before = {};
		m_MaskBefore = {};
		m_Cover = {};
	}

	void SculptStroke::Cancel(const SculptTarget& on) {
		if (!m_Active) return;
		m_Active = false;
		if (m_Before.size() == on.Heights.GetHeights().size()) {
			if (m_Settings.Type != BrushType::Mask) PutBack(on, m_Changed);
			else if (m_HadMask) on.Mask.Assign(on.Heights, std::move(m_MaskBefore));
			else on.Mask.Clear();
		}
		m_Before = {};
		m_MaskBefore = {};
		m_Cover = {};
	}

	namespace Brushes {

		void ApplyEverywhere(const SculptTarget& on, const BrushSettings& settings, bool invert, int times) {
			if (on.Layers.Problem()) return;
			const std::vector<float> before = on.Heights.GetHeights();
			BrushSettings wide = settings;
			wide.Hardness = 1.0f;
			for (int i = 0; i < times; i++) {
				BrushDab dab;
				dab.Everywhere = true;
				dab.Invert = invert;
				dab.Mask = on.Mask.Get();
				dab.Start = &before;
				dab.Stored = on.Stored;
				dab.Seed = static_cast<uint32_t>(i) * 7919u + 1u;
				Apply(on.Heights, wide, dab);
			}
			on.Layers.Record(on.Heights, before, on.Heights.All());
		}

	}

}
