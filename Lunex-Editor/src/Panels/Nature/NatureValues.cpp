#include "stpch.h"
#include "NaturePanel.h"

#include "NatureCommon.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Nature/Looks.h"
#include "Nature/Scan.h"
#include "Nature/Solid.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace Lunex {

	using namespace Nature;
	using NatureUI::ColorOf;
	using NatureUI::DrawKind;
	using UI::Icon;

	namespace {
		// Numbers that do nothing with what the part has now are not shown
		bool Matters(const Recipe& recipe, const Part& part, P id) {
			const Part* host = recipe.Find(part.On);
			const Place place = part.As<Place>(P::Place);
			const Outline outline = part.As<Outline>(P::Outline);
			const Pattern pattern = part.As<Pattern>(P::Pattern);
			const bool surface = host && (place == Place::Surface || host->Is == Kind::Rock);
			if (!part.Scan.empty()) switch (id) {   // (what the photograph says already)
				case P::Outline: case P::Lobes: case P::LobeDepth: case P::Pattern: case P::Stalk: return false;
				default: break;
			}
			switch (id) {
				case P::Tint: case P::Cross: return !part.Scan.empty();
				case P::Place: return host != nullptr;
				case P::Crown: return !host;
				case P::CrownWidth: case P::CrownHeight: case P::CrownBase: case P::CrownFill: case P::CrownRough: return !host && part.Get(P::Crown) > 0.0f;
				case P::Group: case P::Turn: case P::Arrange: return host && !surface;
				case P::From: case P::To: return host && place != Place::Tip;
				case P::AngleEnd: return host && place != Place::Tip;
				case P::Area: return !host;
				case P::FacingUp: return surface;
				case P::RidgeDepth: case P::RidgeRise: return part.Get(P::Ridges) > 0.0f;
				case P::LumpSize: return part.Get(P::Lumps) > 0.0f;
				case P::FlareHeight: return part.Get(P::Flare) > 0.0f;
				case P::WanderSize: return part.Get(P::Wander) > 0.0f;
				case P::CoilWidth: return part.Get(P::Coil) != 0.0f;
				case P::ForkAngle: return part.Get(P::Forks) > 0.0f;
				case P::Hollow: return part.Get(P::Hollow) > 0.0f || part.As<StemEnd>(P::End) == StemEnd::Sawn || part.As<StemEnd>(P::End) == StemEnd::Broken;
				case P::Tunnel: case P::Open: return part.Get(P::Hollow) > 0.0f;
				case P::OpenAt: case P::OpenLength: return part.Get(P::Hollow) > 0.0f && part.Get(P::Open) > 0.0f;
				case P::Splinters: return part.As<StemEnd>(P::End) == StemEnd::Broken;
				case P::KnotSize: case P::KnotHoles: return part.Get(P::Knots) > 0.0f;
				case P::SplitDepth: return part.Get(P::Splits) > 0.0f;
				case P::FlakeSize: return part.Get(P::Flakes) > 0.0f;
				case P::Lobes: return part.Is == Kind::Leaf && (outline == Outline::Lobed || outline == Outline::Hand || pattern == Pattern::Needles);
				case P::LobeDepth: return outline == Outline::Lobed || outline == Outline::Hand;
				case P::Ruffles: return part.Get(P::Ruffle) > 0.0f;
				case P::RibDepth: return part.Get(P::Ribs) > 0.0f;
				case P::StrataDepth: return part.Get(P::Strata) > 0.0f;
				case P::Tilt: return part.Get(P::Strata) > 0.0f || pattern == Pattern::Layers;
				case P::CrackDepth: return part.Get(P::Cracks) > 0.0f;
				case P::HoleSize: return part.Get(P::Holes) > 0.0f;
				case P::RoughSize: return part.Get(P::Rough) > 0.0f;
				case P::VeinWidth: case P::VeinDepth: return part.Get(P::Veins) > 0.0f;
				case P::Underside: return pattern == Pattern::Leaf || !part.Scan.empty();
				case P::UnderRough: return part.Get(P::Underside) > 0.0f;
				case P::JointSpacing: case P::JointTurn: case P::JointLean: return part.Get(P::Joints) > 0.0f;
				case P::CompassWay: return part.Get(P::Compass) > 0.0f;
				case P::GlowAt: case P::Pulse: return part.Get(P::Glow) > 0.0f;
				default: return true;
			}
		}

		// The values that matter most of each kind
		bool Basic(Kind kind, P id) {
			static const std::vector<P> table[] = {
				{ P::Amount, P::From, P::To, P::Angle, P::Length, P::Radius, P::TipRadius, P::Bend, P::Wander, P::Light, P::Hollow, P::Knots, P::Crown, P::CrownWidth, P::CrownHeight, P::CrownBase, P::CrownFill, P::CrownRough },
				{ P::Amount, P::Length, P::Width, P::Angle, P::Outline, P::Weight, P::Curl, P::Fold, P::SizeVary, P::Cross, P::Tint, P::Translucent },
				{ P::Amount, P::Length, P::Width, P::Form, P::Thick, P::Sink, P::SizeVary, P::Ribs, P::Lumps, P::Roughness },
				{ P::Amount, P::Radius, P::Length, P::Width, P::Lift, P::Curl, P::Ragged, P::Thick, P::SizeVary },
				{ P::Amount, P::Length, P::Width, P::Depth, P::RockForm, P::Fused, P::Cuts, P::Edge, P::Rough, P::Cracks, P::Strata, P::Growth },
				{ P::Amount, P::Length, P::Radius, P::Habit, P::Sides, P::TipLength, P::Uneven, P::Angle, P::SizeVary, P::Translucent, P::Glow },
				{ P::Amount, P::Length, P::Area, P::Angle, P::SizeVary, P::Sink, P::FacingUp },
				{ P::LichenForm, P::Colonies, P::Across, P::SizeVary, P::UpperSide, P::Compass, P::CompassWay, P::Lowest, P::Cups, P::Reach, P::Shuffle },
			};
			static_assert(std::size(table) == static_cast<size_t>(Kind::Count), "a list for each kind");
			const auto& list = table[static_cast<int>(kind)];
			return std::find(list.begin(), list.end(), id) != list.end();
		}

		// Five points to drag up and down; the middle line is 1
		bool CurveField(const char* id, Curve& curve) {
			constexpr float kTop = 2.0f;
			const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, 64.0f);
			ImGui::PushID(id);
			ImGui::InvisibleButton("##curve", size);
			const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
			ImGuiStorage* memory = ImGui::GetStateStorage();
			const ImGuiID key = ImGui::GetID("point");
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImVec2 end(at.x + size.x, at.y + size.y);
			dl->AddRectFilled(at, end, UI::Colors::BgDark().ToImU32(), 4.0f);
			const auto place = [&](float t, float y) { return ImVec2(at.x + 6.0f + t * (size.x - 12.0f), end.y - 4.0f - glm::clamp(y / kTop, 0.0f, 1.0f) * (size.y - 8.0f)); };
			dl->AddLine(ImVec2(at.x, place(0, 1).y), ImVec2(end.x, place(0, 1).y), UI::Colors::BorderLight().ToImU32());
			bool changed = false;
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			if (ImGui::IsItemActivated()) memory->SetInt(key, std::clamp(static_cast<int>(std::lround((mouse.x - at.x - 6.0f) / (size.x - 12.0f) * 4.0f)), 0, 4));
			if (hovered && ImGui::IsMouseDoubleClicked(0)) { curve = Curve{}; changed = true; }
			else if (active && ImGui::IsMouseDragging(0, 0.0f)) {
				float& y = curve.Y[memory->GetInt(key)];
				const float to = glm::clamp((end.y - 4.0f - mouse.y) / (size.y - 8.0f) * kTop, 0.0f, kTop);
				changed = to != y;
				y = to;
			}
			const ImU32 color = UI::Colors::Primary().ToImU32();
			ImVec2 last = place(0, curve.At(0));
			for (int i = 1; i <= 48; i++) { const ImVec2 p = place(i / 48.0f, curve.At(i / 48.0f)); dl->AddLine(last, p, color, 1.8f); last = p; }
			for (int i = 0; i < 5; i++) dl->AddCircleFilled(place(i / 4.0f, curve.Y[i]), active && memory->GetInt(key) == i ? 5.0f : 3.6f, UI::Colors::TextPrimary().ToImU32());
			if (hovered && !active) ImGui::SetTooltip("Drag the points. Double-click: flat again");
			ImGui::PopID();
			return changed;
		}
	}

	bool NaturePanel::Wanted(const char* label) const {
		const auto lower = [](std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
		return !m_Filter[0] || lower(label).find(lower(m_Filter)) != std::string::npos;
	}

	void NaturePanel::DrawRecipe() {
		UI::TextWrapped("Choose a part at the left, or click on it in the picture.", UI::TextVariant::Muted);
		ImGui::Spacing();
		UI::TextWrapped("A tree is a stem on the ground, stems on it, and leaves on those. A rock may have crystals on its surface, a trunk mushrooms on its bark. Any part may grow on any other.", UI::TextVariant::Muted);
	}

	void NaturePanel::DrawValue(Part& part, const ParamInfo& info) {
		const Part usual = MakePart(part.Is);
		const bool changed = info.Id != P::Place && std::abs(part.Get(info.Id) - usual.Get(info.Id)) > 1e-5f;
		const float left = ImGui::GetCursorPosX(), avail = ImGui::GetContentRegionAvail().x, column = std::clamp(avail * 0.4f, 90.0f, 180.0f);
		ImGui::PushID(info.Key);
		ImGui::AlignTextToFramePadding();
		if (changed) ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::Primary().ToImVec4());
		ImGui::PushClipRect(ImGui::GetCursorScreenPos(), ImVec2(ImGui::GetCursorScreenPos().x + column - 6.0f, ImGui::GetCursorScreenPos().y + ImGui::GetFrameHeight()), true);
		ImGui::TextUnformatted(info.Label);
		ImGui::PopClipRect();
		if (changed) ImGui::PopStyleColor();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s%s", info.Label, *info.Help ? "\n" : "", info.Help);
		ImGui::SameLine(left + column);
		const float reset = ImGui::GetFrameHeight();
		ImGui::SetNextItemWidth(std::max(avail - column - reset - 4.0f, 40.0f));
		float value = part.Get(info.Id);
		bool edited = false;
		if (!info.Options.empty()) {
			const int now = part.Int(info.Id);
			if (ImGui::BeginCombo("##v", info.Options[std::clamp(now, 0, static_cast<int>(info.Options.size()) - 1)])) {
				for (int i = 0; i < static_cast<int>(info.Options.size()); i++) if (ImGui::Selectable(info.Options[i], i == now)) { value = static_cast<float>(i); edited = true; }
				ImGui::EndCombo();
			}
		}
		else {
			const bool onStem = part.On && m_Asset->Of.Find(part.On) && m_Asset->Of.Find(part.On)->Is == Kind::Stem;
			// (long ranges: as fine near 0 as far from it)
			const bool wide = info.Min >= 0.0f && info.Max >= 20.0f && std::string_view(info.Format).find('\xC2') == std::string_view::npos;
			const char* format = part.Is == Kind::Stem && onStem && (info.Id == P::Length || info.Id == P::Radius) ? "x %.3f" : info.Id == P::Length ? "%.3f m" : info.Id == P::Radius ? "%.4f m" : info.Format;
			const float most = part.Is == Kind::Leaf && info.Id == P::Width ? 3.0f : info.Max;
			if (UI::SliderFloat("##v", &value, info.Min, most, format, wide ? ImGuiSliderFlags_Logarithmic : 0)) { if (info.Whole) value = std::round(value); edited = true; }
		}
		if (UI::ContextMenu::BeginForLastItem("##reset")) {
			if (UI::ContextMenu::Item("Reset", Icon::Undo)) { value = usual.Get(info.Id); edited = true; }
			UI::ContextMenu::End();
		}
		if (changed) {
			ImGui::SameLine(0, 4);
			if (UI::IconButton("##back", Icon::Undo, { .Size = reset, .Tooltip = "Back to the usual value", .Color = UI::Colors::TextMuted().ToImU32() })) { value = usual.Get(info.Id); edited = true; }
		}
		if (edited) { part.Set(info.Id, value); Changed(); }
		ImGui::PopID();
	}

	void NaturePanel::DrawLook(Part& part) {
		const auto color = [&](const char* label, int which, const char* help) {
			if (!Wanted(label)) return;
			UI::Color3 c(part.Colors[which]);
			if (UI::PropertyColor(label, c, help)) { part.Colors[which] = c; Changed(); }
		};
		if (part.Material.empty() && part.Is != Kind::Crystal && part.Is != Kind::Model && part.Is != Kind::Lichen && Wanted("Photo")
			&& m_Photos.Row("Photo", part.Scan, part.Is != Kind::Leaf, "A real leaf, bark or stone, with its outline and its relief. None: the engine draws it")) {
			// (a leaf has the shape of the one it was cut from)
			if (const auto scan = Nature::FindScan(part.Scan); scan && !scan->Skin) part.Set(P::Width, scan->Wide).Set(P::Stalk, 0.0f);
			Changed();
		}
		if (part.Material.empty() && part.Is != Kind::Model) {
			const Pattern pattern = part.As<Pattern>(P::Pattern);
			const bool plant = pattern == Pattern::Leaf || pattern == Pattern::Petal || pattern == Pattern::Needles || pattern == Pattern::Flesh || pattern == Pattern::Crystal;
			color("Color", 0, "Its main colour");
			if (part.Is == Kind::Lichen) { color("Cups", 1, "Its cups and discs"); color("Underside", 2, "Under its lobes and straps"); }
			if (part.Is == Kind::Leaf && part.Get(P::Underside) > 0.0f) color("Underside Color", 2, "Of its lower face");
			if (plant) color(pattern == Pattern::Petal ? "Heart" : pattern == Pattern::Flesh ? "Spots" : pattern == Pattern::Crystal ? "Milky" : "Other Tone", 1, "Leaves go from one to the other; the base of a petal, the spots of a mushroom, the root of a crystal");
			else if (part.Get(P::Growth) > 0.0f) color("Moss Or Snow", 1, "What grows on it");
			if (part.Is == Kind::Stem || part.Is == Kind::Rock || part.Is == Kind::Plate || (part.Is == Kind::Body && part.As<BodyForm>(P::Form) == BodyForm::Cap) || pattern == Pattern::Ore)
				color(part.Is == Kind::Rock ? "Hollows" : part.Is == Kind::Body ? "Gills" : "Inside", 2, "Where it was cut, its hollows, what is under it");
			if (part.Get(P::Glow) > 0.0f || (part.Is == Kind::Rock && part.Get(P::Veins) > 0.0f)) color(part.Is == Kind::Rock ? "Veins And Light" : "Light", 3, "Of what glows, and of the veins of a rock");
			for (const ParamInfo& info : Params())
				if (std::string_view(info.Group) == "Look" && info.For(part.Is) && Matters(m_Asset->Of, part, info.Id) && (m_Filter[0] ? Wanted(info.Label) : !m_Simple || Basic(part.Is, info.Id))) DrawValue(part, info);
		}
		if (!Wanted("Material")) return;
		if (UI::PropertyAssetPath("Material", part.Material, { ".lumat" })) Changed();
		if (part.Material.empty() && part.Is != Kind::Model) {
			if (UI::ButtonBlock("Edit As Nodes", UI::ButtonVariant::Default)) EditMaterial(part);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Saves this look as a material of the project, to change it with nodes");
		}
	}

	void NaturePanel::DrawModel(Part& part) {
		if (!UI::PropertyAssetPath("Model", part.Mesh, { ".lumesh" })) return;
		if (const auto solid = Nature::OpenSolid(part.Mesh)) part.Set(P::Length, glm::clamp(solid->Height(), Info(P::Length).Min, Info(P::Length).Max));
		m_Sprout = true;
		Changed();
	}

	void NaturePanel::EditMaterial(Part& part) {
		const std::filesystem::path folder = m_Asset->Path.parent_path();
		const std::string name = m_Asset->Path.stem().string() + " " + part.Name;
		std::filesystem::path path = folder / (name + ".lumat");
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / (name + " " + std::to_string(i) + ".lumat");
		MaterialAsset material(path.stem().string());
		SetLook(material, part, Skin::Outside);
		if (!material.SaveToFile(path)) { LNX_LOG_ERROR("Cannot save {0}", path.string()); return; }
		part.Material = UI::StoredAssetPath(path);
		Changed();
		if (OnEditMaterial) OnEditMaterial(path);
	}

	bool NaturePanel::DrawHeader(Part& part) {
		Recipe& recipe = m_Asset->Of;
		const uint32_t id = part.Id;
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgCard().ToImVec4());
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
		ImGui::BeginChild("##header", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
		const ImVec2 at = ImGui::GetCursorScreenPos();
		DrawKind(ImGui::GetWindowDrawList(), part.Is, at, 34.0f, ColorOf(part.Is));
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 44.0f);
		ImGui::BeginGroup();
		ImGui::SetNextItemWidth(-FLT_MIN);
		char name[96];
		snprintf(name, sizeof(name), "%s", part.Name.c_str());
		if (ImGui::InputText("##partName", name, sizeof(name)) && name[0]) { part.Name = name; Changed(); }
		ImGui::PushStyleColor(ImGuiCol_Text, ColorOf(part.Is));
		ImGui::TextUnformatted(KindName(part.Is));
		ImGui::PopStyleColor();
		ImGui::EndGroup();
		ImGui::PushStyleColor(ImGuiCol_Text, UI::Colors::TextMuted().ToImVec4());
		ImGui::TextWrapped("%s", KindHelp(part.Is));
		ImGui::PopStyleColor();

		const float side = ImGui::GetFrameHeight();
		int action = 0;
		if (UI::IconButton("##duplicate", Icon::Duplicate, { .Size = side, .Tooltip = "Duplicate, with all that grows on it" })) action = 1;
		ImGui::SameLine();
		if (UI::IconButton("##delete", Icon::Trash, { .Size = side, .Tooltip = "Delete, with all that grows on it", .Color = UI::Colors::Danger().ToImU32() })) action = 2;
		ImGui::SameLine();
		if (UI::IconButton("##moveUp", Icon::Up, { .Size = side, .Enabled = part.On != 0, .Tooltip = "Move up: it grows on what its host grows on" })) action = 3;
		ImGui::SameLine(0, 10);
		const Part* host = recipe.Find(part.On);
		uint32_t to = part.On;
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##on", (std::string("On ") + (host ? host->Name : "the ground")).c_str())) {
			if (ImGui::Selectable("The ground", part.On == 0)) to = 0;
			for (const Part& one : recipe.Parts) {
				if (one.Id == part.Id) continue;
				ImGui::PushID(static_cast<int>(one.Id));
				if (ImGui::Selectable(one.Name.c_str(), part.On == one.Id)) to = one.Id;
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("What it grows on. It can also be dragged in the list");
		ImGui::EndChild();
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();

		if (action == 3 && host) to = host->On;
		if (action == 1) m_Selected = recipe.Duplicate(id);
		else if (action == 2) { recipe.Remove(id); m_Selected = 0; }
		else if (to == part.On || !recipe.Move(id, to)) return true;
		Changed();
		return false;
	}

	void NaturePanel::DrawValues(Part& part) {
		if (!DrawHeader(part)) return;
		Recipe& recipe = m_Asset->Of;
		ImGui::Spacing();
		const float toggle = ImGui::CalcTextSize("SimpleAll").x + ImGui::GetStyle().FramePadding.x * 4.0f + 8.0f;
		ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - toggle, 60.0f));
		ImGui::InputTextWithHint("##valueSearch", "Search a value...", m_Filter, sizeof(m_Filter));
		ImGui::SameLine(0, 4);
		if (NatureUI::Chip("Simple##values", m_Simple)) m_Simple = true;
		ImGui::SameLine(0, 0);
		if (NatureUI::Chip("All##values", !m_Simple)) m_Simple = false;
		if (part.Is == Kind::Model) DrawModel(part);

		struct Group { const char* Name; bool Open; Icon Symbol; };
		constexpr Group groups[] = { { "Place", true, Icon::Move }, { "Shape", true, Icon::Scale }, { "Crown", false, Icon::Branch }, { "Wood", false, Icon::Branch }, { "Growth", false, Icon::Branch }, { "Lichen", true, Icon::Child }, { "Relief", false, Icon::TriangleGroups }, { "Veins", false, Icon::Link }, { "Look", true, Icon::Palette }, { "Detail", false, Icon::Wireframe } };
		const bool searching = m_Filter[0] != 0;
		for (const Group& group : groups) {
			const std::string_view name = group.Name;
			const bool look = name == "Look";
			const auto shows = [&](const ParamInfo& i) {
				return name == i.Group && i.For(part.Is) && Matters(recipe, part, i.Id) && (searching ? Wanted(i.Label) : !m_Simple || Basic(part.Is, i.Id));
			};
			const auto params = Params();
			const bool curve = !searching && !m_Simple && ((name == "Place" && part.On && part.Is != Kind::Lichen) || (name == "Shape" && (part.Is == Kind::Stem || (part.Is == Kind::Body && part.As<BodyForm>(P::Form) == BodyForm::Drawn))));
			const bool any = std::any_of(params.begin(), params.end(), shows);
			if (look ? searching && !any && !Wanted("Photo") && !Wanted("Color") && !Wanted("Material") : !any && !curve) continue;
			if (searching) ImGui::SetNextItemOpen(true);
			const bool opened = ImGui::CollapsingHeader(("      " + std::string(group.Name) + "###" + group.Name).c_str(), group.Open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
			const float glyph = ImGui::GetTextLineHeight() * 0.9f;
			UI::DrawIcon(ImGui::GetWindowDrawList(), group.Symbol, ImVec2(ImGui::GetItemRectMin().x + ImGui::GetTreeNodeToLabelSpacing(), ImGui::GetItemRectMin().y + (ImGui::GetItemRectSize().y - glyph) * 0.5f), glyph, UI::Colors::Primary().ToImU32());
			if (!opened) continue;
			ImGui::PushID(group.Name);
			if (look) DrawLook(part);
			else for (const ParamInfo& info : params) if (shows(info)) DrawValue(part, info);
			if (curve && name == "Place") {
				ImGui::TextDisabled("Sizes, from the base to the tip of what it grows on");
				if (CurveField("sizes", part.Sizes)) Changed();
			}
			if (curve && name == "Shape") {
				ImGui::TextDisabled("Thickness, from its base to its tip");
				if (CurveField("profile", part.Profile)) Changed();
			}
			ImGui::PopID();
			ImGui::Spacing();
		}
	}

}
