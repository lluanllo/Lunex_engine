#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Editor/HairComb/HairCombSession.h"
#include "Editor/Sculpt/SculptSession.h"
#include "Nature/Grown.h"
#include "Nature/NatureAsset.h"
#include "Panels/Nature/ScanPicker.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/VertexGroupField.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <span>

// Hair: what grows on the mesh of the parent

namespace Lunex::Inspectors {

	namespace {
		using Nature::HairShape;
		using Nature::HairStyle;

		struct Preset { const char* Name; const char* Help; HairStyle Style; };

		const std::vector<Preset>& Presets() {
			static const std::vector<Preset> presets = [] {
				std::vector<Preset> all;
				const auto add = [&](const char* name, const char* help, auto set) { all.push_back({ name, help, {} }); set(all.back().Style); };
				add("Hair", "Long, falls", [](HairStyle& s) { s.Count = 1500; s.Children = 12; s.ChildRadius = 0.012f; s.Length = 0.3f; s.Width = 0.0012f; s.Segments = 12; s.Gravity = 0.55f; s.Clump = 0.55f; s.Frizz = 0.08f; });
				add("Curly", "In locks", [](HairStyle& s) { s.Count = 900; s.Children = 18; s.ChildRadius = 0.01f; s.Length = 0.28f; s.Width = 0.0012f; s.Segments = 24; s.Gravity = 0.35f; s.Curl = 0.07f; s.CurlTurns = 4.0f; s.Clump = 0.75f; });
				add("Short Fur", "An animal", [](HairStyle& s) { s.Count = 12000; s.Children = 5; s.ChildRadius = 0.012f; s.Length = 0.035f; s.Width = 0.0012f; s.Segments = 3; s.Gravity = 0.25f; s.Spread = 25.0f; s.Clump = 0.3f; s.Root = { 0.08f, 0.05f, 0.03f }; s.Tip = { 0.42f, 0.29f, 0.17f }; });
				add("Beard", "Stiff and dense", [](HairStyle& s) { s.Count = 5000; s.Children = 3; s.ChildRadius = 0.005f; s.Length = 0.04f; s.Width = 0.0008f; s.Segments = 5; s.Gravity = 0.35f; s.Frizz = 0.25f; });
				add("Grass", "Blades", [](HairStyle& s) { s.Is = HairShape::Cards; s.Source = "assets/nature/GrassBlade"; s.Count = 8000; s.Length = 0.25f; s.LengthVary = 0.5f; s.Width = 1.0f; s.Segments = 4; s.Gravity = 0.3f; s.Spread = 25.0f; s.Soft = 0.8f; });
				add("Moss", "Sprigs over a stone or a trunk", [](HairStyle& s) { s.Is = HairShape::Cards; s.Source = "assets/nature/MossSprig"; s.Count = 6000; s.Length = 0.05f; s.Width = 1.0f; s.Segments = 3; s.Gravity = 0.1f; s.Spread = 45.0f; s.Soft = 0.8f; s.Sway = 0.05f; });
				add("Leaves", "Ivy over a wall", [](HairStyle& s) { s.Is = HairShape::Cards; s.Source = "assets/nature/IvyLeaf"; s.Count = 3000; s.Length = 0.09f; s.Width = 1.0f; s.Segments = 3; s.Gravity = 0.35f; s.Spread = 65.0f; s.Soft = 0.4f; s.Sway = 0.15f; });
				return all;
			}();
			return presets;
		}
	}

