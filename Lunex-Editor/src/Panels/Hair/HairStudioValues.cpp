#include "stpch.h"
#include "HairStudioPanel.h"

#include "Nature/NatureAsset.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	using namespace Nature;
	using namespace UI;

	namespace {
		constexpr const char* kWeaves[] = { "Loose", "Braid", "Rope", "Dreadlock", "Bun" };

		struct Section {
			explicit Section(const char* title) { ComponentDrawer::DrawSectionHeader("", title); ComponentDrawer::BeginIndent(); }
			~Section() { ComponentDrawer::EndIndent(); }
		};
	}

	void HairStudioPanel::DrawTie() {
		const auto& groom = m_Asset->Style.Groom;
		if (!groom || groom->Ties.empty()) return;
		Section section("Tied");
		for (int t = 0; t < static_cast<int>(groom->Ties.size()); t++) {
			ImGui::PushID(t);
			char name[48];
			snprintf(name, sizeof(name), "%s %d", groom->Ties[t].Is == Weave::Loose ? "Ponytail" : kWeaves[static_cast<size_t>(groom->Ties[t].Is)], t + 1);
			if (ImGui::Selectable(name, t == m_Tie, 0, ImVec2(ImGui::GetContentRegionAvail().x - 30.0f, 0))) m_Tie = t;
			ImGui::SameLine();
			const bool gone = RemoveButton("Lets its hair loose");
			ImGui::PopID();
			if (gone) { RemoveTie(static_cast<size_t>(t)); return; }
		}
		if (m_Tie < 0 || m_Tie >= static_cast<int>(groom->Ties.size())) return;
		HairTie tie = groom->Ties[m_Tie];
		const float meter = m_Skin->Meter;
		int is = static_cast<int>(tie.Is);
		if (PropertyDropdown("As", is, std::vector<std::string>(std::begin(kWeaves), std::end(kWeaves)), "How the hair of the tail goes together")) {
			const Weave before = tie.Is;
			tie.Is = static_cast<Weave>(is);
			if ((before == Weave::Bun) != (tie.Is == Weave::Bun)) {
				const HairTie other = MakeTie(m_Head, meter, tie.Point, tie.Out, std::max(m_Asset->Style.Length, 0.1f), tie.Is);
				tie.Width = other.Width; tie.Turns = other.Turns; tie.Gel = other.Gel;
				if (tie.Is != Weave::Bun && glm::length(tie.Path[2]) < 1e-6f) tie.Path = other.Path;
			}
		}
		float width = tie.Width / meter * 1000.0f;
		if (PropertySlider("Thickness", width, 2.0f, 150.0f, "%.0f mm")) tie.Width = width * 0.001f * meter;
		if (tie.Is != Weave::Bun) {
			PropertySlider("Widest At", tie.Belly, 0.05f, 0.95f, "%.2f", "0: where it is tied. 1: its tip");
			PropertySlider("Tip", tie.Tip, 0.0f, 1.5f, "%.2f", "How wide it ends, in times its thickness");
			float longer = glm::length(tie.Path[2]) / meter;
			const float before = std::max(longer, 1e-4f);
			if (PropertySlider("Length", longer, 0.02f, 2.0f, "%.2f m")) for (glm::vec3& p : tie.Path) p *= std::max(longer, 0.02f) / before;
		}
		if (tie.Is != Weave::Loose) PropertySlider(tie.Is == Weave::Braid ? "Crossings" : "Turns", tie.Turns, 0.0f, 60.0f, "%.1f");
		PropertySlider("Loose Hairs", tie.Fuzz, 0.0f, 1.0f);
		if (tie.Is != Weave::Bun) PropertySlider("Gel", tie.Gel, 0.0f, 1.0f, "%.2f", "1: the tail does not move on its own");
		if (tie != groom->Ties[m_Tie]) { Edit().Ties[m_Tie] = tie; Publish(); }
	}

	void HairStudioPanel::DrawPhysics() {
		Section section("Movement");
		HairPhysics& p = m_Asset->Physics;
		bool changed = PropertyCheckbox("Moves", p.On, "In a scene that runs, and here with the buttons under the view");
		if (p.On) {
			changed |= PropertySlider("Stiffness", p.Stiffness, 0.0f, 1.0f, "%.2f", "How much it goes back to its shape");
			changed |= PropertySlider("Damping", p.Damping, 0.0f, 1.0f, "%.2f", "How soon it stops swinging");
			changed |= PropertySlider("Follow", p.Follow, 0.0f, 1.0f, "%.2f", "How much of what the head moves takes it at once. Less: it is left behind and swings more");
			changed |= PropertySlider("Together", p.Together, 0.0f, 1.0f, "%.2f", "How much the strands side by side go as one");
			changed |= PropertySlider("Weight", p.Gravity, 0.0f, 3.0f, "%.2f", "Times the gravity of the scene");
			changed |= PropertySlider("Air", p.Wind, 0.0f, 3.0f, "%.2f", "How much the wind takes it");
			changed |= PropertySlider("Held At Root", p.HoldRoot, 0.0f, 1.0f, "%.2f", "1: it goes with the head as one thing, as if it had gel. 0: free. It changes little by little to the tip");
			changed |= PropertySlider("Held At Tip", p.HoldTip, 0.0f, 1.0f, "%.2f", "The same, at the other end");
			changed |= PropertyInt("Strands", p.Strands, 0.5f, 1, kMostHairStrands, "How many are simulated: the rest goes with the nearest ones");
			changed |= PropertyInt("Joints", p.Joints, 0.05f, 2, kMostHairJoints, "Parts of each one: more bend better");
			if (ButtonBlock("Gel On All Of It")) { for (HairGuide& guide : Edit().Guides) guide.Gel = 1.0f; Publish(); }
			if (ButtonBlock("Wash All Of It")) { for (HairGuide& guide : Edit().Guides) guide.Gel = 0.0f; Publish(); }
		}
		if (changed) Changed();
	}

	void HairStudioPanel::DrawValues() {
		HairStyle& s = m_Asset->Style;
		const HairStyle before = s;
		const std::string material = m_Asset->Material;
		const bool lines = s.Is == HairShape::Strands || s.Is == HairShape::Cards;

		DrawTie();
		{
			Section section("Hair");
			int is = static_cast<int>(s.Is);
			if (PropertyDropdown("Made Of", is, { "Strands", "Cards", "Models", "Nature" }, "Strands: fine hairs. Cards: pieces of a texture atlas. Models: a 3D model on each. Nature: something made in the Nature panel") && is != static_cast<int>(s.Is)) {
				const HairShape was = s.Is;
				s.Is = static_cast<HairShape>(is);
				s.Source.clear();
				if (s.Is == HairShape::Strands) s.Width = 0.0012f;
				else if (was == HairShape::Strands) { s.Width = 1.0f; s.Children = 0; }
				if (s.Is == HairShape::Models || s.Is == HairShape::Nature) s.Count = std::min(s.Count, 300);
			}
			if (s.Is == HairShape::Cards) m_Photos.Row("Atlas", s.Source, false, "Each card is one of the cuts of this picture");
			else if (s.Is == HairShape::Models) PropertyAssetPath("Model", s.Source, { ".lumesh" });
			else if (s.Is == HairShape::Nature) PropertyAssetPath("Nature", s.Source, { Nature::kAssetExtension });
			PropertyInt("Number", s.Count, s.Count > 5000 ? 100.0f : 10.0f, 0, 200000, "Hairs, without those around each one");
			if (lines) {
				PropertyInt("Around Each", s.Children, 0.1f, 0, 100, "Hairs that go with each one");
				if (s.Children > 0) {
					PropertySlider("Apart", s.ChildRadius, 0.0005f, 0.05f, "%.4f m");
					PropertySlider("Clump", s.Clump, -1.0f, 1.0f, "%.2f", "1: they join at the tip. Below 0 they open");
				}
			}
			PropertySlider("Length", s.Length, 0.002f, 2.0f, "%.3f m", "Of all of it. The brushes make some longer than others");
			PropertySlider("Random Length", s.LengthVary, 0.0f, 1.0f);
			if (s.Is == HairShape::Strands) {
				float millimeters = s.Width * 1000.0f;
				if (PropertySlider("Thickness", millimeters, 0.05f, 10.0f, "%.2f mm")) s.Width = millimeters * 0.001f;
				PropertySlider("Thin Tip", s.Taper, 0.0f, 1.0f);
			}
			else if (s.Is == HairShape::Cards) PropertySlider("Width", s.Width, 0.1f, 4.0f, "%.2fx");
			if (lines) PropertyInt("Segments", s.Segments, 0.1f, 1, 48, "Steps along each one: more for curls");
			PropertyInt("Seed", s.Seed, 0.1f, 0, 99999);
		}
		if (lines) {
			Section section("Shape");
			PropertySlider("Spread", s.Spread, 0.0f, 90.0f, "%.0f deg", "How far each one goes from its guides");
			PropertySlider("Frizz", s.Frizz, 0.0f, 1.0f);
			PropertySlider("Curl", s.Curl, 0.0f, 0.4f, "%.3f", "Radius of its curls, in lengths");
			if (s.Curl > 0.0f) PropertySlider("Curls", s.CurlTurns, 0.0f, 30.0f, "%.1f", "Along each hair");
		}
		if (lines) {
			Section section("Locks");
			PropertyInt("Number##locks", s.Locks, 0.5f, 0, 1000, "Gathers the loose hair in this many: dreadlocks, thin braids. 0: none");
			if (s.Locks > 0) {
				int weave = static_cast<int>(s.LockIs);
				if (PropertyDropdown("As##locks", weave, { "Loose", "Braid", "Rope", "Dreadlock" })) s.LockIs = static_cast<Weave>(weave);
				float millimeters = s.LockWidth * 1000.0f;
				if (PropertySlider("Thickness##locks", millimeters, 0.5f, 60.0f, "%.1f mm")) s.LockWidth = millimeters * 0.001f;
				PropertySlider("Tip##locks", s.LockTip, 0.0f, 1.5f);
				PropertySlider("Turns##locks", s.LockTurns, 0.0f, 40.0f, "%.1f");
				PropertySlider("Loose Hairs##locks", s.LockFuzz, 0.0f, 1.0f);
			}
		}
		DrawPhysics();
		{
			Section section("Look");
			PropertyAssetPath("Material", m_Asset->Material, { ".lumat" });
			if (m_Asset->Material.empty() && lines) {
				Color3 root(s.Root), tip(s.Tip);
				if (s.Is == HairShape::Cards) PropertySlider("Tint", s.Tint, 0.0f, 1.0f, "%.2f", "How much of the colours goes over the picture");
				if (PropertyColor("Root", root)) s.Root = root;
				if (PropertyColor("Tip##color", tip)) s.Tip = tip;
				PropertySlider("Roughness", s.Roughness, 0.05f, 1.0f);
				PropertySlider("Translucent", s.Translucent, 0.0f, 1.0f, "%.2f", "Light that goes through it");
			}
			if (lines) {
				PropertySlider("Soft", s.Soft, 0.0f, 1.0f, "%.2f", "Takes the light as the skin under it, and not each one its own");
				PropertySlider("Flexible", s.Sway, 0.0f, 1.0f, "%.2f", "How far a breeze takes the tips, in lengths");
			}
		}
		if (s != before || material != m_Asset->Material) Changed();
	}

}
