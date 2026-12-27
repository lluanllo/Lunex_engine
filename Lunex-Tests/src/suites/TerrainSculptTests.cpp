// Sculpting a terrain (Terrain/Brushes, TerrainMask, TerrainLayers): each brush does what it says, the mask protects,
// a layer can be taken away again, and a stroke can be undone

#include "../Suite.h"
#include "Physics/TerrainShape.h"
#include "Terrain/TerrainEdit.h"
#include "Terrain/Brushes/SculptStroke.h"
#include "Terrain/HeightfieldCodec.h"

#include <btBulletCollisionCommon.h>

#include <chrono>
#include <cmath>
#include <cstdio>

using namespace Lunex;
using namespace Lunex::Terrain;

// (the textures of the brushes load materials and pictures: not here)
namespace Lunex::Terrain::BrushTextures { std::shared_ptr<const Sampler> Prepare(const BrushTexture&) { return nullptr; } }

namespace Suite_TerrainSculpt {

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	struct Ground {
		Heightfield Heights{ 129, 64.0f };   // half a unit between samples
		TerrainMask Mask;
		TerrainLayers Layers;
		std::vector<float> Stored;
		SculptTarget On() { return { Heights, Mask, Layers, Stored.empty() ? nullptr : &Stored }; }
		template<typename Fn> void Shape(Fn&& fn) {
			for (int z = 0; z < 129; z++) for (int x = 0; x < 129; x++) { const glm::vec2 p = Heights.SampleToLocal((float)x, (float)z); Heights.Set(x, z, fn(p.x, p.y)); }
			Heights.MarkDirty(Heights.All());
		}
		float At(float x, float z) const { return Heights.HeightAt({ x, z }); }
	};
	static BrushSettings Brush(BrushType type, float radius = 6.0f, float strength = 1.0f) {
		BrushSettings s; s.Type = type; s.Radius = radius; s.Strength = strength; return s;
	}
	static void Stroke(Ground& g, const BrushSettings& s, glm::vec2 from, glm::vec2 to, bool invert = false, const SculptSymmetry& symmetry = {}) {
		SculptStroke stroke;
		if (!stroke.Begin(g.On(), s, symmetry, from, invert)) return;
		for (int i = 1; i <= 20; i++) stroke.To(g.On(), glm::mix(from, to, i / 20.0f));
		stroke.End(g.On());
	}
	static float Difference(const std::vector<float>& a, const std::vector<float>& b) {
		float most = 0.0f;
		for (size_t i = 0; i < a.size(); i++) most = std::max(most, std::abs(a[i] - b[i]));
		return most;
	}