	void DrawHair(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<HairComponent>("Hair", entity, [entity](auto& c) mutable {
			static ScanPicker picker;
			HairStyle& s = c.Style;
			Entity host = entity.GetScene()->GetParent(entity);
			ComponentDrawer::BeginIndent();
			if (!c.Trouble.empty()) TextWrapped(c.Trouble, TextVariant::Warning);

			std::vector<std::string> names{ "Choose..." };
			for (const Preset& one : Presets()) names.push_back(one.Name);
			int preset = 0;
			if (PropertyDropdown("Start From", preset, names, "Ready-made ones. The vertex groups stay") && preset > 0) {
				const HairStyle before = s;
				s = Presets()[preset - 1].Style;
				s.DensityGroup = before.DensityGroup; s.DensityInvert = before.DensityInvert;
				s.LengthGroup = before.LengthGroup; s.LengthInvert = before.LengthInvert;
				s.Seed = before.Seed;
			}
			int shape = static_cast<int>(s.Is);
			if (PropertyDropdown("Render As", shape, { "Strands", "Cards", "Models", "Nature" }, "Strands: fine hairs. Cards: pieces of a texture atlas. Models: a 3D model on each. Nature: something made in the Nature panel") && shape != static_cast<int>(s.Is)) {
				const HairShape was = s.Is;
				s.Is = static_cast<HairShape>(shape);
				s.Source.clear();
				// (what is a good size for one is not for the others)
				if (s.Is == HairShape::Strands) s.Width = 0.002f;
				else if (was == HairShape::Strands) { s.Width = 1.0f; s.Children = 0; }
				if (s.Is == HairShape::Models || s.Is == HairShape::Nature) s.Count = std::min(s.Count, 300);
			}
			if (s.Is == HairShape::Cards) picker.Row("Atlas", s.Source, false, "Each card is one of the cuts of this picture. Your own atlases: New From Texture in the Nature panel");
			else if (s.Is == HairShape::Models) PropertyAssetPath("Model", s.Source, { ".lumesh" });
			else if (s.Is == HairShape::Nature) PropertyAssetPath("Nature", s.Source, { Nature::kAssetExtension });
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Emission");
			ComponentDrawer::BeginIndent();
			PropertyInt("Number", s.Count, s.Count > 5000 ? 100.0f : 10.0f, 0, 200000, "Hairs, without their children");
			PropertyInt("Seed", s.Seed, 0.1f, 0, 99999);
			VertexGroupField("Density", s.DensityGroup, &s.DensityInvert, host, "Vertex group of the mesh: where it grows, and how much");
			PropertySlider("Length", s.Length, 0.005f, 3.0f, "%.3f m");
			VertexGroupField("Length Group", s.LengthGroup, &s.LengthInvert, host, "Vertex group of the mesh: how long it gets");
			PropertySlider("Random Length", s.LengthVary, 0.0f, 1.0f);
			if (s.Is == HairShape::Strands) {
				float millimeters = s.Width * 1000.0f;
				if (PropertySlider("Thickness", millimeters, 0.1f, 20.0f, "%.2f mm")) s.Width = millimeters * 0.001f;
				PropertySlider("Thin Tip", s.Taper, 0.0f, 1.0f);
			}
			else if (s.Is == HairShape::Cards) PropertySlider("Width", s.Width, 0.1f, 4.0f, "%.2fx");
			if (s.Is == HairShape::Strands || s.Is == HairShape::Cards) PropertyInt("Segments", s.Segments, 0.1f, 1, 48, "Steps along each one: more for curls");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Shape");
			ComponentDrawer::BeginIndent();
			PropertySlider("Spread", s.Spread, 0.0f, 90.0f, "%.0f deg", "How far from the normal of the skin they start, by chance");
			// (a combing by hand is in place of these two)
			const bool byHand = s.Groom != nullptr;
			ImGui::BeginDisabled(byHand);
			PropertyVec3("Comb", s.Comb, 0.01f, "Direction it is combed to, in the space of the mesh. Its length is how much");
			ImGui::EndDisabled();
			if (s.Is == HairShape::Strands || s.Is == HairShape::Cards) {
				ImGui::BeginDisabled(byHand);
				PropertySlider("Gravity", s.Gravity, -1.0f, 2.0f);
				ImGui::EndDisabled();
				PropertySlider("Frizz", s.Frizz, 0.0f, 1.0f);
				PropertySlider("Curl", s.Curl, 0.0f, 0.4f, "%.2f", "Radius of its curls, in lengths");
				if (s.Curl > 0.0f) PropertySlider("Turns", s.CurlTurns, 0.0f, 20.0f, "%.1f");
			}
			if (byHand) ImGui::TextDisabled("Combed by hand");
			SculptSession& session = SculptSession::Get();
			if (session.IsHairCombing() && HairCombSession::Get().GetEntity() == entity) {
				if (ButtonBlock("Back to Object Mode")) session.SetMode(InteractionMode::Object, entity);
			}
			else if (HairCombSession::CanComb(entity) && ButtonBlock("Comb", ButtonVariant::Primary)) session.SetMode(InteractionMode::HairComb, entity);
			if (byHand && ButtonBlock("Forget Combing")) s.Groom.reset();
			ComponentDrawer::EndIndent();

			if (s.Is == HairShape::Strands || s.Is == HairShape::Cards) {
				ComponentDrawer::DrawSectionHeader("", "Children");
				ComponentDrawer::BeginIndent();
				PropertyInt("Amount", s.Children, 0.1f, 0, 100, "Hairs around each one, that go with it");
				if (s.Children > 0) {
					PropertySlider("Radius", s.ChildRadius, 0.001f, 0.3f, "%.3f m");
					PropertySlider("Clump", s.Clump, -1.0f, 1.0f, "%.2f", "1: they join at the tip. Below 0 they open");
				}
				ComponentDrawer::EndIndent();
			}

			ComponentDrawer::DrawSectionHeader("", "Physics");
			ComponentDrawer::BeginIndent();
			Nature::HairPhysics& p = c.Physics;
			PropertyCheckbox("Moves", p.On, "While the scene runs (Play, Simulate) it falls, swings, goes with the wind and stays out of what it touches");
			if (p.On) {
				PropertySlider("Stiffness", p.Stiffness, 0.0f, 1.0f, "%.2f", "How much it goes back to the shape it grew or was combed with");
				PropertySlider("Damping", p.Damping, 0.0f, 1.0f, "%.2f", "How soon it stops swinging");
				PropertySlider("Weight", p.Gravity, 0.0f, 3.0f, "%.2f", "Times the gravity of the scene. Its shape is already how it hangs: this is what it does when the head turns");
				PropertySlider("Air", p.Wind, 0.0f, 3.0f, "%.2f", "How much the wind takes it");
				PropertyCheckbox("Collides", p.Collide, "With the skin it grows on and with the bodies of the scene");
				PropertyInt("Strands", p.Strands, 0.5f, 1, Nature::kMostHairStrands, "How many are simulated: the rest goes with the nearest ones");
				PropertyInt("Joints", p.Joints, 0.05f, 2, Nature::kMostHairJoints, "Parts of each one: more bend better");
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Look");
			ComponentDrawer::BeginIndent();
			PropertyAssetPath("Material", c.Material, { ".lumat" });
			if (c.Material.empty() && (s.Is == HairShape::Strands || s.Is == HairShape::Cards)) {
				if (s.Is == HairShape::Cards && !s.Source.empty()) PropertySlider("Tint", s.Tint, 0.0f, 1.0f, "%.2f", "How much of the colours goes over the picture");
				if (s.Is == HairShape::Strands || s.Source.empty() || s.Tint > 0.0f) {
					Color3 root(s.Root), tip(s.Tip);
					if (PropertyColor("Root", root)) s.Root = root;
					if (PropertyColor("Tip", tip)) s.Tip = tip;
				}
				PropertySlider("Roughness", s.Roughness, 0.05f, 1.0f);
				PropertySlider("Translucent", s.Translucent, 0.0f, 1.0f, "%.2f", "Light that goes through it");
			}
			if (s.Is == HairShape::Strands || s.Is == HairShape::Cards) {
				PropertySlider("Soft", s.Soft, 0.0f, 1.0f, "%.2f", "Takes the light as the skin under it, and not each one its own");
				PropertySlider("Flexible", s.Sway, 0.0f, 1.0f, "%.2f", "How far the wind takes the tips, in lengths");
			}
			PropertySlider("Wind", c.Wind, 0.0f, 3.0f, "%.2f", "How much the air moves it. There is always a breeze; a Force Field of wind gives it more");
			if (c.Shown) ImGui::TextDisabled("%zu triangles", c.Shown->Triangles);
			else if (c.Trouble.empty()) ImGui::TextDisabled("Growing...");
			ComponentDrawer::EndIndent();
		});
	}

}
