#include "stpch.h"
#include "TerrainBrush.h"
#include "BrushKernels.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Terrain {

	namespace {
		struct Entry {
			BrushInfo Info;
			BrushKernels::Kernel Kernel;
		};

		const std::vector<Entry>& Table() {
			using namespace BrushKernels;
			static const std::vector<Entry> table = {
				{ { BrushType::Draw, "Draw", "Raises the ground (Ctrl: lowers it)", true, true }, &Draw },
				{ { BrushType::Smooth, "Smooth", "Softens bumps and edges (Shift with any brush)", false, true }, &Smooth },
				{ { BrushType::Flatten, "Flatten", "Pulls the ground towards its mean height under the brush (Ctrl: away from it)", true, true }, &Flatten },
				{ { BrushType::Level, "Level", "Pulls the ground towards the height where the stroke started: roads, plateaus", false, true }, &Level },
				{ { BrushType::Sharpen, "Sharpen", "Crisper ridges and valleys (Ctrl: smooths)", true, true }, &Sharpen },
				{ { BrushType::Noise, "Noise", "Adds fractal bumps (Ctrl: carves them)", true, true }, &Noise },
				{ { BrushType::Terrace, "Terrace", "Steps of a fixed height, like farmed hillsides", false, true }, &Terrace },
				{ { BrushType::Grab, "Grab", "The ground under the cursor follows the mouse up and down", false, false }, &Grab },
				{ { BrushType::ThermalErosion, "Thermal Erosion", "Material slides down slopes steeper than the talus angle: screes", false, true }, &ThermalErosion },
				{ { BrushType::HydraulicErosion, "Hydraulic Erosion", "Rain drops carve channels and leave sediment in the valleys", false, true }, &HydraulicErosion },
			};
			return table;
		}
	}

	namespace Brushes {

		const std::vector<BrushInfo>& All() {
			static const std::vector<BrushInfo> infos = [] {
				std::vector<BrushInfo> list;
				for (const Entry& e : Table()) list.push_back(e.Info);
				return list;
			}();
			return infos;
		}

		const BrushInfo& Info(BrushType type) {
			for (const Entry& e : Table()) if (e.Info.Type == type) return e.Info;
			return Table().front().Info;
		}

		const char* FalloffName(BrushFalloff falloff) {
			switch (falloff) {
				case BrushFalloff::Smooth: return "Smooth";
				case BrushFalloff::Sphere: return "Sphere";
				case BrushFalloff::Root: return "Root";
				case BrushFalloff::Sharp: return "Sharp";
				case BrushFalloff::Linear: return "Linear";
				case BrushFalloff::Constant: return "Constant";
				default: return "?";
			}
		}

		float FalloffAt(BrushFalloff falloff, float t) {
			t = std::clamp(t, 0.0f, 1.0f);
			switch (falloff) {
				case BrushFalloff::Smooth: return 1.0f - t * t * (3.0f - 2.0f * t);
				case BrushFalloff::Sphere: return std::sqrt(1.0f - t * t);
				case BrushFalloff::Root: return 1.0f - std::sqrt(t);
				case BrushFalloff::Sharp: return (1.0f - t) * (1.0f - t);
				case BrushFalloff::Linear: return 1.0f - t;
				default: return 1.0f;
			}
		}

		SampleRect Apply(Heightfield& heights, const BrushSettings& settings, const BrushDab& dab) {
			const BrushKernels::Footprint footprint = BrushKernels::MakeFootprint(heights, settings, dab);
			if (footprint.Rect.IsEmpty()) return {};
			BrushKernels::Kernel kernel = Table().front().Kernel;
			for (const Entry& e : Table()) if (e.Info.Type == settings.Type) kernel = e.Kernel;
			const SampleRect changed = kernel(heights, footprint, settings, dab);
			if (!changed.IsEmpty()) heights.MarkDirty(changed);
			return changed;
		}

	}

	namespace BrushKernels {

		Footprint MakeFootprint(const Heightfield& heights, const BrushSettings& settings, const BrushDab& dab) {
			Footprint f;
			const float radius = std::max(settings.Radius, 1e-3f);
			const float spacing = heights.GetSpacing();
			const glm::vec2 center = heights.LocalToSample(dab.Center);
			const float r = radius / spacing;
			const int last = static_cast<int>(heights.GetResolution()) - 1;
			f.Rect.Min = glm::max(glm::ivec2(glm::floor(center - r)), glm::ivec2(0));
			f.Rect.Max = glm::min(glm::ivec2(glm::ceil(center + r)), glm::ivec2(last));
			if (f.Rect.IsEmpty()) return f;
			const std::shared_ptr<const BrushTextures::Sampler> texture = BrushTextures::Prepare(settings.Texture);
			f.Width = f.Rect.Max.x - f.Rect.Min.x + 1;
			f.Weights.assign(static_cast<size_t>(f.Width) * (f.Rect.Max.y - f.Rect.Min.y + 1), 0.0f);
			for (int z = f.Rect.Min.y; z <= f.Rect.Max.y; z++)
				for (int x = f.Rect.Min.x; x <= f.Rect.Max.x; x++) {
					const float d = glm::length(glm::vec2(x, z) - center) / r;
					if (d >= 1.0f) continue;
					float w = Brushes::FalloffAt(settings.Falloff, d) * dab.Pressure;
					if (texture) w *= texture->At(heights.SampleToLocal(static_cast<float>(x), static_cast<float>(z)), dab.Center, radius);
					f.Weights[static_cast<size_t>(z - f.Rect.Min.y) * f.Width + (x - f.Rect.Min.x)] = w;
				}
			return f;
		}

		Snapshot Capture(const Heightfield& heights, const SampleRect& rect, int border) {
			Snapshot s;
			s.Rect = rect.Grown(border, static_cast<int>(heights.GetResolution()));
			s.Width = s.Rect.Max.x - s.Rect.Min.x + 1;
			s.Heights.reserve(static_cast<size_t>(s.Width) * (s.Rect.Max.y - s.Rect.Min.y + 1));
			for (int z = s.Rect.Min.y; z <= s.Rect.Max.y; z++)
				for (int x = s.Rect.Min.x; x <= s.Rect.Max.x; x++) s.Heights.push_back(heights.At(x, z));
			return s;
		}

		Snapshot Blurred(const Snapshot& before, int k) {
			Snapshot pass = before, out = before;
			const int depth = before.Rect.Max.y - before.Rect.Min.y + 1;
			auto blur = [k](const std::vector<float>& src, std::vector<float>& dst, int count, int stride, int lines, int lineStride) {
				for (int l = 0; l < lines; l++) {
					const size_t base = static_cast<size_t>(l) * lineStride;
					float sum = 0.0f;
					int lo = 0, hi = -1;   // window [lo, hi]
					for (int i = 0; i < count; i++) {
						while (hi < std::min(i + k, count - 1)) sum += src[base + static_cast<size_t>(++hi) * stride];
						while (lo < i - k) sum -= src[base + static_cast<size_t>(lo++) * stride];
						dst[base + static_cast<size_t>(i) * stride] = sum / static_cast<float>(hi - lo + 1);
					}
				}
			};
			blur(before.Heights, pass.Heights, before.Width, 1, depth, before.Width);   // rows
			blur(pass.Heights, out.Heights, depth, before.Width, before.Width, 1);      // columns
			return out;
		}

		int BlurWidth(const Heightfield& heights, const BrushSettings& settings) {
			return std::clamp(static_cast<int>(settings.Radius / heights.GetSpacing() / 6.0f), 1, 8);
		}

	}

}
