#include "stpch.h"
#include "Presets.h"
#include "Parts/Lichen.h"

#include <initializer_list>
#include <utility>

namespace Lunex::Nature {

	namespace {
		using Values = std::initializer_list<std::pair<P, float>>;
		template<typename E> constexpr float N(E e) { return static_cast<float>(e); }

		uint32_t Add(Recipe& r, Kind kind, const char* name, uint32_t on, Values values, std::initializer_list<glm::vec3> colors = {}, const Curve& sizes = {}, const Curve& profile = {}) {
			Part& p = r.Add(kind, name, on);
			for (const auto& [id, value] : values) p.Set(id, value);
			size_t i = 0;
			for (const glm::vec3& c : colors) p.Colors[i++] = c;
			p.Sizes = sizes;
			p.Profile = profile;
			return p.Id;
		}
		// The parts of that name are made of a photograph (Scan.h). `width`: of a leaf, in lengths (0: as it was)
		void Photo(Recipe& r, const char* name, const char* scan, float tint = 0.0f, float width = 0.0f, Values more = {}, std::initializer_list<glm::vec3> colors = {}) {
			for (Part& p : r.Parts) {
				if (p.Name != name) continue;
				p.Scan = std::string("assets/nature/") + scan;
				p.Set(P::Tint, tint).Set(P::Roughness, Info(P::Roughness).Default);
				if (width > 0.0f) p.Set(P::Width, width).Set(P::Stalk, 0.0f);
				for (const auto& [id, value] : more) p.Set(id, value);
				size_t i = 0;
				for (const glm::vec3& c : colors) p.Colors[i++] = c;
			}
		}
		// Changes values of the parts of that name
		void Tune(Recipe& r, const char* name, Values values) {
			for (Part& p : r.Parts) if (p.Name == name) for (const auto& [id, value] : values) p.Set(id, value);
		}

		// ------------------------------------------------------------------ lichens

		// Colonies on the part `on` (and on `reach` levels of the stems that come out of it)
		uint32_t Lichen(Recipe& r, const char* name, uint32_t on, LichenForm form, Values values, std::initializer_list<glm::vec3> colors) {
			const uint32_t id = Add(r, Kind::Lichen, name, on, values, colors);
			r.Find(id)->Set(P::LichenForm, static_cast<float>(form));
			return id;
		}
		// (the colours of the species: Xanthoria, Parmelina, Flavoparmelia, Lecidella, Lecanora, Evernia)
		uint32_t Xanthoria(Recipe& r, uint32_t on, float reach, float colonies) {
			return Lichen(r, "Xanthoria", on, LichenForm::Rosette, { { P::Across, 0.065f }, { P::Colonies, colonies }, { P::Reach, reach }, { P::UpperSide, 0.6f }, { P::Lowest, 0.5f }, { P::Cups, 0.5f }, { P::Shuffle, 1 } },
				{ { 0.69f, 0.31f, 0.01f }, { 0.5f, 0.16f, 0.004f }, { 0.35f, 0.27f, 0.08f } });
		}
		uint32_t Parmelina(Recipe& r, uint32_t on, float reach, float colonies) {
			return Lichen(r, "Parmelina", on, LichenForm::Rosette, { { P::Across, 0.085f }, { P::Colonies, colonies }, { P::Reach, reach }, { P::Compass, 0.4f }, { P::CompassWay, 270 }, { P::Lowest, 0.4f }, { P::Cups, 0.15f }, { P::Shuffle, 2 } },
				{ { 0.39f, 0.43f, 0.38f }, { 0.08f, 0.04f, 0.02f }, { 0.05f, 0.035f, 0.025f } });
		}
		uint32_t Flavoparmelia(Recipe& r, uint32_t on, float colonies) {
			return Lichen(r, "Flavoparmelia", on, LichenForm::Rosette, { { P::Across, 0.11f }, { P::Colonies, colonies }, { P::Lowest, 0.2f }, { P::Cups, 0 }, { P::Shuffle, 3 } },
				{ { 0.4f, 0.47f, 0.19f }, { 0.12f, 0.07f, 0.03f }, { 0.04f, 0.03f, 0.02f } });
		}
		uint32_t Crust(Recipe& r, const char* name, uint32_t on, float colonies, const glm::vec3& color, const glm::vec3& discs) {
			return Lichen(r, name, on, LichenForm::Crust, { { P::Across, 0.035f }, { P::Colonies, colonies }, { P::UpperSide, 0.15f }, { P::Lowest, 0.1f }, { P::Cups, 0.6f }, { P::Shuffle, 4 } }, { color, discs, color });
		}
		uint32_t Evernia(Recipe& r, uint32_t on, float reach, float colonies) {
			return Lichen(r, "Evernia", on, LichenForm::Tuft, { { P::Across, 0.08f }, { P::Colonies, colonies }, { P::Reach, reach }, { P::UpperSide, 0 }, { P::Lowest, 1.4f }, { P::Shuffle, 5 } },
				{ { 0.37f, 0.42f, 0.25f }, { 0.3f, 0.34f, 0.2f }, { 0.55f, 0.58f, 0.45f } });
		}
		// There to be turned on with its eye
		void Off(Recipe& r, std::initializer_list<uint32_t> ids) { for (uint32_t id : ids) r.Find(id)->Hidden = true; }
		void RockLichens(Recipe& r, uint32_t rock, float colonies) {
			Off(r, { Crust(r, "Lecidella", rock, colonies, { 0.46f, 0.48f, 0.37f }, { 0.008f, 0.007f, 0.006f }), Crust(r, "Lecanora", rock, colonies * 0.6f, { 0.54f, 0.53f, 0.46f }, { 0.35f, 0.2f, 0.09f }), Xanthoria(r, rock, 0, colonies * 0.2f) });
		}
		constexpr float kGround = N(Place::Ground), kAlong = N(Place::Along), kTip = N(Place::Tip), kSkin = N(Place::Surface);

		// ------------------------------------------------------------------ grass and low plants