	static int Run() {
		g_Pass = g_Fail = 0;
		{
			Check(Brushes::All().size() == static_cast<size_t>(BrushType::Count), "every brush is in the table");
			bool whole = true;
			for (int t = 0; t < static_cast<int>(BrushType::Count); t++) {
				// None of them breaks the ground, at the middle or over the edge of the terrain
				for (const glm::vec2 at : { glm::vec2(0.0f), glm::vec2(31.0f, -31.0f) }) {
					Ground g;
					g.Shape([](float x, float z) { return std::sin(x * 0.4f) + 0.3f * std::cos(z * 0.9f); });
					g.Stored.assign(g.Heights.GetHeights().size(), 0.0f);
					Stroke(g, Brush(static_cast<BrushType>(t)), at, at + glm::vec2(9.0f, 3.0f));
					for (float h : g.Heights.GetHeights()) whole &= std::isfinite(h) && std::abs(h) < 100.0f;
				}
			}
			Check(whole, "no brush breaks the ground");
		}
		{
			Ground a, b;
			Stroke(a, Brush(BrushType::Clay), { -10, 0 }, { 10, 0 });
			Check(a.At(0, 0) > 0.3f && std::abs(a.At(0, 12)) < 1e-6f, "clay builds up under the stroke only");
			b.Shape([](float x, float z) { return x * x + z * z < 9.0f ? -2.0f : 0.0f; });
			const float hollow = b.At(0, 0), rim = b.At(5, 0);
			Stroke(b, Brush(BrushType::Clay, 8.0f, 0.6f), { -2, 0 }, { 2, 0 });
			Check(b.At(0, 0) - hollow > (b.At(5, 0) - rim) * 1.5f, "clay fills the hollows first");
		}
		{
			Ground once, twice;
			BrushSettings s = Brush(BrushType::Layer);
			s.Height = 1.5f; s.Hardness = 0.6f;
			Stroke(once, s, { -8, 0 }, { 8, 0 });
			SculptStroke back;
			back.Begin(twice.On(), s, {}, { -8, 0 }, false);
			for (int i = 0; i < 4; i++) { back.To(twice.On(), { 8, 0 }); back.To(twice.On(), { -8, 0 }); }
			back.End(twice.On());
			Check(std::abs(once.At(0, 0) - 1.5f) < 1e-3f, "a layer is as thick as it says");
			Check(std::abs(twice.At(0, 0) - 1.5f) < 1e-3f, "however often the stroke goes over");
		}
		{
			Ground g;
			g.Shape([](float x, float) { return std::exp(-x * x * 0.08f) * 4.0f; });
			const float before = g.At(4, 0);
			Stroke(g, Brush(BrushType::Pinch), { 0, -10 }, { 0, 10 });
			Check(g.At(4, 0) < before - 0.1f && std::abs(g.At(0, 0) - 4.0f) < 0.1f, "pinch narrows a ridge and leaves its top");
			Ground c;
			Stroke(c, Brush(BrushType::Crease), { -10, 0 }, { 10, 0 });
			Check(c.At(0, 0) < -0.5f && c.At(0, 0) < c.At(0, 2) * 2.5f, "crease cuts deep and narrow");
		}
		{
			Ground g;
			g.Shape([](float x, float z) { return x * 0.2f + (std::abs(x - 1.0f) < 0.6f && std::abs(z) < 0.6f ? 2.0f : 0.0f) - (std::abs(x + 2.0f) < 0.6f && std::abs(z) < 0.6f ? 2.0f : 0.0f); });
			const float bump = g.At(1, 0), pit = g.At(-2, 0);
			BrushSettings s = Brush(BrushType::Polish);
			SculptStroke stroke;
			stroke.Begin(g.On(), s, {}, { 0, 0 }, false);
			for (int i = 0; i < 12; i++) stroke.Hold(g.On());
			stroke.End(g.On());
			Check(g.At(1, 0) < bump - 1.2f && std::abs(g.At(-2, 0) - pit) < 0.05f, "polish takes the bump and leaves the pit");
			Check(g.At(3, 0) - g.At(-3, 0) > 0.8f, "and keeps the slope of the ground");
		}
		{
			Ground g;
			g.Shape([](float x, float z) { return std::exp(-(x * x + z * z) * 0.2f) * 3.0f; });
			Stroke(g, Brush(BrushType::Smudge, 7.0f), { 0, 0 }, { 8, 0 });
			Check(g.At(6, 0) > 0.8f && g.At(0, 0) < 2.0f, "smudge takes a hill along");
		}
		{
			Ground g;
			g.Shape([](float x, float) { return x > 0.0f ? 8.0f : 0.0f; });
			BrushSettings s = Brush(BrushType::Ramp, 3.0f);
			s.Hardness = 0.6f;
			SculptStroke stroke;
			stroke.Begin(g.On(), s, {}, { -10, 0 }, false);
			stroke.To(g.On(), { 12, 9 });          // somewhere else first: nothing of it may stay
			const float gone = g.At(6, 6);
			stroke.To(g.On(), { 10, 0 });
			stroke.End(g.On());
			Check(std::abs(g.At(0, 0) - 4.0f) < 0.15f && std::abs(g.At(-5, 0) - 2.0f) < 0.15f, "a ramp is an even slope between its ends");
			Check(std::abs(gone - 8.0f) > 0.05f && std::abs(g.At(6, 6) - 8.0f) < 1e-5f, "and only the last one stays");
		}
		{
			Ground g;
			BrushSettings s = Brush(BrushType::Stamp);
			s.Height = 5.0f;
			SculptStroke stroke;
			stroke.Begin(g.On(), s, {}, { 0, 0 }, false);
			stroke.To(g.On(), { 20, 0 });
			stroke.To(g.On(), { 6, 0 });
			stroke.End(g.On());
			Check(std::abs(g.At(0, 0) - 5.0f) < 1e-3f && std::abs(g.At(8, 0)) < 1e-6f, "a stamp is as high as it says and as wide as it was dragged");
		}
		{
			Ground g;
			g.Mask.Edit(g.Heights);
			Stroke(g, Brush(BrushType::Mask, 5.0f), { -3, 0 }, { 3, 0 });
			Check((*g.Mask.Get())[g.Heights.Index(64, 64)] > 0.99f && Difference(g.Heights.GetHeights(), std::vector<float>(129 * 129, 0.0f)) == 0.0f, "the mask brush protects and moves nothing");
			Stroke(g, Brush(BrushType::Draw, 12.0f), { -10, 0 }, { 10, 0 });
			Check(std::abs(g.At(0, 0)) < 0.02f && g.At(0, 7) > 0.2f, "what is masked stays");
			g.Mask.Invert(g.Heights);
			Check((*g.Mask.Get())[g.Heights.Index(64, 64)] < 0.01f && (*g.Mask.Get())[0] > 0.99f, "inverted, the rest is protected");
			g.Mask.Clear();
			g.Mask.Invert(g.Heights);
			g.Mask.Invert(g.Heights);
			Check(g.Mask.IsEmpty(), "nothing, all, nothing");
			// What an undo puts back is made anew: it must not look like the one that was there
			TerrainMask a, b;
			a.Assign(g.Heights, std::vector<float>(129 * 129, 0.5f));
			b.Assign(g.Heights, std::vector<float>(129 * 129, 1.0f));
			Check(a.Revision() != b.Revision() && a.Revision() != TerrainMask{}.Revision(), "two masks never have the same revision");
			g.Shape([](float x, float) { return x > 0.0f ? x * 2.0f : 0.0f; });
			g.Mask.FromSlope(g.Heights, 40.0f, 90.0f, 5.0f);
			Check((*g.Mask.Get())[g.Heights.Index(100, 64)] > 0.99f && (*g.Mask.Get())[g.Heights.Index(20, 64)] < 0.01f, "a mask of the steep side");
			g.Mask.Grow(g.Heights, 4);
			Check((*g.Mask.Get())[g.Heights.Index(62, 64)] > 0.99f, "grown");
			g.Mask.Resample(g.Heights, Heightfield(65, 64.0f));
			Check(g.Mask.Values().size() == 65u * 65u && g.Mask.Values()[32 * 65 + 50] > 0.99f, "and moved to another resolution");
		}
		{
			Ground g;
			Stroke(g, Brush(BrushType::Draw), { -10, 5 }, { 10, 5 });
			const std::vector<float> base = g.Heights.GetHeights();
			g.Layers.Add(g.Heights, "Path");
			g.Layers.SetStrength(g.Heights, 0, 0.5f);
			Stroke(g, Brush(BrushType::Noise, 9.0f), { -10, 5 }, { 10, 5 });
			Stroke(g, Brush(BrushType::Smooth, 9.0f), { -10, 5 }, { 10, 5 });
			const std::vector<float> with = g.Heights.GetHeights();
			Check(Difference(with, base) > 0.05f, "a layer is sculpted like the ground");
			g.Layers.SetVisible(g.Heights, 0, false);
			Check(Difference(g.Heights.GetHeights(), base) < 1e-4f, "hidden, the ground is as before");
			Check(g.Layers.Problem() != nullptr, "and cannot be sculpted");
			g.Layers.SetVisible(g.Heights, 0, true);
			Check(Difference(g.Heights.GetHeights(), with) < 1e-4f, "shown, it is back");
			g.Layers.SetStrength(g.Heights, 0, 1.0f);
			float wrong = 0.0f;
			for (size_t i = 0; i < base.size(); i++) wrong = std::max(wrong, std::abs((g.Heights.GetHeights()[i] - base[i]) - 2.0f * (with[i] - base[i])));
			Check(wrong < 1e-3f, "twice the strength, twice the shape");
			g.Layers.Remove(g.Heights, 0, false);
			Check(Difference(g.Heights.GetHeights(), base) < 1e-3f && g.Layers.Active == -1, "removed, nothing of it is left");
		}
		{
			Ground g;
			const auto before = g.Heights.GetHeights();
			SculptStroke stroke;
			stroke.Begin(g.On(), Brush(BrushType::Draw), {}, { 0, 0 }, false);
			stroke.To(g.On(), { 10, 0 });
			stroke.Cancel(g.On());
			Check(Difference(before, g.Heights.GetHeights()) == 0.0f, "a cancelled stroke never happened");
			SculptSymmetry s;
			s.MirrorX = true; s.Radial = 3;
			Stroke(g, Brush(BrushType::Draw, 4.0f), { 5, 14 }, { 9, 14 }, false, s);
			const glm::vec2 p(7, 14);
			bool same = g.At(p.x, p.y) > 0.05f;
			for (int i = 0; i < s.Count(); i++) { const glm::vec2 q = s.Copy(p, i); same &= std::abs(g.At(q.x, q.y) - g.At(p.x, p.y)) < 0.03f; }
			Check(same && s.Count() == 6, "symmetry: the six copies are alike");
			Ground axis;
			s = {}; s.MirrorX = true;
			Stroke(axis, Brush(BrushType::Draw, 4.0f), { 0, -5 }, { 0, 5 }, false, s);
			Ground plain;
			Stroke(plain, Brush(BrushType::Draw, 4.0f), { 0, -5 }, { 0, 5 });
			Check(Difference(axis.Heights.GetHeights(), plain.Heights.GetHeights()) < 1e-5f, "on the axis it counts once");
		}
		{
			Ground g;
			g.Shape([](float x, float z) { return std::sin(x * 0.5f) * std::cos(z * 0.5f) * 3.0f; });
			g.Stored = g.Heights.GetHeights();
			Stroke(g, Brush(BrushType::Draw, 8.0f), { -5, 0 }, { 5, 0 });
			const float moved = Difference(g.Heights.GetHeights(), g.Stored);
			for (int i = 0; i < 6; i++) Stroke(g, Brush(BrushType::Restore, 16.0f), { -8, 0 }, { 8, 0 });
			Check(moved > 0.5f && Difference(g.Heights.GetHeights(), g.Stored) < moved * 0.05f, "restore goes back to the stored shape");
			std::vector<float> read;
			g.Mask.FromHeight(g.Heights, 0.0f, 10.0f, 0.5f);
			Check(HeightfieldCodec::Decode(HeightfieldCodec::Encode(g.Mask.Values()), g.Mask.Values().size(), read) && Difference(read, g.Mask.Values()) < 1e-3f, "a mask is saved and read");
		}
		{
			// Changes while the game runs, and the collider that follows them
			Heightfield h(257, 128.0f);
			for (int z = 0; z < 257; z++) for (int x = 0; x < 257; x++) { const glm::vec2 p = h.SampleToLocal((float)x, (float)z); h.Set(x, z, std::sin(p.x * 0.2f) + 0.5f * std::cos(p.y * 0.3f)); }
			h.MarkDirty(h.All());
			const glm::vec3 scale(2.0f, 1.5f, 2.0f);
			auto shape = TerrainShape::Make(h, scale);
			// The height at which a ray from above meets it, in the space of the scaled terrain
			const auto ray = [&](const glm::vec2& at) {
				btTransform from, to, body;
				from.setIdentity(); to.setIdentity(); body.setIdentity();
				body.setOrigin({ 0, shape->GetMiddle(), 0 });
				from.setOrigin({ at.x * scale.x, 200, at.y * scale.z });
				to.setOrigin({ at.x * scale.x, -200, at.y * scale.z });
				btCollisionObject object;
				object.setCollisionShape(shape->GetShape());
				object.setWorldTransform(body);
				btCollisionWorld::ClosestRayResultCallback hit(from.getOrigin(), to.getOrigin());
				btCollisionWorld::rayTestSingle(from, to, &object, shape->GetShape(), body, hit);
				return hit.hasHit() ? hit.m_hitPointWorld.y() : -1000.0f;
			};
			float worst = 0.0f;
			for (int i = 0; i < 200; i++) {
				const glm::vec2 at(std::sin(i * 1.7f) * 60.0f, std::cos(i * 2.3f) * 60.0f);
				worst = std::max(worst, std::abs(ray(at) - h.HeightAt(at) * scale.y));
			}
			Check(worst < 0.02f, "the collider is where the ground is");
			const float before = h.HeightAt({ 3, 4 }), far = h.HeightAt({ 20, 4 });
			Check(ApplyEdit(h, { TerrainEdit::Kind::Dig, { 3, 4 }, 4.0f, 2.0f }), "digs");
			Check(std::abs(h.HeightAt({ 3, 4 }) - (before - 2.0f)) < 0.1f, "as deep as it was told");
			Check(h.HeightAt({ 20, 4 }) == far, "and nothing far away");
			SampleRect changed;
			Check(shape->Update(h, changed) && !changed.IsEmpty() && changed.Max.x - changed.Min.x < 40, "the collider takes only what changed");
			Check(std::abs(ray({ 3, 4 }) - h.HeightAt({ 3, 4 }) * scale.y) < 0.02f, "and has the hole");
			ApplyEdit(h, { TerrainEdit::Kind::Dig, { -30, 0 }, 6.0f, -3.0f });
			Check(h.HeightAt({ -30, 0 }) > 2.0f, "a negative depth is a mound");
			ApplyEdit(h, { TerrainEdit::Kind::Level, { 30, 30 }, 6.0f, 1.25f });
			Check(std::abs(h.HeightAt({ 31, 29 }) - 1.25f) < 1e-3f, "level is level");
			ApplyEdit(h, { TerrainEdit::Kind::Dig, { 0, -30 }, 6.0f, 40.0f });
			Check(!shape->Update(h, changed), "a hole deeper than its box asks for another shape");
			Check(!ApplyEdit(h, { TerrainEdit::Kind::Dig, { 500, 0 }, 3.0f, 1.0f }), "out of the terrain there is nothing");
			auto t = std::chrono::steady_clock::now();
			Heightfield large(1025, 500.0f);
			auto big = TerrainShape::Make(large, glm::vec3(1.0f));
			const double made = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
			t = std::chrono::steady_clock::now();
			for (int i = 0; i < 20; i++) { ApplyEdit(large, { TerrainEdit::Kind::Dig, { i * 5.0f, 0 }, 3.0f, 1.0f }); big->Update(large, changed); }
			printf("  1025 samples: collider made in %.1f ms, a hole and its collider %.2f ms\n", made, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() / 20.0);
		}
		{
			// The cost of a dab and of a whole pass on a large terrain
			Heightfield h(2049, 1000.0f);
			TerrainMask mask;
			TerrainLayers layers;
			const SculptTarget on{ h, mask, layers };
			BrushSettings s = Brush(BrushType::Clay, 30.0f);
			SculptStroke stroke;
			auto t = std::chrono::steady_clock::now();
			stroke.Begin(on, s, {}, { -200, 0 }, false);
			stroke.To(on, { 0, 0 });
			stroke.End(on);
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
			s = Brush(BrushType::Noise, 30.0f, 1.0f);
			t = std::chrono::steady_clock::now();
			Brushes::ApplyEverywhere(on, s, false, 1);
			printf("  2049 samples: a stroke of 45 dabs of 30 m %.1f ms, noise everywhere %.0f ms\n", ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
			Check(ms < 400.0, "a stroke is quick on a large terrain");
		}
		printf("TerrainSculpt: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("TerrainSculpt", Run);
}
