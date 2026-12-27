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
				{ { BrushType::Draw, "Draw", "Raises the ground", BrushGroup::Sculpt, true, StrokeKind::Path, false }, &Draw },
				{ { BrushType::Clay, "Clay", "Builds up in flat strips: hollows fill first", BrushGroup::Sculpt, true, StrokeKind::Path, false }, &Clay },
				{ { BrushType::Layer, "Layer", "One even thickness, however often the stroke goes over", BrushGroup::Sculpt, true, StrokeKind::Path, false }, &Layer },
				{ { BrushType::Crease, "Crease", "A narrow cut with its sides drawn together: gullies, cracks (inverse: ridges)", BrushGroup::Sculpt, true, StrokeKind::Path, false }, &Crease },
				{ { BrushType::Pinch, "Pinch", "Draws the ground together: sharper ridges (inverse: spreads it)", BrushGroup::Sculpt, true, StrokeKind::Path, false }, &Pinch },
				{ { BrushType::Noise, "Noise", "Adds fractal bumps", BrushGroup::Sculpt, true, StrokeKind::Path, false }, &Noise },
				{ { BrushType::Smooth, "Smooth", "Softens bumps and edges (Ctrl with any brush)", BrushGroup::Surface, false, StrokeKind::Path, true }, &Smooth },
				{ { BrushType::Flatten, "Flatten", "Pulls the ground towards its mean height under the brush (inverse: away from it)", BrushGroup::Surface, true, StrokeKind::Path, true }, &Flatten },
				{ { BrushType::Level, "Level", "Pulls the ground towards the height where the stroke started: roads, plateaus", BrushGroup::Surface, false, StrokeKind::Path, true }, &Level },
				{ { BrushType::Polish, "Polish", "Takes off only what stands out (inverse: fills only what is sunk)", BrushGroup::Surface, true, StrokeKind::Path, true }, &Polish },
				{ { BrushType::Sharpen, "Sharpen", "Crisper ridges and valleys (inverse: smooths)", BrushGroup::Surface, true, StrokeKind::Path, false }, &Sharpen },
				{ { BrushType::Terrace, "Terrace", "Steps of a fixed height, like farmed hillsides", BrushGroup::Surface, false, StrokeKind::Path, true }, &Terrace },
				{ { BrushType::Grab, "Grab", "The ground under the cursor follows the mouse up and down", BrushGroup::Shape, false, StrokeKind::Lift, false }, &Grab },
				{ { BrushType::Smudge, "Smudge", "Drags the ground along the stroke", BrushGroup::Shape, false, StrokeKind::Path, false }, &Smudge },
				{ { BrushType::Ramp, "Ramp", "An even slope: press where it starts, release where it ends", BrushGroup::Shape, false, StrokeKind::Line, false }, &Ramp },
				{ { BrushType::Stamp, "Stamp", "The texture of the brush once: drag its size and its turn", BrushGroup::Shape, true, StrokeKind::Stamp, false }, &Stamp },
				{ { BrushType::Restore, "Restore", "Back to the stored shape, where it is painted", BrushGroup::Shape, false, StrokeKind::Path, true }, &Restore },
				{ { BrushType::ThermalErosion, "Thermal Erosion", "Material slides down slopes steeper than the talus angle: screes", BrushGroup::Erosion, false, StrokeKind::Path, true }, &ThermalErosion },
				{ { BrushType::HydraulicErosion, "Hydraulic Erosion", "Rain drops carve channels and leave sediment in the valleys", BrushGroup::Erosion, false, StrokeKind::Path, true }, &HydraulicErosion },
				{ { BrushType::Mask, "Mask", "Protects the ground from every other brush (inverse: frees it)", BrushGroup::Mask, true, StrokeKind::Path, false }, &Draw },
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

		const char* GroupName(BrushGroup group) {
			switch (group) {
				case BrushGroup::Sculpt: return "Sculpt";
				case BrushGroup::Surface: return "Surface";
				case BrushGroup::Shape: return "Shape";
				case BrushGroup::Erosion: return "Erosion";
				case BrushGroup::Mask: return "Mask";
				default: return "?";
			}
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

		SampleRect PaintMask(const Heightfield& heights, std::vector<float>& mask, const BrushSettings& settings, const BrushDab& dab) {
			if (mask.size() != heights.GetHeights().size()) return {};
			const BrushKernels::Footprint f = BrushKernels::MakeFootprint(heights, settings, dab);
			for (int z = f.Rect.Min.y; z <= f.Rect.Max.y; z++)
				for (int x = f.Rect.Min.x; x <= f.Rect.Max.x; x++) {
					float& v = mask[heights.Index(x, z)];
					v += ((dab.Invert ? 0.0f : 1.0f) - v) * std::min(f.At(x, z) * settings.Strength, 1.0f);
				}
			return f.Rect;
		}

		const std::vector<BrushPreset>& Presets() {
			static const std::vector<BrushPreset> presets = [] {
				const auto make = [](BrushType type, float radius, float strength, BrushFalloff falloff) {
					BrushSettings s;
					s.Type = type; s.Radius = radius; s.Strength = strength; s.Falloff = falloff;
					return s;
				};
				const auto pattern = [](BrushSettings& s, BrushTextureType type, BrushTextureMapping mapping, float scale, float tile) {
					s.Texture.Type = type; s.Texture.Mapping = mapping; s.Texture.Scale = scale; s.Texture.TileSize = tile;
				};
				std::vector<BrushPreset> list;
				BrushSettings s = make(BrushType::Stamp, 20.0f, 1.0f, BrushFalloff::Smooth);
				s.Height = 18.0f;
				pattern(s, BrushTextureType::Noise, BrushTextureMapping::Brush, 1.6f, 20.0f);
				s.Texture.Detail = 7.0f; s.Texture.Roughness = 0.55f; s.Texture.Contrast = 1.7f; s.Texture.Amount = 0.8f;
				list.push_back({ "Mountain", "Drag a mountain as large as you want it", s });
				s = make(BrushType::Stamp, 20.0f, 1.0f, BrushFalloff::Sharp);
				s.Height = 14.0f;
				pattern(s, BrushTextureType::Voronoi, BrushTextureMapping::Brush, 2.2f, 20.0f);
				s.Texture.Amount = 0.7f; s.Texture.Contrast = 1.4f;
				list.push_back({ "Peaks", "Drag a group of sharp peaks", s });
				s = make(BrushType::Crease, 6.0f, 1.0f, BrushFalloff::Smooth);
				pattern(s, BrushTextureType::Noise, BrushTextureMapping::World, 3.0f, 14.0f);
				s.Texture.Amount = 0.5f;
				list.push_back({ "Canyon", "Cuts a rough gorge (inverse: a ridge)", s });
				s = make(BrushType::Draw, 12.0f, 0.4f, BrushFalloff::Smooth);
				pattern(s, BrushTextureType::Noise, BrushTextureMapping::World, 2.0f, 16.0f);
				s.Texture.Detail = 0.6f; s.Texture.Contrast = 1.6f;
				list.push_back({ "Dunes", "Long soft waves", s });
				s = make(BrushType::Clay, 8.0f, 0.7f, BrushFalloff::Sphere);
				pattern(s, BrushTextureType::Voronoi, BrushTextureMapping::World, 5.0f, 12.0f);
				s.Texture.Contrast = 1.5f;
				list.push_back({ "Rocky", "Boulders and outcrops", s });
				s = make(BrushType::Draw, 8.0f, 0.35f, BrushFalloff::Smooth);
				pattern(s, BrushTextureType::Voronoi, BrushTextureMapping::World, 5.0f, 12.0f);
				s.Texture.VoronoiFeature = 1; s.Texture.Contrast = 2.0f;
				list.push_back({ "Cracked", "Dry plates with cracks between them", s });
				s = make(BrushType::Level, 5.0f, 0.6f, BrushFalloff::Smooth);
				s.Hardness = 0.55f;
				list.push_back({ "Road", "A level path at the height where it starts", s });
				s = make(BrushType::HydraulicErosion, 14.0f, 0.9f, BrushFalloff::Smooth);
				s.ErosionDrops = 140;
				list.push_back({ "Weathering", "Years of rain on a slope", s });
				return list;
			}();
			return presets;
		}

	}

	namespace BrushKernels {

		Footprint MakeFootprint(const Heightfield& heights, const BrushSettings& settings, const BrushDab& dab) {
			Footprint f;
			const std::vector<float>* const mask = dab.Mask && dab.Mask->size() == heights.GetHeights().size() ? dab.Mask : nullptr;
			const float radius = std::max(settings.Radius, 1e-3f);
			const float spacing = heights.GetSpacing();
			const glm::vec2 center = heights.LocalToSample(dab.Center);
			const float r = radius / spacing;
			const int last = static_cast<int>(heights.GetResolution()) - 1;
			// A ramp covers the way from where it starts
			const bool line = Brushes::Info(settings.Type).Stroke == StrokeKind::Line;
			const glm::vec2 from = line ? heights.LocalToSample(dab.From) : center, along = center - from;
			const float length2 = glm::dot(along, along);
			if (dab.Everywhere) f.Rect = heights.All();
			else {
				f.Rect.Min = glm::max(glm::ivec2(glm::floor(glm::min(center, from) - r)), glm::ivec2(0));
				f.Rect.Max = glm::min(glm::ivec2(glm::ceil(glm::max(center, from) + r)), glm::ivec2(last));
			}
			if (f.Rect.IsEmpty()) return f;
			const float hard = std::clamp(settings.Hardness, 0.0f, 0.98f);
			const std::shared_ptr<const BrushTextures::Sampler> texture = BrushTextures::Prepare(settings.Texture);
			f.Width = f.Rect.Max.x - f.Rect.Min.x + 1;
			f.Weights.assign(static_cast<size_t>(f.Width) * (f.Rect.Max.y - f.Rect.Min.y + 1), 0.0f);
			for (int z = f.Rect.Min.y; z <= f.Rect.Max.y; z++)
				for (int x = f.Rect.Min.x; x <= f.Rect.Max.x; x++) {
					float w = dab.Pressure;
					if (!dab.Everywhere) {
						const glm::vec2 p(x, z);
						const float t = length2 > 1e-6f ? std::clamp(glm::dot(p - from, along) / length2, 0.0f, 1.0f) : 1.0f;
						const float d = glm::length(p - (from + along * t)) / r;
						if (d >= 1.0f) continue;
						w *= Brushes::FalloffAt(settings.Falloff, d <= hard ? 0.0f : (d - hard) / (1.0f - hard));
					}
					if (mask) w *= 1.0f - (*mask)[heights.Index(x, z)];
					if (w <= 0.0f) continue;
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