		void GrassBlade(Recipe& r) {
			Add(r, Kind::Leaf, "Blade", 0, { { P::Length, 0.32f }, { P::Width, 0.028f }, { P::Outline, N(Outline::Strip) }, { P::Angle, 8 }, { P::AngleEnd, 8 }, { P::Weight, 0.45f }, { P::Fold, 18 }, { P::Curl, 25 }, { P::Stalk, 0 }, { P::FaceLight, 0 } },
				{ { 0.07f, 0.16f, 0.022f }, { 0.2f, 0.25f, 0.05f } });
			Photo(r, "Blade", "GrassBlade", 0.65f, 0.045f);
		}
		void GrassTuft(Recipe& r) {
			Add(r, Kind::Leaf, "Blades", 0, { { P::Amount, 90 }, { P::Area, 0.11f }, { P::Length, 0.34f }, { P::Width, 0.024f }, { P::Outline, N(Outline::Strip) }, { P::Angle, 6 }, { P::AngleEnd, 42 }, { P::AngleVary, 14 }, { P::SizeVary, 0.45f }, { P::Weight, 0.5f }, { P::Fold, 18 }, { P::Curl, 20 }, { P::Stalk, 0 }, { P::FaceLight, 0 } },
				{ { 0.07f, 0.16f, 0.022f }, { 0.2f, 0.25f, 0.05f } }, { { 1, 1, 0.95f, 0.8f, 0.6f } });
			Photo(r, "Blades", "GrassBlade", 0.65f, 0.045f, { { P::Amount, 120 } });
		}
		void TallGrass(Recipe& r) {
			Add(r, Kind::Leaf, "Blades", 0, { { P::Amount, 60 }, { P::Area, 0.12f }, { P::Length, 0.7f }, { P::Width, 0.014f }, { P::Outline, N(Outline::Strip) }, { P::Angle, 5 }, { P::AngleEnd, 32 }, { P::AngleVary, 10 }, { P::SizeVary, 0.4f }, { P::Weight, 0.6f }, { P::Stalk, 0 }, { P::FaceLight, 0 } },
				{ { 0.17f, 0.2f, 0.05f }, { 0.4f, 0.33f, 0.13f } });
			const auto stalk = Add(r, Kind::Stem, "Stalks", 0, { { P::Amount, 14 }, { P::Area, 0.09f }, { P::Length, 0.95f }, { P::Radius, 0.0016f }, { P::TipRadius, 0.5f }, { P::Angle, 4 }, { P::AngleEnd, 18 }, { P::Weight, 0.18f }, { P::SizeVary, 0.25f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.4f, 0.34f, 0.14f }, { 0.3f, 0.28f, 0.1f } });
			Add(r, Kind::Leaf, "Seeds", stalk, { { P::Amount, 46 }, { P::Group, 2 }, { P::From, 0.76f }, { P::To, 1 }, { P::Length, 0.013f }, { P::Width, 0.35f }, { P::Outline, N(Outline::Drop) }, { P::Angle, 28 }, { P::AngleEnd, 15 }, { P::Thick, 0.6f }, { P::Stalk, 0 } }, { { 0.5f, 0.38f, 0.18f }, { 0.42f, 0.3f, 0.13f } }, { { 0.5f, 1, 1, 0.8f, 0.5f } });
			Photo(r, "Blades", "GrassBlade", 0.5f, 0.03f, { { P::Amount, 90 } });
		}
		void Clover(Recipe& r) {
			const auto stalk = Add(r, Kind::Stem, "Stalks", 0, { { P::Amount, 26 }, { P::Area, 0.13f }, { P::Length, 0.09f }, { P::Radius, 0.0009f }, { P::TipRadius, 0.8f }, { P::Angle, 5 }, { P::AngleEnd, 45 }, { P::Light, 0.4f }, { P::SizeVary, 0.35f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.15f, 0.23f, 0.06f } });
			Add(r, Kind::Leaf, "Leaves", stalk, { { P::Place, kTip }, { P::Amount, 3 }, { P::Group, 3 }, { P::Turn, 120 }, { P::Length, 0.021f }, { P::Width, 0.95f }, { P::Outline, N(Outline::Petal) }, { P::Angle, 78 }, { P::AngleEnd, 78 }, { P::Fold, 14 }, { P::Stalk, 0.04f }, { P::Round, 0 } }, { { 0.05f, 0.15f, 0.03f }, { 0.13f, 0.24f, 0.07f } });
		}
		void Fern(Recipe& r) {
			const auto frond = Add(r, Kind::Stem, "Fronds", 0, { { P::Amount, 15 }, { P::Area, 0.04f }, { P::Length, 0.9f }, { P::Radius, 0.0042f }, { P::TipRadius, 0.12f }, { P::Angle, 16 }, { P::AngleEnd, 58 }, { P::AngleVary, 9 }, { P::Weight, 0.55f }, { P::Wander, 5 }, { P::SizeVary, 0.25f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.14f, 0.13f, 0.045f }, { 0.12f, 0.07f, 0.03f } });
			Add(r, Kind::Leaf, "Leaflets", frond, { { P::Amount, 64 }, { P::Group, 2 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.14f }, { P::To, 1 }, { P::Length, 0.2f }, { P::Angle, 78 }, { P::AngleEnd, 42 }, { P::AngleVary, 5 }, { P::Weight, 0.12f }, { P::Curl, 14 }, { P::Fold, 8 }, { P::FaceLight, 0.35f }, { P::SizeVary, 0.07f }, { P::Round, 0.1f }, { P::Translucent, 0.5f } }, { { 0.075f, 0.17f, 0.028f }, { 0.14f, 0.22f, 0.04f } }, { { 0.45f, 1, 0.9f, 0.55f, 0.12f } });
			Photo(r, "Leaflets", "FernFrond", 0.45f, 0.21f, { { P::Detail, 0.4f } });
			Add(r, Kind::Stem, "Young ones", 0, { { P::Amount, 3 }, { P::Area, 0.03f }, { P::Length, 0.34f }, { P::Radius, 0.005f }, { P::TipRadius, 0.4f }, { P::Angle, 6 }, { P::AngleEnd, 12 }, { P::Curl, 620 }, { P::Wander, 0 }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.17f, 0.2f, 0.06f }, { 0.2f, 0.12f, 0.05f } });
		}
		void Agave(Recipe& r) {
			Add(r, Kind::Leaf, "Leaves", 0, { { P::Amount, 46 }, { P::Area, 0.07f }, { P::Length, 0.55f }, { P::Width, 0.24f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 3 }, { P::AngleEnd, 78 }, { P::AngleVary, 3 }, { P::Thick, 0.34f }, { P::Cup, 0.45f }, { P::Fold, 8 }, { P::Curl, -18 }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::SizeVary, 0.06f }, { P::Pattern, N(Pattern::Flesh) }, { P::Translucent, 0.08f }, { P::Roughness, 0.42f } },
				{ { 0.14f, 0.24f, 0.19f }, { 0.3f, 0.34f, 0.2f } }, { { 0.55f, 0.8f, 1, 1, 0.9f } });
		}
		void Cactus(Recipe& r) {
			const auto body = Add(r, Kind::Stem, "Body", 0, { { P::Length, 2.6f }, { P::Radius, 0.17f }, { P::TipRadius, 0.9f }, { P::End, N(StemEnd::Round) }, { P::Ridges, 16 }, { P::RidgeDepth, 0.2f }, { P::Wander, 3 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 2 }, { P::Pattern, N(Pattern::Flesh) }, { P::Roughness, 0.55f } }, { { 0.075f, 0.16f, 0.06f }, { 0.16f, 0.22f, 0.09f } }, {}, { { 0.82f, 1, 1.05f, 1, 0.9f } });
			const auto arm = Add(r, Kind::Stem, "Arms", body, { { P::Amount, 3 }, { P::From, 0.35f }, { P::To, 0.62f }, { P::Length, 0.44f }, { P::Radius, 0.78f }, { P::TipRadius, 0.88f }, { P::End, N(StemEnd::Round) }, { P::Ridges, 13 }, { P::RidgeDepth, 0.2f }, { P::Angle, 88 }, { P::AngleEnd, 80 }, { P::Light, 1 }, { P::Bend, 45 }, { P::Wander, 3 }, { P::SizeVary, 0.3f }, { P::Pattern, N(Pattern::Flesh) }, { P::Roughness, 0.55f } }, { { 0.075f, 0.16f, 0.06f }, { 0.16f, 0.22f, 0.09f } });
			for (uint32_t on : { body, arm })
				Add(r, Kind::Leaf, "Spines", on, { { P::Place, kSkin }, { P::Amount, on == body ? 380.0f : 170.0f }, { P::Length, 0.045f }, { P::Width, 0.04f }, { P::Outline, N(Outline::Needle) }, { P::Angle, 55 }, { P::Stalk, 0 }, { P::Pattern, N(Pattern::Flesh) }, { P::Round, 0 }, { P::Translucent, 0 } }, { { 0.62f, 0.55f, 0.4f }, { 0.3f, 0.2f, 0.12f } });
		}
		void Mushrooms(Recipe& r) {
			const auto foot = Add(r, Kind::Stem, "Feet", 0, { { P::Amount, 5 }, { P::Area, 0.07f }, { P::Length, 0.11f }, { P::Radius, 0.012f }, { P::TipRadius, 0.65f }, { P::Angle, 4 }, { P::AngleEnd, 26 }, { P::Light, 0.5f }, { P::Flare, 0.35f }, { P::Wander, 12 }, { P::SizeVary, 0.5f }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) }, { P::Translucent, 0.2f } }, { { 0.62f, 0.55f, 0.43f }, { 0.4f, 0.31f, 0.2f } });
			const auto cap = Add(r, Kind::Body, "Caps", foot, { { P::Place, kTip }, { P::Form, N(BodyForm::Cap) }, { P::Length, 0.045f }, { P::Width, 0.11f }, { P::Ribs, 36 }, { P::RibDepth, 0.16f }, { P::AngleVary, 7 }, { P::Roughness, 0.3f }, { P::SizeVary, 0.1f } }, { { 0.42f, 0.03f, 0.015f }, { 0.55f, 0.16f, 0.03f }, { 0.66f, 0.58f, 0.44f } });
			Add(r, Kind::Body, "Warts", cap, { { P::Place, kSkin }, { P::Amount, 26 }, { P::Length, 0.004f }, { P::Width, 0.009f }, { P::Sink, 0.3f }, { P::FacingUp, 0.1f }, { P::SizeVary, 0.6f }, { P::Detail, 1.1f } }, { { 0.75f, 0.7f, 0.6f }, { 0.7f, 0.64f, 0.52f } });
		}
		void Bamboo(Recipe& r) {
			const auto cane = Add(r, Kind::Stem, "Canes", 0, { { P::Amount, 11 }, { P::Area, 0.7f }, { P::Length, 7 }, { P::Radius, 0.045f }, { P::TipRadius, 0.18f }, { P::Angle, 1 }, { P::AngleEnd, 7 }, { P::Wander, 5 }, { P::Weight, 0.1f }, { P::SizeVary, 0.25f }, { P::Pattern, N(Pattern::Flesh) }, { P::Roughness, 0.35f }, { P::Translucent, 0 } }, { { 0.2f, 0.27f, 0.07f }, { 0.36f, 0.34f, 0.13f } });
			Add(r, Kind::Body, "Knots", cane, { { P::Amount, 22 }, { P::From, 0.03f }, { P::To, 0.7f }, { P::Turn, 0 }, { P::Length, 0.022f }, { P::Width, 0.096f }, { P::Sink, 0.5f }, { P::AngleVary, 0 }, { P::SizeVary, 0 }, { P::Detail, 0.6f } }, { { 0.3f, 0.3f, 0.12f }, { 0.36f, 0.34f, 0.13f } }, { { 1, 0.9f, 0.8f, 0.68f, 0.55f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", cane, { { P::Amount, 34 }, { P::Group, 2 }, { P::From, 0.4f }, { P::To, 0.99f }, { P::Length, 0.13f }, { P::Radius, 0.2f }, { P::Angle, 50 }, { P::AngleEnd, 35 }, { P::Weight, 0.3f }, { P::SizeVary, 0.3f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.24f, 0.3f, 0.09f } });
			Add(r, Kind::Leaf, "Leaves", twig, { { P::Amount, 16 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.2f }, { P::Length, 0.17f }, { P::Width, 0.14f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 45 }, { P::AngleEnd, 25 }, { P::Weight, 0.35f }, { P::SizeVary, 0.3f } }, { { 0.09f, 0.19f, 0.03f }, { 0.22f, 0.28f, 0.06f } });
		}
		void Ivy(Recipe& r) {
			const auto vine = Add(r, Kind::Stem, "Vines", 0, { { P::Amount, 9 }, { P::Area, 0.15f }, { P::Length, 1.7f }, { P::Radius, 0.005f }, { P::TipRadius, 0.25f }, { P::Angle, 70 }, { P::AngleEnd, 88 }, { P::Creep, 1 }, { P::Wander, 75 }, { P::WanderSize, 4 }, { P::SizeVary, 0.4f } }, { { 0.14f, 0.1f, 0.06f }, { 0.13f, 0.17f, 0.05f } });
			Add(r, Kind::Leaf, "Leaves", vine, { { P::Amount, 44 }, { P::Arrange, N(Arrange::TwoRows) }, { P::Length, 0.09f }, { P::Width, 0.95f }, { P::Outline, N(Outline::Hand) }, { P::Lobes, 3 }, { P::LobeDepth, 0.32f }, { P::Stalk, 0.25f }, { P::Angle, 60 }, { P::AngleEnd, 50 }, { P::AngleVary, 20 }, { P::FaceLight, 0.8f }, { P::SizeVary, 0.35f }, { P::Roughness, 0.36f }, { P::Translucent, 0.25f } }, { { 0.035f, 0.1f, 0.022f }, { 0.13f, 0.22f, 0.06f } }, { { 1, 1, 0.95f, 0.75f, 0.4f } });
			Photo(r, "Leaves", "IvyLeaf", 0.6f, 1.1f, { { P::Detail, 0.5f } });
			Photo(r, "Vines", "AshBark");
		}
		void Nettle(Recipe& r) {
			const auto stem = Add(r, Kind::Stem, "Stems", 0, { { P::Amount, 9 }, { P::Area, 0.22f }, { P::Length, 0.75f }, { P::Radius, 0.0035f }, { P::TipRadius, 0.5f }, { P::Angle, 3 }, { P::AngleEnd, 16 }, { P::Light, 0.4f }, { P::Wander, 9 }, { P::SizeVary, 0.35f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.13f, 0.17f, 0.06f }, { 0.2f, 0.13f, 0.08f } });
			Add(r, Kind::Leaf, "Leaves", stem, { { P::Amount, 24 }, { P::Group, 2 }, { P::Turn, 90 }, { P::From, 0.15f }, { P::Length, 0.13f }, { P::Angle, 62 }, { P::AngleEnd, 30 }, { P::Weight, 0.35f }, { P::Fold, 14 }, { P::Curl, 20 }, { P::SizeVary, 0.15f }, { P::Round, 0 } }, { { 0.045f, 0.12f, 0.022f }, { 0.1f, 0.18f, 0.035f } }, { { 0.75f, 1, 1, 0.8f, 0.35f } });
			Photo(r, "Leaves", "NettleLeaf", 0.6f, 0.62f);
		}
		void Dandelion(Recipe& r) {
			Add(r, Kind::Leaf, "Leaves", 0, { { P::Amount, 18 }, { P::Area, 0.02f }, { P::Length, 0.17f }, { P::Angle, 52 }, { P::AngleEnd, 82 }, { P::AngleVary, 7 }, { P::Curl, 26 }, { P::Fold, 12 }, { P::FaceLight, 0 }, { P::SizeVary, 0.25f }, { P::Round, 0 } }, { { 0.065f, 0.15f, 0.025f }, { 0.13f, 0.21f, 0.04f } });
			Photo(r, "Leaves", "DandelionLeaf", 0.65f, 0.33f);
			const auto stalk = Add(r, Kind::Stem, "Stalks", 0, { { P::Amount, 4 }, { P::Area, 0.015f }, { P::Length, 0.2f }, { P::Radius, 0.0022f }, { P::TipRadius, 0.85f }, { P::Angle, 5 }, { P::AngleEnd, 22 }, { P::Light, 0.4f }, { P::Wander, 14 }, { P::SizeVary, 0.3f }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.2f, 0.17f, 0.09f }, { 0.25f, 0.12f, 0.08f } });
			const auto head = Add(r, Kind::Body, "Heads", stalk, { { P::Place, kTip }, { P::Length, 0.012f }, { P::Width, 0.013f }, { P::Sink, 0.3f }, { P::AngleVary, 10 } }, { { 0.1f, 0.17f, 0.05f }, { 0.12f, 0.2f, 0.06f } });
			Add(r, Kind::Leaf, "Petals", head, { { P::Amount, 130 }, { P::Group, 26 }, { P::From, 0.55f }, { P::To, 0.95f }, { P::Turn, 7.4f }, { P::Length, 0.019f }, { P::Angle, 82 }, { P::AngleEnd, 22 }, { P::AngleVary, 9 }, { P::Curl, 24 }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::SizeVary, 0.2f }, { P::Pattern, N(Pattern::Petal) }, { P::Translucent, 0.4f } }, { { 0.86f, 0.55f, 0.012f }, { 0.8f, 0.42f, 0.01f } });
			Photo(r, "Petals", "NarrowPetal", 1, 0.15f, { { P::Detail, 0.2f } });
		}
		void Periwinkle(Recipe& r) {
			const auto stem = Add(r, Kind::Stem, "Stems", 0, { { P::Amount, 16 }, { P::Area, 0.16f }, { P::Length, 0.4f }, { P::Radius, 0.0022f }, { P::TipRadius, 0.5f }, { P::Angle, 20 }, { P::AngleEnd, 68 }, { P::Light, 0.35f }, { P::Wander, 25 }, { P::SizeVary, 0.3f }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.13f, 0.17f, 0.05f }, { 0.2f, 0.12f, 0.07f } });
			Add(r, Kind::Leaf, "Leaves", stem, { { P::Amount, 18 }, { P::Group, 2 }, { P::Turn, 90 }, { P::From, 0.1f }, { P::Length, 0.055f }, { P::Angle, 60 }, { P::AngleEnd, 40 }, { P::Fold, 14 }, { P::Curl, 16 }, { P::SizeVary, 0.2f }, { P::Round, 0 }, { P::FaceLight, 0.5f } }, { { 0.075f, 0.18f, 0.035f }, { 0.15f, 0.25f, 0.05f } });
			Photo(r, "Leaves", "GlossyLeaf", 0.5f, 0.5f, { { P::Roughness, 0.36f } });
			const auto tube = Add(r, Kind::Stem, "Flower stalks", stem, { { P::Place, kTip }, { P::Length, 0.09f }, { P::Radius, 0.6f }, { P::TipRadius, 1 }, { P::End, N(StemEnd::Round) }, { P::Angle, 10 }, { P::Light, 0.6f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.18f, 0.24f, 0.08f } });
			Add(r, Kind::Leaf, "Petals", tube, { { P::Place, kTip }, { P::Amount, 5 }, { P::Group, 5 }, { P::Turn, 72 }, { P::Length, 0.021f }, { P::Angle, 74 }, { P::AngleEnd, 74 }, { P::AngleVary, 5 }, { P::Curl, 14 }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::SizeVary, 0.04f }, { P::Pattern, N(Pattern::Petal) }, { P::Translucent, 0.45f } }, { { 0.3f, 0.2f, 0.72f }, { 0.36f, 0.24f, 0.78f } });
			Photo(r, "Petals", "BroadPetal", 0.9f, 0.85f);
		}
		void FallenLeaves(Recipe& r) {
			Add(r, Kind::Leaf, "Oak leaves", 0, { { P::Amount, 150 }, { P::Area, 0.85f }, { P::Arrange, N(Arrange::Random) }, { P::Length, 0.13f }, { P::Angle, 78 }, { P::AngleEnd, 88 }, { P::AngleVary, 8 }, { P::Curl, 22 }, { P::Fold, 10 }, { P::Ruffle, 0.25f }, { P::Ruffles, 2 }, { P::FaceLight, 0 }, { P::SizeVary, 0.3f }, { P::Round, 0 }, { P::Translucent, 0.2f } });
			Photo(r, "Oak leaves", "OakLeafAutumn", 0, 0.52f, { { P::Detail, 0.4f } });
			Add(r, Kind::Leaf, "Maple leaves", 0, { { P::Amount, 55 }, { P::Area, 0.85f }, { P::Arrange, N(Arrange::Random) }, { P::Length, 0.14f }, { P::Angle, 78 }, { P::AngleEnd, 88 }, { P::AngleVary, 8 }, { P::Curl, 18 }, { P::Ruffle, 0.2f }, { P::Ruffles, 2 }, { P::FaceLight, 0 }, { P::SizeVary, 0.3f }, { P::Round, 0 }, { P::Translucent, 0.2f } });
			Photo(r, "Maple leaves", "MapleLeafAutumn", 0, 0.68f, { { P::Detail, 0.4f } });
			Add(r, Kind::Stem, "Twigs", 0, { { P::Amount, 9 }, { P::Area, 0.75f }, { P::Length, 0.28f }, { P::Radius, 0.004f }, { P::Angle, 88 }, { P::AngleEnd, 88 }, { P::Creep, 0.4f }, { P::Wander, 45 }, { P::SizeVary, 0.5f }, { P::End, N(StemEnd::Broken) } });
			Photo(r, "Twigs", "AshBark");
		}
		void MossPatch(Recipe& r) {
			Add(r, Kind::Leaf, "Moss", 0, { { P::Amount, 380 }, { P::Area, 0.22f }, { P::Length, 0.05f }, { P::Angle, 4 }, { P::AngleEnd, 48 }, { P::AngleVary, 16 }, { P::SizeVary, 0.4f }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::Curl, 20 }, { P::Translucent, 0.4f } }, { { 0.1f, 0.17f, 0.02f }, { 0.19f, 0.23f, 0.03f } }, { { 1.1f, 1, 0.9f, 0.7f, 0.5f } });
			Photo(r, "Moss", "MossSprig", 0.75f, 0.5f, { { P::Detail, 0.4f } });
		}
		void Shrub(Recipe& r) {
			const auto stem = Add(r, Kind::Stem, "Stems", 0, { { P::Amount, 9 }, { P::Area, 0.1f }, { P::Length, 0.8f }, { P::Radius, 0.012f }, { P::Angle, 12 }, { P::AngleEnd, 48 }, { P::Light, 0.35f }, { P::Forks, 2 }, { P::Wander, 25 }, { P::SizeVary, 0.25f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", stem, { { P::Amount, 16 }, { P::From, 0.25f }, { P::Length, 0.32f }, { P::Radius, 0.45f }, { P::Angle, 50 }, { P::AngleEnd, 35 }, { P::Light, 0.2f }, { P::SizeVary, 0.3f } });
			Add(r, Kind::Leaf, "Leaves", twig, { { P::Amount, 18 }, { P::Group, 2 }, { P::Turn, 90 }, { P::From, 0.12f }, { P::Length, 0.042f }, { P::Width, 0.52f }, { P::Roughness, 0.4f }, { P::Detail, 0.25f }, { P::Translucent, 0.5f } }, { { 0.085f, 0.19f, 0.035f }, { 0.2f, 0.3f, 0.07f } });
			Photo(r, "Leaves", "GlossyLeaf", 0.55f, 0.52f, { { P::Detail, 0.4f }, { P::Amount, 24 }, { P::Length, 0.05f } });
			Photo(r, "Stems", "CherryBark");
			Photo(r, "Twigs", "CherryBark");
		}

		// ------------------------------------------------------------------ flowers

		// One stalk with its leaves: where the flower goes
		uint32_t Stalk(Recipe& r, float height, float radius, float amount = 1) {
			const auto stalk = Add(r, Kind::Stem, "Stalk", 0, { { P::Amount, amount }, { P::Area, amount > 1 ? 0.12f : 0.0f }, { P::Length, height }, { P::Radius, radius }, { P::TipRadius, 0.8f }, { P::Angle, 2 }, { P::AngleEnd, 16 }, { P::Wander, 9 }, { P::Light, 0.3f }, { P::SizeVary, 0.2f }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) }, { P::Roughness, 0.5f } }, { { 0.11f, 0.19f, 0.05f }, { 0.17f, 0.2f, 0.07f } });
			return stalk;
		}
		void Daisy(Recipe& r) {
			const auto stalk = Stalk(r, 0.26f, 0.0018f, 5);
			Add(r, Kind::Leaf, "Leaves", 0, { { P::Amount, 16 }, { P::Area, 0.1f }, { P::Length, 0.08f }, { P::Width, 0.32f }, { P::Outline, N(Outline::Spoon) }, { P::Angle, 50 }, { P::AngleEnd, 76 }, { P::Weight, 0.2f } });
			const auto disc = Add(r, Kind::Body, "Middle", stalk, { { P::Place, kTip }, { P::Length, 0.008f }, { P::Width, 0.016f }, { P::Sink, 0.35f }, { P::Lumps, 0.25f }, { P::LumpSize, 0.25f }, { P::AngleVary, 14 }, { P::Detail, 2 } }, { { 0.75f, 0.42f, 0.02f }, { 0.55f, 0.32f, 0.02f } });
			Add(r, Kind::Leaf, "Petals", disc, { { P::Amount, 42 }, { P::Group, 21 }, { P::From, 0.3f }, { P::To, 0.42f }, { P::Turn, 8.6f }, { P::Length, 0.021f }, { P::Width, 0.2f }, { P::Outline, N(Outline::Petal) }, { P::Angle, 82 }, { P::AngleEnd, 76 }, { P::AngleVary, 5 }, { P::Curl, 22 }, { P::Cup, 0.2f }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::Pattern, N(Pattern::Petal) }, { P::Translucent, 0.4f } }, { { 0.86f, 0.86f, 0.84f }, { 0.8f, 0.72f, 0.6f } });
			Add(r, Kind::Leaf, "Florets", disc, { { P::Place, kSkin }, { P::Amount, 150 }, { P::FacingUp, 0 }, { P::Length, 0.0022f }, { P::Width, 0.4f }, { P::Outline, N(Outline::Needle) }, { P::Angle, 12 }, { P::Stalk, 0 }, { P::Pattern, N(Pattern::Petal) }, { P::Round, 0 } }, { { 0.85f, 0.52f, 0.03f }, { 0.7f, 0.35f, 0.02f } });
			Photo(r, "Leaves", "DandelionLeaf", 0.6f, 0.3f);
			Photo(r, "Petals", "NarrowPetal", 1, 0.24f, { { P::Detail, 0.5f } });
		}
		void Sunflower(Recipe& r) {
			const auto stalk = Add(r, Kind::Stem, "Stalk", 0, { { P::Length, 1.75f }, { P::Radius, 0.014f }, { P::TipRadius, 0.8f }, { P::Angle, 0 }, { P::Wander, 5 }, { P::Curl, 48 }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.13f, 0.2f, 0.05f }, { 0.2f, 0.23f, 0.08f } });
			Add(r, Kind::Leaf, "Leaves", stalk, { { P::Amount, 13 }, { P::From, 0.12f }, { P::To, 0.88f }, { P::Length, 0.3f }, { P::Width, 0.78f }, { P::Outline, N(Outline::Heart) }, { P::Stalk, 0.3f }, { P::Angle, 60 }, { P::AngleEnd, 50 }, { P::Weight, 0.45f }, { P::Ruffle, 0.25f }, { P::Ruffles, 3 }, { P::FaceLight, 0.6f }, { P::Round, 0 } }, { { 0.075f, 0.16f, 0.03f }, { 0.16f, 0.23f, 0.06f } }, { { 0.7f, 1, 1, 0.8f, 0.5f } });
			const auto disc = Add(r, Kind::Body, "Disc", stalk, { { P::Place, kTip }, { P::Length, 0.05f }, { P::Width, 0.2f }, { P::Sink, 0.35f }, { P::Detail, 1.5f } }, { { 0.075f, 0.035f, 0.015f }, { 0.16f, 0.13f, 0.03f } });
			Add(r, Kind::Body, "Seeds", disc, { { P::Place, kSkin }, { P::Amount, 380 }, { P::From, 0.45f }, { P::Length, 0.008f }, { P::Width, 0.007f }, { P::Sink, 0.3f }, { P::AngleVary, 6 }, { P::Detail, 0.3f }, { P::Angle, 0 } }, { { 0.11f, 0.05f, 0.015f }, { 0.35f, 0.2f, 0.03f } });
			Add(r, Kind::Leaf, "Petals", disc, { { P::Amount, 55 }, { P::Group, 11 }, { P::From, 0.38f }, { P::To, 0.55f }, { P::Turn, 13 }, { P::Length, 0.115f }, { P::Width, 0.27f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 85 }, { P::AngleEnd, 62 }, { P::AngleVary, 12 }, { P::Curl, 24 }, { P::Fold, 16 }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::Pattern, N(Pattern::Petal) } }, { { 0.9f, 0.5f, 0.008f }, { 0.75f, 0.28f, 0.005f } });
			Add(r, Kind::Leaf, "Sepals", disc, { { P::Amount, 26 }, { P::Group, 13 }, { P::From, 0.12f }, { P::To, 0.25f }, { P::Turn, 14 }, { P::Length, 0.06f }, { P::Width, 0.4f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 95 }, { P::AngleEnd, 85 }, { P::Curl, 30 }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::Round, 0 } }, { { 0.1f, 0.18f, 0.04f } });
			Photo(r, "Leaves", "LindenLeaf", 0.5f, 0.6f);
			Photo(r, "Petals", "NarrowPetal", 0.75f, 0.27f, { { P::Detail, 0.5f } });
		}
		void Rose(Recipe& r) {
			const auto stalk = Stalk(r, 0.5f, 0.0035f);
			Add(r, Kind::Leaf, "Thorns", stalk, { { P::Amount, 12 }, { P::To, 0.85f }, { P::Length, 0.009f }, { P::Width, 0.55f }, { P::Outline, N(Outline::Needle) }, { P::Thick, 0.7f }, { P::Angle, 80 }, { P::AngleEnd, 80 }, { P::Curl, 40 }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.25f, 0.08f, 0.04f } });
			const auto arm = Add(r, Kind::Stem, "Leaf stalks", stalk, { { P::Amount, 4 }, { P::From, 0.2f }, { P::To, 0.75f }, { P::Length, 0.24f }, { P::Radius, 0.35f }, { P::Angle, 55 }, { P::AngleEnd, 50 }, { P::Weight, 0.2f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.12f, 0.18f, 0.05f } });
			Add(r, Kind::Leaf, "Leaves", arm, { { P::Amount, 5 }, { P::Group, 2 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.35f }, { P::Length, 0.05f }, { P::Width, 0.62f }, { P::Angle, 60 }, { P::AngleEnd, 20 }, { P::Round, 0 }, { P::Roughness, 0.36f } }, { { 0.035f, 0.1f, 0.022f }, { 0.1f, 0.17f, 0.04f } });
			const auto heart = Add(r, Kind::Body, "Heart", stalk, { { P::Place, kTip }, { P::Length, 0.022f }, { P::Width, 0.013f }, { P::Pattern, N(Pattern::Petal) } }, { { 0.42f, 0.008f, 0.014f }, { 0.3f, 0.004f, 0.01f } });
			Add(r, Kind::Leaf, "Petals", heart, { { P::Amount, 34 }, { P::From, 0.05f }, { P::To, 0.4f }, { P::Length, 0.046f }, { P::Width, 1.02f }, { P::Outline, N(Outline::Petal) }, { P::Angle, 62 }, { P::AngleEnd, 4 }, { P::AngleVary, 5 }, { P::Cup, 0.85f }, { P::Curl, 26 }, { P::Ruffle, 0.14f }, { P::Ruffles, 2 }, { P::Stalk, 0 }, { P::Fold, 0 }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::Pattern, N(Pattern::Petal) }, { P::Roughness, 0.55f }, { P::Translucent, 0.3f }, { P::Detail, 1.6f } }, { { 0.5f, 0.008f, 0.016f }, { 0.28f, 0.003f, 0.008f } }, { { 1, 0.97f, 0.88f, 0.75f, 0.6f } });
			Add(r, Kind::Leaf, "Sepals", heart, { { P::Amount, 5 }, { P::Group, 5 }, { P::From, 0 }, { P::To, 0.04f }, { P::Turn, 72 }, { P::Length, 0.028f }, { P::Width, 0.3f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 100 }, { P::AngleEnd, 100 }, { P::Curl, 45 }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::Round, 0 } }, { { 0.09f, 0.17f, 0.04f } });
			Photo(r, "Leaves", "BirchLeaf", 0.75f, 0.52f);
			Photo(r, "Petals", "BroadPetal", 1, 1.0f, { { P::Roughness, 0.8f } });
		}
		void Tulip(Recipe& r) {
			const auto stalk = Stalk(r, 0.36f, 0.004f);
			Add(r, Kind::Leaf, "Leaves", 0, { { P::Amount, 3 }, { P::Turn, 120 }, { P::Length, 0.3f }, { P::Width, 0.2f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 18 }, { P::AngleEnd, 34 }, { P::Cup, 0.6f }, { P::Curl, 45 }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::Ruffle, 0.15f }, { P::Ruffles, 2 } }, { { 0.1f, 0.19f, 0.09f }, { 0.17f, 0.25f, 0.13f } });
			const auto heart = Add(r, Kind::Body, "Pistil", stalk, { { P::Place, kTip }, { P::Length, 0.022f }, { P::Width, 0.008f } }, { { 0.45f, 0.5f, 0.16f } });
			Add(r, Kind::Leaf, "Petals", heart, { { P::Amount, 6 }, { P::Group, 3 }, { P::Turn, 60 }, { P::From, 0 }, { P::To, 0.12f }, { P::Length, 0.066f }, { P::Width, 0.72f }, { P::Outline, N(Outline::Oval) }, { P::Angle, 36 }, { P::AngleEnd, 28 }, { P::Cup, 0.95f }, { P::Curl, -52 }, { P::Stalk, 0 }, { P::Fold, 0 }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::SizeVary, 0.05f }, { P::Pattern, N(Pattern::Petal) }, { P::Translucent, 0.45f }, { P::Detail, 2 } }, { { 0.75f, 0.06f, 0.012f }, { 0.85f, 0.36f, 0.02f } });
			Add(r, Kind::Stem, "Stamens", heart, { { P::Amount, 6 }, { P::Group, 6 }, { P::From, 0.05f }, { P::To, 0.1f }, { P::Length, 0.02f }, { P::Radius, 0.0008f }, { P::TipRadius, 1 }, { P::End, N(StemEnd::Round) }, { P::Angle, 24 }, { P::AngleEnd, 24 }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.05f, 0.02f, 0.04f } });
			Photo(r, "Petals", "BroadPetal", 1, 0.72f, { { P::Roughness, 0.7f } });
		}
		void Lavender(Recipe& r) {
			const auto stalk = Stalk(r, 0.42f, 0.0013f, 30);
			r.Find(stalk)->Set(P::AngleEnd, 34);
			Add(r, Kind::Leaf, "Leaves", stalk, { { P::Amount, 14 }, { P::Group, 2 }, { P::To, 0.35f }, { P::Length, 0.045f }, { P::Width, 0.09f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 40 } }, { { 0.17f, 0.22f, 0.13f }, { 0.25f, 0.28f, 0.19f } });
			Add(r, Kind::Body, "Flowers", stalk, { { P::Amount, 60 }, { P::Group, 6 }, { P::Turn, 30 }, { P::From, 0.76f }, { P::To, 1 }, { P::Length, 0.009f }, { P::Width, 0.0048f }, { P::Angle, 52 }, { P::AngleEnd, 20 }, { P::SizeVary, 0.25f }, { P::Pattern, N(Pattern::Petal) }, { P::Detail, 0.3f } }, { { 0.2f, 0.09f, 0.5f }, { 0.32f, 0.17f, 0.62f } }, { { 0.75f, 1, 1, 0.9f, 0.6f } });
		}

		// ------------------------------------------------------------------ trees

		void Oak(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Knots, 9 }, { P::KnotSize, 0.34f }, { P::KnotHoles, 0.3f }, { P::Twist, 0.12f }, { P::Length, 9.5f }, { P::Radius, 0.42f }, { P::TipRadius, 0.16f }, { P::Flare, 0.7f }, { P::FlareHeight, 1.8f }, { P::Ridges, 7 }, { P::RidgeDepth, 0.08f }, { P::RidgeRise, 0.35f }, { P::Lumps, 0.16f }, { P::LumpSize, 1.6f }, { P::Forks, 2 }, { P::ForkAngle, 52 }, { P::Wander, 28 }, { P::WanderSize, 3 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 3 }, { P::Growth, 0.25f } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Knots, 3 }, { P::KnotSize, 0.4f }, { P::Amount, 11 }, { P::From, 0.34f }, { P::To, 0.97f }, { P::Length, 0.52f }, { P::Radius, 0.5f }, { P::TipRadius, 0.14f }, { P::Angle, 74 }, { P::AngleEnd, 38 }, { P::AngleVary, 12 }, { P::Light, 0.22f }, { P::Weight, 0.1f }, { P::Forks, 1 }, { P::ForkAngle, 45 }, { P::Wander, 42 }, { P::WanderSize, 4 }, { P::SizeVary, 0.2f }, { P::Lumps, 0.12f } }, {}, { { 1, 1.05f, 0.95f, 0.8f, 0.5f } });
			const auto branch = Add(r, Kind::Stem, "Branches", limb, { { P::Amount, 13 }, { P::From, 0.22f }, { P::Length, 0.36f }, { P::Radius, 0.45f }, { P::Angle, 55 }, { P::AngleEnd, 36 }, { P::AngleVary, 14 }, { P::Light, 0.28f }, { P::Wander, 38 }, { P::WanderSize, 3 }, { P::SizeVary, 0.25f } }, {}, { { 0.8f, 1, 1, 0.85f, 0.6f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", branch, { { P::Amount, 7 }, { P::From, 0.25f }, { P::Length, 0.42f }, { P::Radius, 0.45f }, { P::Angle, 50 }, { P::AngleEnd, 30 }, { P::AngleVary, 15 }, { P::Light, 0.2f }, { P::Wander, 25 }, { P::SizeVary, 0.25f }, { P::Detail, 0.5f } });
			Add(r, Kind::Leaf, "Leaves", twig, { { P::Amount, 9 }, { P::From, 0.25f }, { P::Length, 0.2f }, { P::Width, 0.6f }, { P::Outline, N(Outline::Lobed) }, { P::Lobes, 4 }, { P::LobeDepth, 0.5f }, { P::Angle, 58 }, { P::AngleEnd, 30 }, { P::AngleVary, 22 }, { P::SizeVary, 0.25f }, { P::Round, 0.55f }, { P::Detail, 0.16f } }, { { 0.055f, 0.13f, 0.022f }, { 0.17f, 0.22f, 0.045f } });
			Photo(r, "Trunk", "OakBark");
			Photo(r, "Limbs", "OakBark");
			Photo(r, "Branches", "OakBark");
			Photo(r, "Twigs", "CherryBark", 0.5f, 0, { { P::Shade, 0.3f }, { P::Amount, 10 }, { P::Detail, 0.28f } });
			Photo(r, "Leaves", "OakLeaf", 0.75f, 0.62f, { { P::Detail, 0.18f }, { P::Length, 0.17f }, { P::Amount, 15 }, { P::Shade, 0.2f } });
			Tune(r, "Limbs", { { P::Collar, 0.7f }, { P::Pipe, 2.3f }, { P::Radius, 0.62f } });
			Tune(r, "Branches", { { P::Collar, 0.6f }, { P::LightSeek, 0.35f } });
			Tune(r, "Twigs", { { P::Collar, 0.4f }, { P::Dead, 0.07f } });
			Off(r, { Parmelina(r, limb, 0, 10), Xanthoria(r, limb, 0, 5), Evernia(r, limb, 0, 3) });
		}
		// Its leaves: dark and glossy above, grey felt below
		constexpr glm::vec3 kHolmGreen{ 0.085f, 0.115f, 0.036f }, kHolmLight{ 0.135f, 0.17f, 0.058f }, kHolmFelt{ 0.3f, 0.35f, 0.2f };
		// Acorns with their scaly cup over a third of them
		void Acorns(Recipe& r, uint32_t twig, float amount) {
			const auto acorn = Add(r, Kind::Body, "Acorns", twig, { { P::Amount, amount }, { P::From, 0.55f }, { P::To, 0.95f }, { P::Form, N(BodyForm::Ball) }, { P::Length, 0.028f }, { P::Width, 0.013f }, { P::Angle, 75 }, { P::AngleEnd, 55 }, { P::AngleVary, 25 }, { P::SizeVary, 0.2f }, { P::Roughness, 0.3f }, { P::Translucent, 0 }, { P::Detail, 0.15f } },
				{ { 0.17f, 0.11f, 0.025f }, { 0.2f, 0.16f, 0.05f } });
			Add(r, Kind::Body, "Cups", acorn, { { P::From, 0 }, { P::To, 0 }, { P::Form, N(BodyForm::Cup) }, { P::Length, 0.012f }, { P::Width, 0.0145f }, { P::Thick, 0.15f }, { P::Lumps, 0.3f }, { P::LumpSize, 0.35f }, { P::SizeVary, 0.05f }, { P::AngleVary, 0 }, { P::Pattern, N(Pattern::Stone) }, { P::Roughness, 0.85f }, { P::Translucent, 0 }, { P::Detail, 0.2f } },
				{ { 0.16f, 0.12f, 0.06f }, { 0.1f, 0.07f, 0.03f }, { 0.14f, 0.1f, 0.05f } }, {}, { { 0.75f, 1, 1.02f, 1.02f, 0.98f } });
		}
		// Bark in small square plates: the oak scan, small and grey
		void HolmBark(Recipe& r, std::initializer_list<const char*> names) {
			for (const char* name : names) Photo(r, name, "OakBark", 0.5f, 0, { { P::PatternSize, 0.36f }, { P::Relief, 1.15f } }, { { 0.09f, 0.083f, 0.073f } });
		}
		void HolmOak(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 2.15f }, { P::Radius, 0.4f }, { P::TipRadius, 0.92f }, { P::Flare, 0.55f }, { P::FlareHeight, 1.5f }, { P::Ridges, 5 }, { P::RidgeDepth, 0.035f }, { P::Lumps, 0.18f }, { P::LumpSize, 1.4f }, { P::Knots, 4 }, { P::KnotSize, 0.3f }, { P::Wander, 14 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 3 }, { P::End, N(StemEnd::Round) }, { P::Crown, N(CrownShape::Dome) }, { P::CrownWidth, 11.4f }, { P::CrownHeight, 4.9f }, { P::CrownBase, 2.0f }, { P::CrownFill, 0.55f }, { P::CrownRough, 0.2f } });
			// (they leave it at several heights: the low ones level, the high ones up, and the crown is a dome)
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Amount, 9 }, { P::From, 0.86f }, { P::To, 1 }, { P::Turn, 137.5f }, { P::Length, 2.35f }, { P::Radius, 0.42f }, { P::TipRadius, 0.14f }, { P::Angle, 65 }, { P::AngleEnd, 28 }, { P::AngleVary, 8 }, { P::Light, 0.13f }, { P::Forks, 1 }, { P::ForkAngle, 46 }, { P::Wander, 36 }, { P::WanderSize, 3.5f }, { P::Lumps, 0.12f }, { P::Knots, 2 }, { P::Collar, 1.0f }, { P::SizeVary, 0.12f } });
			const auto branch = Add(r, Kind::Stem, "Branches", limb, { { P::Amount, 15 }, { P::From, 0.18f }, { P::Length, 0.48f }, { P::Radius, 0.6f }, { P::TipRadius, 0.18f }, { P::Pipe, 2.3f }, { P::Angle, 72 }, { P::AngleEnd, 50 }, { P::AngleVary, 16 }, { P::Light, 0.02f }, { P::Wander, 45 }, { P::WanderSize, 3 }, { P::SizeVary, 0.25f }, { P::Collar, 0.6f }, { P::LightSeek, 0.15f }, { P::Browse, 1.8f } }, {}, { { 0.9f, 1, 1, 0.9f, 0.65f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", branch, { { P::Amount, 15 }, { P::From, 0.15f }, { P::Length, 0.22f }, { P::Radius, 0.45f }, { P::Angle, 68 }, { P::AngleEnd, 35 }, { P::AngleVary, 30 }, { P::Light, 0.06f }, { P::Wander, 35 }, { P::SizeVary, 0.3f }, { P::Collar, 0.3f }, { P::Detail, 0.07f }, { P::Browse, 1.8f } });
			// (thick tufts of them, their dark faces to the sky: the grey felt is seen from below)
			Add(r, Kind::Leaf, "Leaves", twig, { { P::Amount, 95 }, { P::Turn, 137.5f }, { P::From, 0.1f }, { P::Length, 0.11f }, { P::Width, 0.66f }, { P::Outline, N(Outline::Elliptic) }, { P::Angle, 75 }, { P::AngleEnd, 40 }, { P::AngleVary, 60 }, { P::SizeVary, 0.25f }, { P::Curl, 16 }, { P::Fold, 8 }, { P::FaceLight, 0.55f }, { P::Round, 0.5f }, { P::Detail, 0.12f }, { P::Shade, 0.05f }, { P::Browse, 1.8f }, { P::Roughness, 0.75f }, { P::Translucent, 0.75f }, { P::Underside, 0.8f } },
				{ kHolmGreen, kHolmLight, kHolmFelt });
			Photo(r, "Leaves", "LaurelLeaf", 0.85f, 0.5f, { { P::Detail, 0.25f }, { P::Amount, 105 }, { P::Length, 0.09f }, { P::Shade, 0.1f }, { P::Roughness, 0.7f } });
			Acorns(r, branch, 2);
			HolmBark(r, { "Trunk", "Limbs", "Branches" });
			// (thick on the trunk, looser up the limbs)
			const auto grey = Parmelina(r, trunk, 0, 62), high = Parmelina(r, trunk, 1, 6);
			for (const uint32_t id : { grey, high }) { r.Find(id)->Set(P::Relief, 1.8f).Set(P::Detail, id == grey ? 0.3f : 0.2f).Set(P::SizeVary, 0.75f); r.Find(id)->Colors[0] = { 0.4f, 0.45f, 0.36f }; }
			r.Find(grey)->Set(P::Lowest, 0.15f);
			const auto gold = Xanthoria(r, trunk, 2, 4);
			const auto lime = Flavoparmelia(r, trunk, 16);
			const auto hanging = Evernia(r, limb, 1, 8);
			// (the grey crusts go last: they fill what the leafy ones leave)
			const auto crust = Crust(r, "Lecanora", trunk, 20, { 0.3f, 0.32f, 0.27f }, { 0.1f, 0.075f, 0.05f });
			r.Find(gold)->Set(P::Compass, 0.4f).Set(P::CompassWay, 160).Set(P::Across, 0.065f).Set(P::Cups, 0.15f).Set(P::Detail, 0.25f);
			r.Find(lime)->Set(P::Detail, 0.4f).Set(P::SizeVary, 0.75f);
			r.Find(gold)->Set(P::SizeVary, 0.7f);
			r.Find(hanging)->Set(P::Detail, 0.6f);
			r.Find(crust)->Set(P::Reach, 1).Set(P::Across, 0.08f).Set(P::Cups, 0).Set(P::Detail, 0.3f);
		}
		void YoungHolmOak(Recipe& r) {
			const auto stem = Add(r, Kind::Stem, "Stems", 0, { { P::Amount, 5 }, { P::Area, 0.18f }, { P::Length, 1.9f }, { P::Radius, 0.035f }, { P::TipRadius, 0.2f }, { P::Angle, 6 }, { P::AngleEnd, 40 }, { P::Light, 0.3f }, { P::Forks, 1 }, { P::ForkAngle, 40 }, { P::Wander, 30 }, { P::SizeVary, 0.25f }, { P::Crown, N(CrownShape::Dome) }, { P::CrownWidth, 2.3f }, { P::CrownHeight, 1.9f }, { P::CrownBase, 0.3f }, { P::CrownFill, 0.5f }, { P::CrownRough, 0.3f } });
			const auto branch = Add(r, Kind::Stem, "Branches", stem, { { P::Amount, 14 }, { P::From, 0.1f }, { P::Length, 0.36f }, { P::Radius, 0.5f }, { P::Angle, 64 }, { P::AngleEnd, 40 }, { P::Light, 0.2f }, { P::Wander, 35 }, { P::SizeVary, 0.3f }, { P::Collar, 0.5f }, { P::Dead, 0.06f } });
			// (young ones are spiny)
			Add(r, Kind::Leaf, "Leaves", branch, { { P::Amount, 55 }, { P::From, 0.1f }, { P::Length, 0.048f }, { P::Width, 0.62f }, { P::Outline, N(Outline::Lobed) }, { P::Lobes, 5 }, { P::LobeDepth, 0.34f }, { P::Angle, 60 }, { P::AngleEnd, 38 }, { P::AngleVary, 28 }, { P::SizeVary, 0.25f }, { P::Ruffle, 0.2f }, { P::Ruffles, 3 }, { P::Detail, 0.2f }, { P::Round, 0.4f }, { P::Roughness, 0.34f }, { P::Translucent, 0.25f }, { P::Underside, 0.8f } },
				{ kHolmGreen, kHolmLight, kHolmFelt });
			HolmBark(r, { "Stems", "Branches" });
			Off(r, { Xanthoria(r, stem, 0, 10), Parmelina(r, stem, 0, 12) });
		}
		void Maple(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Knots, 7 }, { P::KnotSize, 0.28f }, { P::KnotHoles, 0.1f }, { P::Length, 11 }, { P::Radius, 0.3f }, { P::TipRadius, 0.12f }, { P::Flare, 0.6f }, { P::FlareHeight, 1.8f }, { P::Lumps, 0.1f }, { P::Forks, 1 }, { P::ForkAngle, 34 }, { P::Wander, 16 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 3 }, { P::Growth, 0.15f } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Amount, 26 }, { P::From, 0.24f }, { P::To, 0.98f }, { P::Length, 0.42f }, { P::Radius, 0.42f }, { P::TipRadius, 0.14f }, { P::Angle, 62 }, { P::AngleEnd, 30 }, { P::AngleVary, 10 }, { P::Light, 0.3f }, { P::Forks, 1 }, { P::ForkAngle, 40 }, { P::Wander, 28 }, { P::SizeVary, 0.18f } }, {}, { { 0.95f, 1.1f, 1, 0.75f, 0.4f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", limb, { { P::Amount, 24 }, { P::Group, 2 }, { P::Turn, 90 }, { P::From, 0.2f }, { P::Length, 0.3f }, { P::Radius, 0.4f }, { P::Angle, 52 }, { P::AngleEnd, 34 }, { P::Light, 0.3f }, { P::Wander, 20 }, { P::SizeVary, 0.25f }, { P::Detail, 0.5f } });
			Add(r, Kind::Leaf, "Leaves", twig, { { P::Amount, 16 }, { P::Group, 2 }, { P::Turn, 90 }, { P::From, 0.15f }, { P::Length, 0.2f }, { P::Angle, 62 }, { P::AngleEnd, 40 }, { P::AngleVary, 22 }, { P::Weight, 0.25f }, { P::SizeVary, 0.25f }, { P::Round, 0.5f }, { P::FaceLight, 0.55f } }, { { 0.07f, 0.17f, 0.025f }, { 0.18f, 0.24f, 0.04f } });
			Photo(r, "Trunk", "AshBark");
			Photo(r, "Limbs", "AshBark");
			Photo(r, "Twigs", "CherryBark", 0.4f, 0, { { P::Shade, 0.35f } });
			Photo(r, "Leaves", "MapleLeaf", 0.65f, 0.78f, { { P::Detail, 0.35f }, { P::Amount, 22 }, { P::Shade, 0.15f } });
			Tune(r, "Limbs", { { P::Collar, 0.6f }, { P::Pipe, 2.3f }, { P::Radius, 0.55f } });
			Tune(r, "Twigs", { { P::Collar, 0.4f }, { P::Dead, 0.05f } });
			Off(r, { Parmelina(r, trunk, 1, 9), Crust(r, "Lecanora", trunk, 25, { 0.54f, 0.53f, 0.46f }, { 0.35f, 0.2f, 0.09f }) });
		}
		void Birch(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 13 }, { P::Radius, 0.15f }, { P::TipRadius, 0.08f }, { P::Flare, 0.35f }, { P::Wander, 14 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 3 }, { P::Pattern, N(Pattern::SmoothBark) }, { P::Roughness, 0.6f } }, { { 0.66f, 0.63f, 0.57f }, { 0.2f, 0.2f, 0.1f }, { 0.035f, 0.03f, 0.026f } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Amount, 34 }, { P::From, 0.28f }, { P::To, 0.99f }, { P::Length, 0.25f }, { P::Radius, 0.34f }, { P::Angle, 48 }, { P::AngleEnd, 30 }, { P::Weight, 0.35f }, { P::Wander, 18 }, { P::SizeVary, 0.2f }, { P::Pattern, N(Pattern::SmoothBark) } }, { { 0.3f, 0.26f, 0.22f }, { 0.2f, 0.2f, 0.1f }, { 0.05f, 0.04f, 0.035f } }, { { 0.85f, 1.1f, 1, 0.7f, 0.3f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", limb, { { P::Amount, 17 }, { P::From, 0.2f }, { P::Length, 0.42f }, { P::Radius, 0.35f }, { P::Angle, 55 }, { P::AngleEnd, 40 }, { P::Weight, 0.85f }, { P::Wander, 10 }, { P::SizeVary, 0.3f }, { P::Detail, 0.5f } }, { { 0.1f, 0.06f, 0.04f } });
			Add(r, Kind::Leaf, "Leaves", twig, { { P::Amount, 26 }, { P::From, 0.1f }, { P::Length, 0.115f }, { P::Width, 0.75f }, { P::Outline, N(Outline::Drop) }, { P::Stalk, 0.25f }, { P::Angle, 60 }, { P::AngleEnd, 50 }, { P::AngleVary, 30 }, { P::Weight, 0.4f }, { P::Detail, 0.15f }, { P::Translucent, 0.55f } }, { { 0.1f, 0.2f, 0.03f }, { 0.28f, 0.3f, 0.05f } });
			Photo(r, "Trunk", "BirchBark");
			Photo(r, "Limbs", "BirchBark", 0.4f);
			Photo(r, "Twigs", "CherryBark", 0.6f, 0, { { P::Amount, 22 } });
			Photo(r, "Leaves", "BirchLeaf", 0.6f, 0.5f, { { P::Detail, 0.35f }, { P::Length, 0.11f }, { P::Amount, 40 } });
		}
		void Pine(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 17 }, { P::Radius, 0.27f }, { P::TipRadius, 0.04f }, { P::Flare, 0.35f }, { P::Lumps, 0.06f }, { P::Wander, 5 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 1 } }, { { 0.2f, 0.115f, 0.07f } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Amount, 100 }, { P::Group, 5 }, { P::Turn, 36 }, { P::From, 0.13f }, { P::To, 0.995f }, { P::Length, 0.27f }, { P::Radius, 0.27f }, { P::Angle, 98 }, { P::AngleEnd, 42 }, { P::AngleVary, 7 }, { P::Weight, 0.12f }, { P::Light, 0.16f }, { P::Wander, 10 }, { P::SizeVary, 0.16f } }, { { 0.16f, 0.1f, 0.065f } }, { { 1, 0.86f, 0.62f, 0.36f, 0.05f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", limb, { { P::Amount, 22 }, { P::Group, 2 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.12f }, { P::Length, 0.27f }, { P::Radius, 0.34f }, { P::Angle, 58 }, { P::AngleEnd, 40 }, { P::Weight, 0.12f }, { P::SizeVary, 0.2f }, { P::Detail, 0.4f } }, { { 0.13f, 0.085f, 0.05f } }, { { 0.8f, 1, 0.85f, 0.6f, 0.25f } });
			Add(r, Kind::Leaf, "Needles", twig, { { P::Amount, 13 }, { P::Length, 0.42f }, { P::Width, 0.55f }, { P::Outline, N(Outline::Strip) }, { P::Pattern, N(Pattern::Needles) }, { P::Lobes, 26 }, { P::Angle, 42 }, { P::AngleEnd, 12 }, { P::AngleVary, 12 }, { P::Stalk, 0 }, { P::Fold, 14 }, { P::Curl, 12 }, { P::FaceLight, 0.25f }, { P::Round, 0.4f }, { P::SizeVary, 0.2f }, { P::Translucent, 0.15f }, { P::Detail, 0.4f } }, { { 0.022f, 0.07f, 0.028f }, { 0.07f, 0.13f, 0.042f } });
			Photo(r, "Trunk", "PineBark");
			Photo(r, "Limbs", "FirBark");
			Photo(r, "Twigs", "FirBark");
			Photo(r, "Needles", "FirTwig", 0.35f, 0.95f, { { P::Detail, 0.4f }, { P::Length, 0.55f }, { P::Amount, 11 }, { P::AngleVary, 18 }, { P::Shade, 0.25f } });
		}
		void Sequoia(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 78 }, { P::Radius, 3.1f }, { P::TipRadius, 0.06f }, { P::Flare, 0.85f }, { P::FlareHeight, 1.5f }, { P::Ridges, 19 }, { P::RidgeDepth, 0.13f }, { P::RidgeRise, 0.9f }, { P::Lumps, 0.09f }, { P::LumpSize, 1.8f }, { P::Wander, 3 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 0.5f }, { P::Growth, 0.2f }, { P::Detail, 1.6f }, { P::PatternSize, 2.4f } }, { { 0.25f, 0.105f, 0.055f }, { 0.075f, 0.11f, 0.03f }, { 0.4f, 0.17f, 0.08f } }, {}, { { 1, 0.84f, 0.8f, 0.78f, 0.7f } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Amount, 74 }, { P::From, 0.42f }, { P::To, 0.99f }, { P::Length, 0.115f }, { P::Radius, 0.2f }, { P::Angle, 95 }, { P::AngleEnd, 55 }, { P::AngleVary, 12 }, { P::Light, 0.3f }, { P::Weight, 0.25f }, { P::Forks, 1 }, { P::Wander, 45 }, { P::WanderSize, 3 }, { P::SizeVary, 0.35f } }, { { 0.2f, 0.09f, 0.05f } }, { { 0.85f, 1, 0.95f, 0.75f, 0.35f } });
			const auto twig = Add(r, Kind::Stem, "Twigs", limb, { { P::Amount, 15 }, { P::From, 0.35f }, { P::Length, 0.23f }, { P::Radius, 0.3f }, { P::Angle, 60 }, { P::AngleEnd, 35 }, { P::Weight, 0.2f }, { P::Wander, 25 }, { P::SizeVary, 0.3f }, { P::Detail, 0.4f } }, { { 0.17f, 0.09f, 0.05f } });
			Add(r, Kind::Leaf, "Sprays", twig, { { P::Amount, 17 }, { P::From, 0.1f }, { P::Length, 0.8f }, { P::Width, 0.42f }, { P::Outline, N(Outline::Strip) }, { P::Pattern, N(Pattern::Needles) }, { P::Lobes, 18 }, { P::Angle, 55 }, { P::AngleEnd, 30 }, { P::AngleVary, 25 }, { P::Stalk, 0 }, { P::Fold, 16 }, { P::Weight, 0.35f }, { P::SizeVary, 0.3f }, { P::Round, 0.6f }, { P::Detail, 0.3f }, { P::Translucent, 0.2f } }, { { 0.035f, 0.095f, 0.026f }, { 0.11f, 0.165f, 0.045f } });
			Photo(r, "Trunk", "SequoiaBark", 0, 0, { { P::PatternSize, 1.6f }, { P::RidgeDepth, 0.1f } });
			Photo(r, "Limbs", "SequoiaBark");
			Photo(r, "Twigs", "SequoiaBark");
			Photo(r, "Sprays", "FirTwig", 0.45f, 0.85f, { { P::Length, 1.0f }, { P::Shade, 0.3f } });
		}
		void Palm(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 7.5f }, { P::Radius, 0.17f }, { P::TipRadius, 0.75f }, { P::Flare, 0.7f }, { P::FlareHeight, 1.6f }, { P::Bend, 24 }, { P::Wander, 9 }, { P::Angle, 9 }, { P::AngleEnd, 9 }, { P::AngleVary, 4 }, { P::End, N(StemEnd::Round) } }, { { 0.24f, 0.19f, 0.14f }, { 0.1f, 0.13f, 0.05f } });
			Add(r, Kind::Plate, "Old leaf feet", trunk, { { P::Amount, 90 }, { P::From, 0.03f }, { P::To, 0.99f }, { P::Length, 0.13f }, { P::Width, 0.2f }, { P::Lift, 26 }, { P::Thick, 0.6f }, { P::Ragged, 0.35f }, { P::Detail, 0.4f } }, { { 0.25f, 0.19f, 0.13f }, { 0.1f, 0.13f, 0.05f }, { 0.3f, 0.22f, 0.14f } });
			const auto frond = Add(r, Kind::Stem, "Fronds", trunk, { { P::Amount, 24 }, { P::From, 0.965f }, { P::To, 1 }, { P::Length, 0.42f }, { P::Radius, 0.17f }, { P::TipRadius, 0.15f }, { P::Angle, 118 }, { P::AngleEnd, 12 }, { P::AngleVary, 7 }, { P::Weight, 0.62f }, { P::Wander, 4 }, { P::SizeVary, 0.12f }, { P::Flat, 0.4f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.17f, 0.2f, 0.06f } });
			Add(r, Kind::Leaf, "Leaflets", frond, { { P::Amount, 110 }, { P::Group, 2 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.12f }, { P::Length, 0.62f }, { P::Width, 0.055f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 66 }, { P::AngleEnd, 22 }, { P::AngleVary, 5 }, { P::Fold, 28 }, { P::Weight, 0.32f }, { P::Stalk, 0 }, { P::FaceLight, 0.5f }, { P::SizeVary, 0.08f }, { P::Round, 0.15f }, { P::Roughness, 0.38f }, { P::Detail, 0.6f } }, { { 0.075f, 0.16f, 0.03f }, { 0.24f, 0.27f, 0.07f } }, { { 0.55f, 1, 1, 0.75f, 0.35f } });
			Photo(r, "Trunk", "PalmBark");
			Photo(r, "Old leaf feet", "PalmBark", 0.5f);
			Photo(r, "Leaflets", "GrassBlade", 0.7f, 0.06f, { { P::Detail, 0.5f } });
		}
		void Willow(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 7.5f }, { P::Radius, 0.36f }, { P::TipRadius, 0.25f }, { P::Flare, 0.5f }, { P::Forks, 2 }, { P::ForkAngle, 58 }, { P::Wander, 25 }, { P::Lumps, 0.14f }, { P::Angle, 0 }, { P::AngleEnd, 0 } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Amount, 13 }, { P::From, 0.35f }, { P::Length, 0.48f }, { P::Radius, 0.42f }, { P::Angle, 52 }, { P::AngleEnd, 30 }, { P::Light, 0.2f }, { P::Wander, 25 }, { P::SizeVary, 0.2f } });
			const auto whip = Add(r, Kind::Stem, "Whips", limb, { { P::Amount, 17 }, { P::From, 0.25f }, { P::Length, 1.05f }, { P::Radius, 0.14f }, { P::TipRadius, 0.3f }, { P::Angle, 60 }, { P::AngleEnd, 45 }, { P::Weight, 1 }, { P::Creep, 0.05f }, { P::Wander, 12 }, { P::SizeVary, 0.3f }, { P::Detail, 0.5f } }, { { 0.2f, 0.2f, 0.07f } });
			Add(r, Kind::Leaf, "Leaves", whip, { { P::Amount, 60 }, { P::From, 0.08f }, { P::Length, 0.2f }, { P::Width, 0.15f }, { P::Outline, N(Outline::Lance) }, { P::Angle, 38 }, { P::AngleEnd, 25 }, { P::Weight, 0.5f }, { P::AngleVary, 15 }, { P::Detail, 0.12f } }, { { 0.12f, 0.2f, 0.045f }, { 0.25f, 0.3f, 0.09f } });
			Photo(r, "Trunk", "WillowBark");
			Photo(r, "Limbs", "WillowBark");
			Photo(r, "Whips", "CherryBark", 0.7f, 0, { { P::Amount, 22 } });
			Photo(r, "Leaves", "WillowLeaf", 0.75f, 0.2f, { { P::Detail, 0.2f }, { P::Length, 0.17f }, { P::Amount, 90 } });
		}
		void Sapling(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 2.4f }, { P::Radius, 0.022f }, { P::Wander, 14 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::Pattern, N(Pattern::SmoothBark) } }, { { 0.2f, 0.16f, 0.11f }, { 0.1f, 0.14f, 0.05f }, { 0.08f, 0.06f, 0.04f } });
			const auto limb = Add(r, Kind::Stem, "Branches", trunk, { { P::Amount, 17 }, { P::From, 0.28f }, { P::Length, 0.34f }, { P::Radius, 0.45f }, { P::Angle, 55 }, { P::AngleEnd, 35 }, { P::Light, 0.3f }, { P::SizeVary, 0.2f } }, { { 0.2f, 0.16f, 0.11f } }, { { 1, 1, 0.85f, 0.6f, 0.35f } });
			Add(r, Kind::Leaf, "Leaves", limb, { { P::Amount, 10 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.15f }, { P::Length, 0.1f }, { P::Width, 0.95f }, { P::Outline, N(Outline::Hand) }, { P::Lobes, 5 }, { P::LobeDepth, 0.5f }, { P::Stalk, 0.3f }, { P::Angle, 60 }, { P::AngleEnd, 35 }, { P::AngleVary, 25 }, { P::FaceLight, 0.55f } }, { { 0.4f, 0.07f, 0.012f }, { 0.5f, 0.24f, 0.02f } });
			Photo(r, "Trunk", "CherryBark");
			Photo(r, "Branches", "CherryBark");
			Photo(r, "Leaves", "MapleLeafAutumn", 0, 0.68f, { { P::Length, 0.13f } });
		}

		// ------------------------------------------------------------------ dead wood

		void FallenTrunk(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 4.6f }, { P::Radius, 0.34f }, { P::TipRadius, 0.78f }, { P::Angle, 90 }, { P::AngleEnd, 90 }, { P::AngleVary, 0 }, { P::Sink, 0.14f }, { P::Wander, 5 }, { P::Lumps, 0.22f }, { P::LumpSize, 1.3f }, { P::End, N(StemEnd::Broken) }, { P::Hollow, 0.72f }, { P::Tunnel, 1 }, { P::Splinters, 1.6f }, { P::Open, 0.3f }, { P::OpenAt, 0.72f }, { P::OpenLength, 0.36f }, { P::Knots, 9 }, { P::KnotSize, 0.42f }, { P::KnotHoles, 0.5f }, { P::Splits, 5 }, { P::SplitDepth, 0.3f }, { P::Bare, 0.3f }, { P::Growth, 0.55f }, { P::Pattern, N(Pattern::Wood) } }, { { 0.3f, 0.2f, 0.115f }, { 0.07f, 0.12f, 0.025f }, { 0.26f, 0.15f, 0.075f } });
			Add(r, Kind::Plate, "Loose bark", trunk, { { P::Place, kSkin }, { P::Amount, 16 }, { P::Length, 0.5f }, { P::Width, 0.26f }, { P::Lift, 9 }, { P::Curl, 16 }, { P::Ragged, 0.75f }, { P::Thick, 0.45f }, { P::SizeVary, 0.4f }, { P::Growth, 0.4f } });
			Add(r, Kind::Stem, "Broken branches", trunk, { { P::Amount, 6 }, { P::From, 0.25f }, { P::To, 0.95f }, { P::Length, 0.13f }, { P::Radius, 0.32f }, { P::TipRadius, 0.7f }, { P::End, N(StemEnd::Broken) }, { P::Angle, 60 }, { P::AngleEnd, 50 }, { P::Wander, 20 }, { P::SizeVary, 0.5f }, { P::Lumps, 0.1f } });
			Add(r, Kind::Body, "Shelf mushrooms", trunk, { { P::Place, kSkin }, { P::Amount, 24 }, { P::FacingUp, -0.35f }, { P::From, 0.35f }, { P::To, 0.8f }, { P::Form, N(BodyForm::Shelf) }, { P::Length, 0.035f }, { P::Width, 0.15f }, { P::Sink, 0.1f }, { P::SizeVary, 0.5f }, { P::Lumps, 0.4f }, { P::Pattern, N(Pattern::Bands) } }, { { 0.24f, 0.12f, 0.05f }, { 0.5f, 0.34f, 0.18f }, { 0.68f, 0.6f, 0.46f } });
			Add(r, Kind::Leaf, "Moss", trunk, { { P::Place, kSkin }, { P::Amount, 400 }, { P::FacingUp, 0.55f }, { P::Length, 0.028f }, { P::Width, 0.16f }, { P::Outline, N(Outline::Needle) }, { P::Angle, 38 }, { P::SizeVary, 0.5f }, { P::Stalk, 0 }, { P::Round, 0 } }, { { 0.06f, 0.13f, 0.02f }, { 0.16f, 0.22f, 0.04f } });
			Add(r, Kind::Plate, "Bark on the ground", 0, { { P::Amount, 9 }, { P::Area, 1.5f }, { P::Radius, 0.3f }, { P::Length, 0.34f }, { P::Width, 0.2f }, { P::Lift, 6 }, { P::Curl, 20 }, { P::Ragged, 0.8f }, { P::SizeVary, 0.5f } });
			Photo(r, "Trunk", "MossyBark");
			Photo(r, "Loose bark", "OakBark");
			Photo(r, "Bark on the ground", "OakBark");
			Photo(r, "Broken branches", "AshBark");
			Photo(r, "Moss", "MossSprig", 0.75f, 0.5f, { { P::Length, 0.05f }, { P::Detail, 0.4f } });
		}
		void HollowLog(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 5.5f }, { P::Radius, 0.62f }, { P::TipRadius, 0.85f }, { P::Angle, 90 }, { P::AngleEnd, 90 }, { P::AngleVary, 0 }, { P::Sink, 0.16f }, { P::Wander, 6 }, { P::Lumps, 0.2f }, { P::LumpSize, 1.1f }, { P::End, N(StemEnd::Broken) }, { P::Hollow, 0.82f }, { P::Tunnel, 1 }, { P::Splinters, 1.5f },
				{ P::Open, 0.62f }, { P::OpenAt, 0.9f }, { P::OpenLength, 1 }, { P::Knots, 11 }, { P::KnotSize, 0.36f }, { P::KnotHoles, 0.6f }, { P::Splits, 6 }, { P::SplitDepth, 0.25f }, { P::Bare, 0.34f }, { P::Twist, 0.15f }, { P::Growth, 0.5f }, { P::Detail, 1.2f } }, { { 0.2f, 0.14f, 0.09f }, { 0.08f, 0.13f, 0.025f }, { 0.33f, 0.215f, 0.12f } });
			Add(r, Kind::Stem, "Broken branches", trunk, { { P::Amount, 5 }, { P::From, 0.1f }, { P::To, 0.95f }, { P::Length, 0.13f }, { P::Radius, 0.24f }, { P::TipRadius, 0.75f }, { P::End, N(StemEnd::Broken) }, { P::Splinters, 2.2f }, { P::Angle, 60 }, { P::AngleEnd, 50 }, { P::Wander, 20 }, { P::SizeVary, 0.5f }, { P::Knots, 2 }, { P::Bare, 0.5f } });
			Add(r, Kind::Body, "Shelf mushrooms", trunk, { { P::Place, kSkin }, { P::Amount, 16 }, { P::FacingUp, -0.35f }, { P::From, 0.35f }, { P::To, 0.7f }, { P::Form, N(BodyForm::Shelf) }, { P::Length, 0.04f }, { P::Width, 0.19f }, { P::Sink, 0.1f }, { P::SizeVary, 0.5f }, { P::Lumps, 0.4f }, { P::Pattern, N(Pattern::Bands) } }, { { 0.24f, 0.12f, 0.05f }, { 0.5f, 0.34f, 0.18f }, { 0.68f, 0.6f, 0.46f } });
			Add(r, Kind::Leaf, "Moss", trunk, { { P::Place, kSkin }, { P::Amount, 400 }, { P::FacingUp, 0.5f }, { P::Length, 0.05f }, { P::Width, 0.16f }, { P::Angle, 38 }, { P::SizeVary, 0.5f }, { P::Stalk, 0 }, { P::Round, 0 } }, { { 0.06f, 0.13f, 0.02f }, { 0.16f, 0.22f, 0.04f } });
			Add(r, Kind::Plate, "Bark on the ground", 0, { { P::Amount, 12 }, { P::Area, 1.9f }, { P::Radius, 0.4f }, { P::Length, 0.36f }, { P::Width, 0.22f }, { P::Lift, 6 }, { P::Curl, 20 }, { P::Ragged, 0.8f }, { P::SizeVary, 0.5f } });
			Photo(r, "Trunk", "OakBark");
			Photo(r, "Bark on the ground", "OakBark");
			Photo(r, "Broken branches", "OakBark");
			Photo(r, "Moss", "MossSprig", 0.75f, 0.5f, { { P::Detail, 0.4f } });
		}
		void Snag(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 4.2f }, { P::Radius, 0.5f }, { P::TipRadius, 0.62f }, { P::Flare, 0.7f }, { P::FlareHeight, 1.3f }, { P::Ridges, 7 }, { P::RidgeDepth, 0.1f }, { P::RidgeRise, 0.4f }, { P::Lumps, 0.16f }, { P::Wander, 14 }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 4 }, { P::End, N(StemEnd::Broken) }, { P::Splinters, 4 }, { P::Hollow, 0.66f }, { P::Tunnel, 0.45f },
				{ P::Open, 0.34f }, { P::OpenAt, 0.95f }, { P::OpenLength, 0.6f }, { P::Knots, 10 }, { P::KnotSize, 0.34f }, { P::KnotHoles, 0.6f }, { P::Splits, 6 }, { P::SplitDepth, 0.4f }, { P::Bare, 0.5f }, { P::Twist, 0.35f }, { P::Growth, 0.3f } }, { { 0.2f, 0.15f, 0.1f }, { 0.08f, 0.13f, 0.03f }, { 0.4f, 0.27f, 0.16f } });
			Add(r, Kind::Stem, "Broken branches", trunk, { { P::Amount, 6 }, { P::From, 0.35f }, { P::To, 0.9f }, { P::Length, 0.2f }, { P::Radius, 0.26f }, { P::TipRadius, 0.6f }, { P::End, N(StemEnd::Broken) }, { P::Splinters, 2.5f }, { P::Angle, 66 }, { P::AngleEnd, 45 }, { P::Wander, 40 }, { P::SizeVary, 0.6f }, { P::Knots, 3 }, { P::Bare, 0.7f }, { P::Twist, 0.5f } });
			Add(r, Kind::Stem, "Roots", trunk, { { P::Amount, 7 }, { P::Group, 7 }, { P::From, 0 }, { P::To, 0.02f }, { P::Length, 0.42f }, { P::Radius, 0.36f }, { P::TipRadius, 0.12f }, { P::Angle, 96 }, { P::AngleEnd, 96 }, { P::Creep, 0.75f }, { P::Wander, 45 }, { P::SizeVary, 0.35f }, { P::Forks, 1 }, { P::Growth, 0.3f } });
			Add(r, Kind::Body, "Shelf mushrooms", trunk, { { P::Place, kSkin }, { P::Amount, 14 }, { P::FacingUp, -0.35f }, { P::From, 0.15f }, { P::To, 0.6f }, { P::Form, N(BodyForm::Shelf) }, { P::Length, 0.035f }, { P::Width, 0.17f }, { P::Sink, 0.1f }, { P::SizeVary, 0.5f }, { P::Lumps, 0.4f }, { P::Pattern, N(Pattern::Bands) } }, { { 0.24f, 0.12f, 0.05f }, { 0.5f, 0.34f, 0.18f }, { 0.68f, 0.6f, 0.46f } });
			for (const char* part : { "Trunk", "Broken branches", "Roots" }) Photo(r, part, "OakBark");
		}
		void HollowOak(Recipe& r) {
			Oak(r);
			for (Part& p : r.Parts) if (p.Name == "Trunk") p.Set(P::Radius, 0.78f).Set(P::Length, 9.0f).Set(P::Flare, 0.8f).Set(P::FlareHeight, 1.1f).Set(P::RidgeDepth, 0.12f).Set(P::Hollow, 0.7f).Set(P::Open, 0.34f).Set(P::OpenAt, 0.02f).Set(P::OpenLength, 0.42f).Set(P::Knots, 16.0f).Set(P::KnotHoles, 0.5f).Set(P::Twist, 0.25f).Set(P::Growth, 0.4f);
		}
		void Driftwood(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 2.6f }, { P::Radius, 0.13f }, { P::TipRadius, 0.35f }, { P::Flare, 0.9f }, { P::FlareHeight, 1.6f }, { P::Ridges, 5 }, { P::RidgeDepth, 0.24f }, { P::RidgeRise, 0.5f }, { P::Lumps, 0.3f }, { P::LumpSize, 1.4f }, { P::Angle, 86 }, { P::AngleEnd, 86 }, { P::Wander, 60 }, { P::WanderSize, 3 }, { P::Forks, 1 }, { P::ForkAngle, 55 }, { P::Twist, 1.3f }, { P::Creep, 0.05f }, { P::End, N(StemEnd::Round) }, { P::Knots, 12 }, { P::KnotSize, 0.45f }, { P::KnotHoles, 0.55f }, { P::Splits, 9 }, { P::SplitDepth, 0.5f }, { P::Bare, 1 }, { P::Detail, 1.3f } }, { { 0.5f, 0.46f, 0.4f }, { 0.3f, 0.28f, 0.24f }, { 0.88f, 0.8f, 0.68f } });
			Add(r, Kind::Stem, "Arms", trunk, { { P::Amount, 5 }, { P::From, 0.1f }, { P::To, 0.9f }, { P::Length, 0.32f }, { P::Radius, 0.5f }, { P::TipRadius, 0.3f }, { P::Angle, 60 }, { P::AngleEnd, 45 }, { P::Wander, 80 }, { P::WanderSize, 3 }, { P::Twist, 0.8f }, { P::End, N(StemEnd::Round) }, { P::Knots, 3 }, { P::Splits, 4 }, { P::Bare, 1 }, { P::SizeVary, 0.6f }, { P::Lumps, 0.2f } }, { { 0.5f, 0.46f, 0.4f }, { 0.3f, 0.28f, 0.24f }, { 0.88f, 0.8f, 0.68f } });
		}
		void Stump(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Stump", 0, { { P::Splits, 4 }, { P::SplitDepth, 0.35f }, { P::Knots, 2 }, { P::KnotSize, 0.35f }, { P::Length, 0.55f }, { P::Radius, 0.36f }, { P::TipRadius, 0.92f }, { P::Flare, 0.75f }, { P::FlareHeight, 0.7f }, { P::Ridges, 7 }, { P::RidgeDepth, 0.13f }, { P::Lumps, 0.12f }, { P::End, N(StemEnd::Sawn) }, { P::Angle, 0 }, { P::AngleEnd, 0 }, { P::AngleVary, 2 }, { P::Growth, 0.4f }, { P::Detail, 1.5f } });
			Add(r, Kind::Stem, "Roots", trunk, { { P::Amount, 7 }, { P::Group, 7 }, { P::From, 0.02f }, { P::To, 0.08f }, { P::Length, 2.1f }, { P::Radius, 0.34f }, { P::TipRadius, 0.12f }, { P::Angle, 96 }, { P::AngleEnd, 96 }, { P::Creep, 0.75f }, { P::Wander, 45 }, { P::WanderSize, 3 }, { P::SizeVary, 0.35f }, { P::Forks, 1 }, { P::Growth, 0.35f } });
			Add(r, Kind::Leaf, "Moss", trunk, { { P::Place, kSkin }, { P::Amount, 260 }, { P::FacingUp, 0.15f }, { P::Length, 0.022f }, { P::Width, 0.16f }, { P::Outline, N(Outline::Needle) }, { P::Angle, 35 }, { P::Stalk, 0 }, { P::Round, 0 }, { P::To, 0.7f } }, { { 0.06f, 0.13f, 0.02f }, { 0.16f, 0.22f, 0.04f } });
			Photo(r, "Stump", "OakBark");
			Photo(r, "Roots", "OakBark");
			Photo(r, "Moss", "MossSprig", 0.75f, 0.5f, { { P::Length, 0.045f }, { P::Detail, 0.4f } });
		}
		void DeadTree(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Twist, 0.8f }, { P::Knots, 14 }, { P::KnotSize, 0.38f }, { P::KnotHoles, 0.45f }, { P::Splits, 7 }, { P::SplitDepth, 0.45f }, { P::Bare, 0.62f }, { P::Length, 7 }, { P::Radius, 0.3f }, { P::TipRadius, 0.12f }, { P::Flare, 0.8f }, { P::Ridges, 6 }, { P::RidgeDepth, 0.12f }, { P::Lumps, 0.2f }, { P::Forks, 2 }, { P::ForkAngle, 60 }, { P::Wander, 45 }, { P::WanderSize, 4 }, { P::Angle, 3 }, { P::Pattern, N(Pattern::Wood) } }, { { 0.3f, 0.265f, 0.22f }, { 0.1f, 0.12f, 0.05f }, { 0.25f, 0.18f, 0.12f } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Twist, 0.6f }, { P::Knots, 4 }, { P::KnotSize, 0.45f }, { P::Bare, 0.7f }, { P::End, N(StemEnd::Broken) }, { P::Splinters, 1.4f }, { P::Amount, 10 }, { P::From, 0.3f }, { P::Length, 0.42f }, { P::Radius, 0.45f }, { P::Angle, 68 }, { P::AngleEnd, 42 }, { P::Wander, 70 }, { P::WanderSize, 4 }, { P::SizeVary, 0.4f }, { P::Pattern, N(Pattern::Wood) } }, { { 0.32f, 0.28f, 0.23f } });
			Add(r, Kind::Stem, "Twigs", limb, { { P::Amount, 9 }, { P::From, 0.2f }, { P::Length, 0.36f }, { P::Radius, 0.42f }, { P::Angle, 55 }, { P::AngleEnd, 40 }, { P::Wander, 60 }, { P::WanderSize, 3 }, { P::SizeVary, 0.4f }, { P::Pattern, N(Pattern::Wood) }, { P::Detail, 0.6f } }, { { 0.32f, 0.28f, 0.23f } });
			for (const char* part : { "Trunk", "Limbs", "Twigs" }) Photo(r, part, "AshBark", 0.7f, 0, {}, { { 0.27f, 0.245f, 0.21f }, { 0.22f, 0.2f, 0.17f } });
		}
		void Branch(Recipe& r) {
			const auto stick = Add(r, Kind::Stem, "Branch", 0, { { P::Knots, 7 }, { P::KnotSize, 0.5f }, { P::KnotHoles, 0 }, { P::Splinters, 2.2f }, { P::Bare, 0.25f }, { P::Length, 1.3f }, { P::Radius, 0.022f }, { P::TipRadius, 0.25f }, { P::Angle, 90 }, { P::AngleEnd, 90 }, { P::AngleVary, 0 }, { P::Wander, 38 }, { P::Lumps, 0.15f }, { P::End, N(StemEnd::Broken) } });
			Add(r, Kind::Stem, "Twigs", stick, { { P::Amount, 7 }, { P::From, 0.25f }, { P::Length, 0.33f }, { P::Radius, 0.5f }, { P::Angle, 45 }, { P::AngleEnd, 35 }, { P::Arrange, N(Arrange::TwoRows) }, { P::Wander, 45 }, { P::SizeVary, 0.4f }, { P::Weight, 0.12f } });
			Photo(r, "Branch", "AshBark");
			Photo(r, "Twigs", "AshBark");
		}
		void BarkPieces(Recipe& r) {
			Add(r, Kind::Plate, "Bark", 0, { { P::Amount, 7 }, { P::Area, 0.45f }, { P::Radius, 0.22f }, { P::Length, 0.42f }, { P::Width, 0.24f }, { P::Lift, 5 }, { P::Curl, 26 }, { P::Ragged, 0.7f }, { P::Thick, 0.4f }, { P::SizeVary, 0.45f }, { P::Growth, 0.25f }, { P::Detail, 1.5f } });
			Photo(r, "Bark", "PineBark");
		}

		// ------------------------------------------------------------------ from another world

		void Glowcap(Recipe& r) {
			const auto foot = Add(r, Kind::Stem, "Foot", 0, { { P::Length, 3.4f }, { P::Radius, 0.2f }, { P::TipRadius, 0.5f }, { P::Flare, 1.2f }, { P::Ridges, 9 }, { P::RidgeDepth, 0.25f }, { P::Bend, 16 }, { P::Wander, 18 }, { P::Angle, 4 }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) }, { P::Translucent, 0.3f }, { P::Glow, 1.4f }, { P::GlowAt, N(GlowAt::Veins) } }, { { 0.16f, 0.13f, 0.26f }, { 0.08f, 0.2f, 0.3f }, { 0.1f, 0.1f, 0.2f }, { 0.12f, 0.7f, 1 } });
			const auto cap = Add(r, Kind::Body, "Cap", foot, { { P::Place, kTip }, { P::Form, N(BodyForm::Cap) }, { P::Length, 0.9f }, { P::Width, 3 }, { P::Ribs, 40 }, { P::RibDepth, 0.3f }, { P::AngleVary, 8 }, { P::Lumps, 0.12f }, { P::Translucent, 0.4f }, { P::Glow, 5 }, { P::GlowAt, N(GlowAt::Spots) }, { P::Pulse, 0.5f }, { P::Detail, 1.5f } }, { { 0.1f, 0.05f, 0.3f }, { 0.35f, 0.06f, 0.4f }, { 0.12f, 0.45f, 0.6f }, { 0.12f, 0.75f, 1 } });
			Add(r, Kind::Stem, "Threads", cap, { { P::Amount, 42 }, { P::Group, 42 / 6 }, { P::From, 0.01f }, { P::To, 0.03f }, { P::Length, 1.3f }, { P::Radius, 0.009f }, { P::TipRadius, 0.6f }, { P::End, N(StemEnd::Round) }, { P::Angle, 120 }, { P::AngleEnd, 120 }, { P::Weight, 1 }, { P::Wander, 25 }, { P::SizeVary, 0.5f }, { P::Pattern, N(Pattern::Flesh) }, { P::Glow, 7 }, { P::GlowAt, N(GlowAt::Tips) }, { P::Pulse, 0.6f } }, { { 0.1f, 0.12f, 0.3f }, { 0.1f, 0.2f, 0.4f }, { 0.1f, 0.2f, 0.3f }, { 0.15f, 0.8f, 1 } });
			const auto small = Add(r, Kind::Stem, "Small feet", 0, { { P::Amount, 9 }, { P::Area, 1.3f }, { P::Length, 0.7f }, { P::Radius, 0.04f }, { P::TipRadius, 0.6f }, { P::Angle, 5 }, { P::AngleEnd, 24 }, { P::Light, 0.5f }, { P::SizeVary, 0.6f }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.18f, 0.15f, 0.3f } });
			Add(r, Kind::Body, "Small caps", small, { { P::Place, kTip }, { P::Form, N(BodyForm::Cap) }, { P::Length, 0.2f }, { P::Width, 0.42f }, { P::Ribs, 20 }, { P::SizeVary, 0.2f }, { P::Glow, 4 }, { P::GlowAt, N(GlowAt::Edges) }, { P::Translucent, 0.4f } }, { { 0.12f, 0.05f, 0.3f }, { 0.35f, 0.06f, 0.4f }, { 0.1f, 0.4f, 0.5f }, { 0.12f, 0.75f, 1 } });
		}
		void Tentacles(Recipe& r) {
			const auto arm = Add(r, Kind::Stem, "Tentacles", 0, { { P::Amount, 11 }, { P::Area, 0.45f }, { P::Length, 2.6f }, { P::Radius, 0.1f }, { P::TipRadius, 0.18f }, { P::Angle, 6 }, { P::AngleEnd, 52 }, { P::AngleVary, 12 }, { P::Light, 0.5f }, { P::Curl, 430 }, { P::Wander, 50 }, { P::SizeVary, 0.35f }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) }, { P::Roughness, 0.25f }, { P::Translucent, 0.35f }, { P::Glow, 5 }, { P::GlowAt, N(GlowAt::Tips) }, { P::Pulse, 0.8f } }, { { 0.28f, 0.03f, 0.1f }, { 0.55f, 0.16f, 0.1f }, { 0.3f, 0.05f, 0.1f }, { 1, 0.35f, 0.08f } }, {}, { { 1, 0.8f, 0.85f, 0.9f, 1 } });
			Add(r, Kind::Body, "Suckers", arm, { { P::Amount, 44 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.2f }, { P::To, 0.97f }, { P::Form, N(BodyForm::Cup) }, { P::Length, 0.035f }, { P::Width, 0.06f }, { P::Thick, 0.4f }, { P::Angle, 90 }, { P::AngleEnd, 90 }, { P::Detail, 0.5f } }, { { 0.6f, 0.25f, 0.2f }, { 0.6f, 0.25f, 0.2f }, { 0.75f, 0.4f, 0.3f } }, { { 1.2f, 1, 0.8f, 0.6f, 0.35f } }, { { 0.5f, 0.75f, 0.9f, 1, 1.1f } });
			Add(r, Kind::Body, "Bulb", 0, { { P::Length, 0.75f }, { P::Width, 1.25f }, { P::Sink, 0.4f }, { P::Ribs, 9 }, { P::RibDepth, 0.25f }, { P::Lumps, 0.15f }, { P::Glow, 2.5f }, { P::GlowAt, N(GlowAt::Veins) }, { P::Pulse, 0.8f }, { P::Roughness, 0.3f }, { P::Translucent, 0.4f }, { P::Detail, 1.6f } }, { { 0.2f, 0.03f, 0.09f }, { 0.4f, 0.1f, 0.1f }, { 0.3f, 0.05f, 0.1f }, { 1, 0.35f, 0.08f } });
		}
		void SpiralPlant(Recipe& r) {
			Add(r, Kind::Leaf, "Spirals", 0, { { P::Amount, 9 }, { P::Area, 0.5f }, { P::Length, 2.6f }, { P::Width, 0.15f }, { P::Outline, N(Outline::Strip) }, { P::Angle, 4 }, { P::AngleEnd, 40 }, { P::Curl, -760 }, { P::Cup, 0.5f }, { P::Ruffle, 0.25f }, { P::Ruffles, 7 }, { P::Stalk, 0 }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::SizeVary, 0.4f }, { P::Pattern, N(Pattern::Petal) }, { P::Translucent, 0.7f }, { P::Glow, 3 }, { P::GlowAt, N(GlowAt::Veins) }, { P::Pulse, 0.4f }, { P::Detail, 2 } }, { { 0.75f, 0.17f, 0.03f }, { 0.65f, 0.05f, 0.22f }, { 0.5f, 0.1f, 0.1f }, { 1, 0.55f, 0.12f } });
			const auto stalk = Add(r, Kind::Stem, "Springs", 0, { { P::Amount, 12 }, { P::Area, 0.7f }, { P::Length, 1.1f }, { P::Radius, 0.008f }, { P::TipRadius, 0.7f }, { P::Angle, 5 }, { P::AngleEnd, 30 }, { P::Coil, 5 }, { P::CoilWidth, 38 }, { P::Wander, 0 }, { P::SizeVary, 0.4f }, { P::Pattern, N(Pattern::Flesh) } }, { { 0.3f, 0.2f, 0.06f } });
			Add(r, Kind::Body, "Lanterns", stalk, { { P::Place, kTip }, { P::Length, 0.09f }, { P::Width, 0.075f }, { P::Translucent, 0.6f }, { P::Glow, 9 }, { P::GlowAt, N(GlowAt::All) }, { P::Pulse, 0.7f } }, { { 0.8f, 0.5f, 0.2f }, { 0.8f, 0.3f, 0.1f }, { 0.8f, 0.5f, 0.2f }, { 1, 0.6f, 0.15f } });
		}
		void PodTree(Recipe& r) {
			const auto trunk = Add(r, Kind::Stem, "Trunk", 0, { { P::Length, 6 }, { P::Radius, 0.34f }, { P::TipRadius, 0.35f }, { P::Flare, 1.5f }, { P::FlareHeight, 1.6f }, { P::Ridges, 6 }, { P::RidgeDepth, 0.3f }, { P::Forks, 2 }, { P::ForkAngle, 70 }, { P::Coil, 1.2f }, { P::CoilWidth, 18 }, { P::Wander, 25 }, { P::Angle, 0 }, { P::End, N(StemEnd::Round) }, { P::Pattern, N(Pattern::Flesh) }, { P::Glow, 1.8f }, { P::GlowAt, N(GlowAt::Veins) } }, { { 0.07f, 0.12f, 0.13f }, { 0.14f, 0.2f, 0.12f }, { 0.1f, 0.2f, 0.2f }, { 0.25f, 1, 0.45f } });
			const auto limb = Add(r, Kind::Stem, "Limbs", trunk, { { P::Amount, 5 }, { P::From, 0.55f }, { P::Length, 0.4f }, { P::Radius, 0.35f }, { P::TipRadius, 0.3f }, { P::Angle, 62 }, { P::AngleEnd, 40 }, { P::Weight, 0.45f }, { P::Curl, 120 }, { P::Wander, 30 }, { P::Pattern, N(Pattern::Flesh) }, { P::SizeVary, 0.25f } }, { { 0.08f, 0.14f, 0.14f }, { 0.16f, 0.24f, 0.12f } });
			Add(r, Kind::Body, "Pods", limb, { { P::Amount, 3 }, { P::From, 0.55f }, { P::Form, N(BodyForm::Drawn) }, { P::Length, 0.42f }, { P::Width, 0.26f }, { P::Ribs, 6 }, { P::RibDepth, 0.2f }, { P::Angle, 150 }, { P::AngleEnd, 150 }, { P::Translucent, 0.7f }, { P::Glow, 4 }, { P::GlowAt, N(GlowAt::Veins) }, { P::Pulse, 0.5f }, { P::SizeVary, 0.4f }, { P::Roughness, 0.2f } }, { { 0.25f, 0.45f, 0.1f }, { 0.5f, 0.5f, 0.1f }, { 0.3f, 0.5f, 0.1f }, { 0.4f, 1, 0.3f } }, {}, { { 0.12f, 0.35f, 0.75f, 1, 0.5f } });
			Add(r, Kind::Leaf, "Membranes", limb, { { P::Amount, 3 }, { P::Arrange, N(Arrange::TwoRows) }, { P::From, 0.1f }, { P::Length, 0.8f }, { P::Width, 0.9f }, { P::Outline, N(Outline::Fan) }, { P::Angle, 70 }, { P::AngleEnd, 40 }, { P::Weight, 0.3f }, { P::Ruffle, 0.5f }, { P::Ruffles, 5 }, { P::Translucent, 0.8f }, { P::Pattern, N(Pattern::Petal) }, { P::Glow, 1.6f }, { P::GlowAt, N(GlowAt::Edges) } }, { { 0.06f, 0.3f, 0.28f }, { 0.2f, 0.12f, 0.4f }, { 0.1f, 0.3f, 0.3f }, { 0.25f, 1, 0.7f } });
		}

		// ------------------------------------------------------------------ rocks

		void Boulder(Recipe& r) {
			Add(r, Kind::Rock, "Boulder", 0, { { P::Fused, 3 }, { P::Flakes, 0.35f }, { P::FlakeSize, 0.4f }, { P::Chips, 0.5f }, { P::Width, 1.8f }, { P::Length, 1.25f }, { P::Depth, 1.5f }, { P::Cuts, 22 }, { P::Edge, 0.22f }, { P::Rough, 0.4f }, { P::Strata, 6 }, { P::StrataDepth, 0.18f }, { P::Tilt, 25 }, { P::Sink, 0.2f }, { P::Growth, 0.3f } });
			Photo(r, "Boulder", "Granite");
			Tune(r, "Boulder", { { P::Joints, 0.3f }, { P::JointSpacing, 0.42f }, { P::Wear, 0.5f } });
			RockLichens(r, r.Parts.front().Id, 30);
		}
		void MossyBoulder(Recipe& r) {
			const auto rock = Add(r, Kind::Rock, "Boulder", 0, { { P::Fused, 2 }, { P::Flakes, 0.2f }, { P::Chips, 0.25f }, { P::Width, 2.1f }, { P::Length, 1.3f }, { P::Depth, 1.7f }, { P::Cuts, 14 }, { P::Edge, 0.45f }, { P::Rough, 0.45f }, { P::Cracks, 1.2f }, { P::CrackDepth, 0.3f }, { P::Sink, 0.22f }, { P::Growth, 0.62f }, { P::Detail, 1.4f } }, { { 0.23f, 0.22f, 0.2f }, { 0.11f, 0.17f, 0.025f } });
			Photo(r, "Boulder", "MossyRock");
			Add(r, Kind::Leaf, "Moss", rock, { { P::Amount, 400 }, { P::FacingUp, 0.45f }, { P::Length, 0.045f }, { P::Angle, 34 }, { P::SizeVary, 0.4f }, { P::FaceLight, 0 }, { P::Round, 0 } }, { { 0.1f, 0.17f, 0.02f }, { 0.19f, 0.23f, 0.03f } });
			Photo(r, "Moss", "MossSprig", 0.75f, 0.5f, { { P::Detail, 0.4f } });
			RockLichens(r, rock, 18);
		}
		void Pebbles(Recipe& r) {
			Add(r, Kind::Rock, "Pebbles", 0, { { P::Amount, 60 }, { P::Area, 0.55f }, { P::RockForm, N(RockForm::Pebble) }, { P::Width, 0.13f }, { P::Length, 0.06f }, { P::Depth, 0.1f }, { P::Cuts, 4 }, { P::Edge, 1 }, { P::Rough, 0.12f }, { P::SizeVary, 0.6f }, { P::AngleVary, 14 }, { P::Sink, 0.25f }, { P::Roughness, 0.45f }, { P::Detail, 0.8f } }, { { 0.27f, 0.25f, 0.23f }, { 0.13f, 0.14f, 0.13f }, { 0.4f, 0.36f, 0.31f } });
			Photo(r, "Pebbles", "Granite", 0.35f, 0, { { P::PatternSize, 0.5f }, { P::Roughness, 0.5f } });
		}
		void SharpRock(Recipe& r) {
			Add(r, Kind::Rock, "Rock", 0, { { P::Flakes, 0.6f }, { P::FlakeSize, 0.3f }, { P::Chips, 0.6f }, { P::RockForm, N(RockForm::Shard) }, { P::Width, 1.1f }, { P::Length, 1.5f }, { P::Depth, 0.9f }, { P::Cuts, 24 }, { P::Edge, 0 }, { P::Rough, 0.22f }, { P::RoughSize, 0.35f }, { P::Sink, 0.2f }, { P::Strata, 9 }, { P::StrataDepth, 0.14f }, { P::Tilt, 55 }, { P::Detail, 1.5f } }, { { 0.15f, 0.15f, 0.16f }, { 0.12f, 0.14f, 0.06f }, { 0.06f, 0.06f, 0.065f } });
			Photo(r, "Rock", "DarkRock", 0.75f);
		}
		void Outcrop(Recipe& r) {
			const auto rock = Add(r, Kind::Rock, "Outcrop", 0, { { P::Width, 5.2f }, { P::Length, 2.4f }, { P::Depth, 3.8f }, { P::RockForm, N(RockForm::Slab) }, { P::Fused, 6 }, { P::Cuts, 18 }, { P::Edge, 0.12f }, { P::Flakes, 0.8f }, { P::FlakeSize, 0.3f }, { P::Chips, 0.6f }, { P::Rough, 0.35f }, { P::Strata, 6 }, { P::StrataDepth, 0.35f }, { P::Tilt, 12 }, { P::Cracks, 1.4f }, { P::CrackDepth, 0.4f }, { P::Sink, 0.16f }, { P::Growth, 0.45f }, { P::Detail, 2.4f } }, { { 0.25f, 0.24f, 0.22f }, { 0.1f, 0.15f, 0.03f } });
			Add(r, Kind::Rock, "Rubble", 0, { { P::Amount, 34 }, { P::Area, 3.4f }, { P::RockForm, N(RockForm::Shard) }, { P::Width, 0.42f }, { P::Length, 0.28f }, { P::Depth, 0.34f }, { P::Cuts, 12 }, { P::Edge, 0.1f }, { P::Flakes, 0.4f }, { P::Rough, 0.3f }, { P::SizeVary, 0.8f }, { P::AngleVary, 40 }, { P::Sink, 0.3f } }, {}, { { 0.1f, 0.3f, 0.8f, 1.1f, 0.7f } });
			Add(r, Kind::Leaf, "Moss", rock, { { P::Amount, 400 }, { P::FacingUp, 0.6f }, { P::Length, 0.05f }, { P::Angle, 34 }, { P::SizeVary, 0.4f }, { P::FaceLight, 0 }, { P::Round, 0 } }, { { 0.1f, 0.17f, 0.02f }, { 0.19f, 0.23f, 0.03f } });
			Photo(r, "Outcrop", "LichenRock");
			Photo(r, "Rubble", "LichenRock");
			Photo(r, "Moss", "MossSprig", 0.75f, 0.5f, { { P::Detail, 0.4f } });
			Tune(r, "Outcrop", { { P::Joints, 0.4f }, { P::Wear, 0.35f } });
			RockLichens(r, rock, 10);
		}
		void Ledge(Recipe& r) {
			Add(r, Kind::Rock, "Ledge", 0, { { P::RockForm, N(RockForm::Slab) }, { P::Width, 3.4f }, { P::Length, 0.75f }, { P::Depth, 2.4f }, { P::Cuts, 14 }, { P::Edge, 0.05f }, { P::Flakes, 1 }, { P::FlakeSize, 0.42f }, { P::Chips, 0.7f }, { P::Rough, 0.25f }, { P::Strata, 5 }, { P::StrataDepth, 0.4f }, { P::Tilt, 4 }, { P::Sink, 0.1f }, { P::Growth, 0.25f }, { P::Detail, 1.8f } }, { { 0.4f, 0.36f, 0.3f }, { 0.12f, 0.15f, 0.05f } });
			Photo(r, "Ledge", "Limestone");
			Tune(r, "Ledge", { { P::Joints, 0.5f }, { P::JointSpacing, 0.34f }, { P::JointLean, 4 }, { P::Wear, 0.3f } });
			RockLichens(r, r.Parts.front().Id, 14);
		}
		void Slate(Recipe& r) {
			Add(r, Kind::Rock, "Slate", 0, { { P::Chips, 0.5f }, { P::RockForm, N(RockForm::Slab) }, { P::Width, 2.4f }, { P::Length, 1.1f }, { P::Depth, 1.6f }, { P::Cuts, 13 }, { P::Edge, 0.08f }, { P::Strata, 11 }, { P::StrataDepth, 0.75f }, { P::Tilt, 14 }, { P::Rough, 0.22f }, { P::Cracks, 1.8f }, { P::CrackDepth, 0.25f }, { P::Pattern, N(Pattern::Layers) }, { P::Detail, 1.4f } }, { { 0.17f, 0.175f, 0.19f }, { 0.13f, 0.15f, 0.07f }, { 0.28f, 0.25f, 0.2f } });
			Photo(r, "Slate", "DarkRock", 0.8f);
		}
		void Cliff(Recipe& r) {
			Add(r, Kind::Rock, "Cliff", 0, { { P::Flakes, 0.75f }, { P::FlakeSize, 0.22f }, { P::Chips, 0.5f }, { P::RockForm, N(RockForm::Cliff) }, { P::Width, 16 }, { P::Length, 12 }, { P::Depth, 6 }, { P::Cuts, 18 }, { P::Edge, 0.12f }, { P::Strata, 9 }, { P::StrataDepth, 0.55f }, { P::Tilt, 6 }, { P::Rough, 0.5f }, { P::RoughSize, 0.35f }, { P::Cracks, 3.4f }, { P::CrackDepth, 0.55f }, { P::Erosion, 0.4f }, { P::Sink, 0.06f }, { P::Growth, 0.35f }, { P::PatternSize, 3 }, { P::Detail, 3 } }, { { 0.27f, 0.235f, 0.195f }, { 0.08f, 0.12f, 0.035f }, { 0.13f, 0.11f, 0.095f } });
			Add(r, Kind::Rock, "Fallen stones", 0, { { P::Flakes, 0.5f }, { P::Chips, 0.4f }, { P::Amount, 26 }, { P::Area, 8 }, { P::Width, 1.1f }, { P::Length, 0.8f }, { P::Depth, 0.9f }, { P::Cuts, 10 }, { P::Edge, 0.15f }, { P::Rough, 0.35f }, { P::SizeVary, 0.7f }, { P::AngleVary, 40 }, { P::Sink, 0.25f }, { P::Growth, 0.3f } }, { { 0.27f, 0.235f, 0.195f }, { 0.08f, 0.12f, 0.035f }, { 0.13f, 0.11f, 0.095f } }, { { 0.4f, 0.6f, 0.9f, 1, 0.8f } });
			Photo(r, "Cliff", "RockFace", 0.35f, 0, { { P::PatternSize, 2 } });
			Photo(r, "Fallen stones", "RockFace", 0.35f);
			Tune(r, "Cliff", { { P::Joints, 0.55f }, { P::JointSpacing, 0.22f }, { P::Wear, 0.35f } });
			RockLichens(r, r.Parts.front().Id, 3);
		}
		void Basalt(Recipe& r) {
			Add(r, Kind::Rock, "Columns", 0, { { P::RockForm, N(RockForm::Column) }, { P::Width, 3.6f }, { P::Length, 4 }, { P::Depth, 3 }, { P::Cuts, 0 }, { P::Edge, 0.1f }, { P::Rough, 0.12f }, { P::RoughSize, 0.2f }, { P::Sink, 0.08f }, { P::Growth, 0.3f }, { P::Detail, 3 } }, { { 0.085f, 0.085f, 0.09f }, { 0.12f, 0.15f, 0.05f }, { 0.04f, 0.04f, 0.04f } });
			Photo(r, "Columns", "DarkRock", 0.5f);
		}
		void Spire(Recipe& r) {
			Add(r, Kind::Rock, "Spire", 0, { { P::Flakes, 0.3f }, { P::RockForm, N(RockForm::Spire) }, { P::Width, 3.4f }, { P::Length, 9 }, { P::Depth, 3 }, { P::Cuts, 8 }, { P::Edge, 0.5f }, { P::Strata, 15 }, { P::StrataDepth, 0.85f }, { P::Tilt, 3 }, { P::Rough, 0.4f }, { P::Erosion, 0.3f }, { P::Sink, 0.04f }, { P::Pattern, N(Pattern::Layers) }, { P::PatternSize, 2 }, { P::Detail, 2 } }, { { 0.42f, 0.2f, 0.1f }, { 0.2f, 0.17f, 0.08f }, { 0.6f, 0.4f, 0.25f } }, {}, { { 1, 0.72f, 0.7f, 0.85f, 1.7f } });
			Photo(r, "Spire", "Sandstone", 0, 0, { { P::PatternSize, 1.5f } });
		}
		void Lava(Recipe& r) {
			Add(r, Kind::Rock, "Lava rock", 0, { { P::Width, 1.2f }, { P::Length, 0.8f }, { P::Depth, 1 }, { P::Cuts, 7 }, { P::Edge, 0.5f }, { P::Rough, 0.7f }, { P::RoughSize, 0.35f }, { P::Holes, 0.75f }, { P::HoleSize, 0.12f }, { P::Veins, 2.2f }, { P::VeinWidth, 0.028f }, { P::VeinDepth, -0.8f }, { P::Pattern, N(Pattern::Ore) }, { P::Glow, 14 }, { P::GlowAt, N(GlowAt::Veins) }, { P::Pulse, 0.25f }, { P::Detail, 1.8f } }, { { 0.035f, 0.03f, 0.03f }, { 0.05f, 0.04f, 0.035f }, { 0.02f, 0.015f, 0.015f }, { 1, 0.22f, 0.02f } });
			Photo(r, "Lava rock", "DarkRock", 0.5f);
		}
		void Gravel(Recipe& r) {
			Add(r, Kind::Rock, "Gravel", 0, { { P::Chips, 0.4f }, { P::Amount, 160 }, { P::Area, 0.6f }, { P::RockForm, N(RockForm::Shard) }, { P::Width, 0.07f }, { P::Length, 0.05f }, { P::Depth, 0.06f }, { P::Cuts, 9 }, { P::Edge, 0.1f }, { P::Rough, 0.2f }, { P::SizeVary, 0.75f }, { P::AngleVary, 80 }, { P::Sink, 0.2f }, { P::Detail, 0.5f } });
			Photo(r, "Gravel", "Granite", 0.3f, 0, { { P::PatternSize, 0.4f } });
		}

		// ------------------------------------------------------------------ crystals and ores

		void Quartz(Recipe& r) {
			Add(r, Kind::Rock, "Rock", 0, { { P::Width, 0.6f }, { P::Length, 0.22f }, { P::Depth, 0.5f }, { P::Cuts, 10 }, { P::Rough, 0.5f }, { P::Sink, 0.2f } }, { { 0.3f, 0.28f, 0.25f }, { 0.12f, 0.13f, 0.06f }, { 0.18f, 0.16f, 0.14f } });
			Add(r, Kind::Crystal, "Large ones", 0, { { P::Amount, 13 }, { P::Area, 0.13f }, { P::Length, 0.42f }, { P::Radius, 0.042f }, { P::Angle, 6 }, { P::AngleEnd, 48 }, { P::AngleVary, 12 }, { P::SizeVary, 0.35f }, { P::Sink, 0 }, { P::Uneven, 0.45f } }, {}, { { 1.15f, 1, 0.8f, 0.6f, 0.45f } });
			Add(r, Kind::Crystal, "Small ones", 0, { { P::Amount, 70 }, { P::Area, 0.22f }, { P::Length, 0.2f }, { P::Radius, 0.017f }, { P::Angle, 10 }, { P::AngleEnd, 62 }, { P::AngleVary, 18 }, { P::SizeVary, 0.5f }, { P::Sink, 0 } }, {}, { { 1.2f, 1, 0.85f, 0.7f, 0.6f } });
			Photo(r, "Rock", "Granite", 0.4f);
		}
		void Amethyst(Recipe& r) {
			const auto bowl = Add(r, Kind::Body, "Geode", 0, { { P::Form, N(BodyForm::Cup) }, { P::Length, 0.42f }, { P::Width, 0.8f }, { P::Thick, 0.3f }, { P::Lumps, 0.25f }, { P::LumpSize, 0.7f }, { P::Sink, 0.12f }, { P::Pattern, N(Pattern::Stone) }, { P::Roughness, 0.85f }, { P::Translucent, 0 }, { P::Detail, 2 } }, { { 0.2f, 0.19f, 0.17f }, { 0.12f, 0.12f, 0.1f }, { 0.5f, 0.46f, 0.5f } }, {}, { { 0.35f, 0.75f, 0.95f, 1.02f, 1 } });
			Add(r, Kind::Crystal, "Points", bowl, { { P::Place, kSkin }, { P::Amount, 400 }, { P::FacingUp, -0.2f }, { P::To, 0.93f }, { P::Length, 0.085f }, { P::Radius, 0.02f }, { P::TipLength, 0.5f }, { P::Angle, 18 }, { P::AngleVary, 12 }, { P::SizeVary, 0.45f }, { P::Sink, 0.15f }, { P::Translucent, 0.65f } }, { { 0.33f, 0.09f, 0.6f }, { 0.7f, 0.6f, 0.8f }, { 0.85f, 0.8f, 0.9f } });
			Photo(r, "Geode", "Granite", 0.6f);
		}
		void Selenite(Recipe& r) {
			Add(r, Kind::Crystal, "Blades", 0, { { P::Amount, 24 }, { P::Area, 0.3f }, { P::Habit, N(Habit::Blade) }, { P::Length, 1.5f }, { P::Radius, 0.1f }, { P::TipLength, 0.12f }, { P::Angle, 6 }, { P::AngleEnd, 75 }, { P::AngleVary, 14 }, { P::SizeVary, 0.4f }, { P::Translucent, 0.6f }, { P::Roughness, 0.16f } }, { { 0.85f, 0.8f, 0.7f }, { 0.8f, 0.72f, 0.6f } });
		}
		void Pyrite(Recipe& r) {
			const auto rock = Add(r, Kind::Rock, "Rock", 0, { { P::Width, 0.4f }, { P::Length, 0.24f }, { P::Depth, 0.34f }, { P::Cuts, 9 }, { P::Rough, 0.35f } }, { { 0.36f, 0.34f, 0.31f } });
			Add(r, Kind::Crystal, "Cubes", rock, { { P::Amount, 26 }, { P::Habit, N(Habit::Cube) }, { P::FacingUp, -0.1f }, { P::Length, 0.05f }, { P::Radius, 0.025f }, { P::Sink, 0.45f }, { P::Angle, 25 }, { P::AngleVary, 25 }, { P::SizeVary, 0.6f }, { P::Translucent, 0 }, { P::Pattern, N(Pattern::Stone) }, { P::Roughness, 0.22f } }, { { 0.75f, 0.55f, 0.2f }, { 0.6f, 0.42f, 0.14f }, { 0.4f, 0.28f, 0.1f } });
			Photo(r, "Rock", "Granite", 0.3f);
		}
		void GlowingVein(Recipe& r) {
			const auto rock = Add(r, Kind::Rock, "Rock", 0, { { P::Flakes, 0.5f }, { P::Chips, 0.5f }, { P::Width, 1.7f }, { P::Length, 1.5f }, { P::Depth, 1.4f }, { P::RockForm, N(RockForm::Shard) }, { P::Cuts, 14 }, { P::Edge, 0.05f }, { P::Rough, 0.35f }, { P::Veins, 2.4f }, { P::VeinWidth, 0.032f }, { P::VeinDepth, -0.55f }, { P::Pattern, N(Pattern::Ore) }, { P::Glow, 9 }, { P::GlowAt, N(GlowAt::Veins) }, { P::Pulse, 0.45f }, { P::Detail, 1.8f } }, { { 0.04f, 0.038f, 0.05f }, { 0.07f, 0.06f, 0.09f }, { 0.02f, 0.02f, 0.028f }, { 0.42f, 0.12f, 1 } });
			Add(r, Kind::Crystal, "Shards", rock, { { P::Amount, 34 }, { P::Habit, N(Habit::Shard) }, { P::Sides, 5 }, { P::Length, 0.3f }, { P::Radius, 0.04f }, { P::Uneven, 0.7f }, { P::Sink, 0.2f }, { P::Angle, 34 }, { P::AngleVary, 12 }, { P::SizeVary, 0.65f }, { P::Translucent, 0.6f }, { P::Glow, 5 }, { P::GlowAt, N(GlowAt::Tips) }, { P::Pulse, 0.45f }, { P::Roughness, 0.1f } }, { { 0.3f, 0.08f, 0.75f }, { 0.12f, 0.1f, 0.5f }, { 0.4f, 0.2f, 0.8f }, { 0.45f, 0.16f, 1 } });
			Photo(r, "Rock", "DarkRock", 0.5f);
		}

		const Preset kPresets[] = {
			{ "Low Plants", "Grass Blade", "One blade, to paint a meadow with", GrassBlade },
			{ "Low Plants", "Grass Tuft", "A handful of grass", GrassTuft },
			{ "Low Plants", "Tall Grass", "Dry, with its seeds", TallGrass },
			{ "Low Plants", "Clover", "Three leaves on each stalk", Clover },
			{ "Low Plants", "Fern", "Fronds, and young ones still rolled up", Fern },
			{ "Low Plants", "Nettles", "Toothed leaves, two by two", Nettle },
			{ "Low Plants", "Moss Patch", "A cushion of moss", MossPatch },
			{ "Low Plants", "Fallen Leaves", "What autumn leaves on the ground", FallenLeaves },
			{ "Low Plants", "Ivy", "It creeps on the ground", Ivy },
			{ "Low Plants", "Shrub", "Low, dense, with small leaves", Shrub },
			{ "Low Plants", "Agave", "Thick leaves around its heart", Agave },
			{ "Low Plants", "Cactus", "Ribs, arms and spines", Cactus },
			{ "Low Plants", "Mushrooms", "Red caps with their gills", Mushrooms },
			{ "Low Plants", "Bamboo", "A clump of canes", Bamboo },
			{ "Flowers", "Daisies", "White petals around a yellow middle", Daisy },
			{ "Flowers", "Dandelions", "Yellow heads over a rosette", Dandelion },
			{ "Flowers", "Periwinkles", "Five petals on shining leaves", Periwinkle },
			{ "Flowers", "Sunflower", "It looks to one side, full of seeds", Sunflower },
			{ "Flowers", "Rose", "Petals in a spiral, with thorns", Rose },
			{ "Flowers", "Tulip", "A closed cup", Tulip },
			{ "Flowers", "Lavender", "Spikes of small flowers", Lavender },
			{ "Trees", "Oak", "Wide crown, crooked limbs", Oak },
			{ "Trees", "Hollow Oak", "Very old, with a cave at its foot", HollowOak },
			{ "Trees", "Holm Oak", "Of an open dehesa: short thick trunk, wide dense crown, lichens", HolmOak },
			{ "Trees", "Young Holm Oak", "Bushy, with spiny leaves", YoungHolmOak },
			{ "Trees", "Maple", "A round, full crown", Maple },
			{ "Trees", "Birch", "White bark, twigs that hang", Birch },
			{ "Trees", "Pine", "Whorls of branches with needles", Pine },
			{ "Trees", "Sequoia", "Eighty meters, with a fluted trunk", Sequoia },
			{ "Trees", "Palm", "A plume of fronds", Palm },
			{ "Trees", "Willow", "Long whips down to the ground", Willow },
			{ "Trees", "Maple Sapling", "Young, in its autumn colours", Sapling },
			{ "Dead Wood", "Fallen Trunk", "Hollow, with loose bark, moss and mushrooms", FallenTrunk },
			{ "Dead Wood", "Hollow Log", "Large, open on one side: things live inside", HollowLog },
			{ "Dead Wood", "Broken Trunk", "Still standing, split and hollow", Snag },
			{ "Dead Wood", "Driftwood", "Twisted, without bark, washed by the sea", Driftwood },
			{ "Dead Wood", "Stump", "Sawn, with its roots", Stump },
			{ "Dead Wood", "Dead Tree", "Bare and twisted", DeadTree },
			{ "Dead Wood", "Fallen Branch", "To leave on the ground", Branch },
			{ "Dead Wood", "Loose Bark", "Pieces on the ground", BarkPieces },
			{ "Other Worlds", "Glowing Mushroom", "A giant with threads of light", Glowcap },
			{ "Other Worlds", "Tentacles", "Arms that curl out of a bulb", Tentacles },
			{ "Other Worlds", "Spirals", "Rolled membranes and lanterns", SpiralPlant },
			{ "Other Worlds", "Pod Tree", "Twisted, with pods that beat", PodTree },
			{ "Rocks", "Boulder", "Worn, with some cracks", Boulder },
			{ "Rocks", "Mossy Boulder", "From a damp forest", MossyBoulder },
			{ "Rocks", "Outcrop", "Several stones grown into one, with its rubble", Outcrop },
			{ "Rocks", "Broken Ledge", "A flat shelf that came off in plates", Ledge },
			{ "Rocks", "Sharp Rock", "Just broken", SharpRock },
			{ "Rocks", "Pebbles", "Round, from a river", Pebbles },
			{ "Rocks", "Gravel", "A handful of broken stone", Gravel },
			{ "Rocks", "Slate", "Leaning layers", Slate },
			{ "Rocks", "Cliff", "A wall with ledges, and what fell from it", Cliff },
			{ "Rocks", "Basalt Columns", "Six sides, each one at its height", Basalt },
			{ "Rocks", "Stone Spire", "Eaten by the wind under its cap", Spire },
			{ "Rocks", "Lava Rock", "Full of bubbles, with fire inside", Lava },
			{ "Crystals And Ores", "Quartz", "A cluster on its rock", Quartz },
			{ "Crystals And Ores", "Amethyst Geode", "Purple points inside of a stone", Amethyst },
			{ "Crystals And Ores", "Selenite", "Long blades", Selenite },
			{ "Crystals And Ores", "Pyrite", "Golden cubes in the rock", Pyrite },
			{ "Crystals And Ores", "Glowing Vein", "Dark stone with veins of light, and shards that come out of them", GlowingVein },
		};
	}

	std::span<const Preset> Presets() { return kPresets; }

	const Preset* FindPreset(const std::string& name) {
		for (const Preset& p : kPresets) if (name == p.Name) return &p;
		return nullptr;
	}

}
