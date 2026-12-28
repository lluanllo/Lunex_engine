#include "stpch.h"
#include "NaturePanel.h"

#include "NatureCommon.h"
#include "Resources/Mesh/Model.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

namespace Lunex {

	using namespace Nature;
	using NatureUI::ColorOf;
	using NatureUI::Count;
	using NatureUI::DrawKind;
	using UI::Icon;

	namespace {
		enum class Needs { Nothing, Part, Stem };

		struct Ready {
			const char* Name;
			const char* Help;
			Icon Symbol;
			Needs Of;
			uint32_t (*Add)(Recipe& r, uint32_t on);   // what is chosen after
		};

		using Values = std::initializer_list<std::pair<P, float>>;
		template<typename E> constexpr float N(E value) { return static_cast<float>(value); }

		// The new part, by its id (Add moves the others)
		uint32_t Grow(Recipe& r, Kind kind, const char* name, uint32_t on, Values values) {
			Part& part = r.Add(kind, name, on);
			for (const auto& [id, value] : values) part.Set(id, value);
			return part.Id;
		}
		void Photo(Recipe& r, uint32_t id, const char* scan, float tint, float width) {
			Part& part = *r.Find(id);
			part.Scan = std::string("assets/nature/") + scan;
			part.Set(P::Tint, tint);
			if (width > 0.0f) part.Set(P::Width, width).Set(P::Stalk, 0.0f);
		}
		// The bark of what it grows on
		void SameBark(Recipe& r, uint32_t id, uint32_t of) {
			const std::string scan = r.Find(of)->Scan;
			r.Find(id)->Scan = scan;
		}

		const Ready kReady[] = {
			{ "Knots And Scars", "Scars of lost branches on the chosen stem", Icon::Burst, Needs::Stem, [](Recipe& r, uint32_t on) {
				r.Find(on)->Set(P::Knots, 10).Set(P::KnotSize, 0.35f).Set(P::KnotHoles, 0.3f);
				return on;
			} },
			{ "Make It Hollow", "Opens the chosen stem, with a broken end", Icon::EntityEmpty, Needs::Stem, [](Recipe& r, uint32_t on) {
				r.Find(on)->Set(P::Hollow, 0.7f).Set(P::Tunnel, 1).Set(P::Open, 0.35f).Set(P::End, StemEnd::Broken).Set(P::Splinters, 1.5f);
				return on;
			} },
			{ "Moss", "Sprigs where it looks at the sky", Icon::AssetImage, Needs::Nothing, [](Recipe& r, uint32_t on) {
				const uint32_t id = Grow(r, Kind::Leaf, "Moss", on, { { P::Amount, 400 }, { P::FacingUp, 0.45f }, { P::Length, 0.045f }, { P::Angle, 34 }, { P::SizeVary, 0.4f }, { P::FaceLight, 0 }, { P::Round, 0 }, { P::Detail, 0.4f } });
				Part& part = *r.Find(id);
				if (on) part.Set(P::Place, Place::Surface);
				else part.Set(P::Area, 0.22f);
				part.Colors = { { { 0.1f, 0.17f, 0.02f }, { 0.19f, 0.23f, 0.03f } } };
				Photo(r, id, "MossSprig", 0.4f, 0.5f);
				return id;
			} },
			{ "Shelf Mushrooms", "Brackets on the side of the chosen part", Icon::EntityPointLight, Needs::Part, [](Recipe& r, uint32_t on) {
				const uint32_t id = Grow(r, Kind::Body, "Shelf mushrooms", on, { { P::Place, N(Place::Surface) }, { P::Amount, 16 }, { P::FacingUp, -0.35f }, { P::From, 0.35f }, { P::To, 0.7f }, { P::Form, N(BodyForm::Shelf) }, { P::Length, 0.035f }, { P::Width, 0.19f }, { P::Sink, 0.1f }, { P::Lumps, 0.4f }, { P::SizeVary, 0.5f }, { P::Pattern, N(Pattern::Bands) } });
				r.Find(id)->Colors = { { { 0.24f, 0.12f, 0.05f }, { 0.5f, 0.34f, 0.18f }, { 0.68f, 0.6f, 0.46f } } };
				return id;
			} },
			{ "Broken Branches", "Stumps of branches on the chosen stem", Icon::Cut, Needs::Stem, [](Recipe& r, uint32_t on) {
				const uint32_t id = Grow(r, Kind::Stem, "Broken branches", on, { { P::Amount, 5 }, { P::From, 0.1f }, { P::To, 0.95f }, { P::Length, 0.13f }, { P::Radius, 0.24f }, { P::TipRadius, 0.75f }, { P::End, N(StemEnd::Broken) }, { P::Splinters, 2.2f }, { P::Angle, 60 }, { P::AngleEnd, 50 }, { P::Wander, 20 }, { P::SizeVary, 0.5f }, { P::Knots, 2 }, { P::Bare, 0.5f } });
				SameBark(r, id, on);
				return id;
			} },
			{ "Roots", "Roots that crawl from the foot of the chosen stem", Icon::Hierarchy, Needs::Stem, [](Recipe& r, uint32_t on) {
				const uint32_t id = Grow(r, Kind::Stem, "Roots", on, { { P::Amount, 7 }, { P::Group, 7 }, { P::From, 0 }, { P::To, 0.02f }, { P::Length, 0.42f }, { P::Radius, 0.36f }, { P::TipRadius, 0.12f }, { P::Angle, 96 }, { P::AngleEnd, 96 }, { P::Creep, 0.75f }, { P::Wander, 45 }, { P::SizeVary, 0.35f }, { P::Forks, 1 } });
				SameBark(r, id, on);
				return id;
			} },
			{ "Ivy Leaves", "Creeping vines with their leaves", Icon::Link, Needs::Nothing, [](Recipe& r, uint32_t on) {
				const uint32_t vine = Grow(r, Kind::Stem, "Vines", on, { { P::Amount, 9 }, { P::Area, on ? 0.0f : 0.15f }, { P::Length, on ? 0.6f : 1.7f }, { P::Radius, on ? 0.08f : 0.005f }, { P::TipRadius, 0.25f }, { P::Angle, 70 }, { P::AngleEnd, 88 }, { P::Creep, 1 }, { P::Wander, 75 }, { P::WanderSize, 4 }, { P::SizeVary, 0.4f } });
				r.Find(vine)->Colors = { { { 0.14f, 0.1f, 0.06f }, { 0.13f, 0.17f, 0.05f } } };
				const uint32_t leaves = Grow(r, Kind::Leaf, "Ivy leaves", vine, { { P::Amount, 44 }, { P::Arrange, N(Arrange::TwoRows) }, { P::Length, 0.09f }, { P::Stalk, 0.25f }, { P::Angle, 60 }, { P::AngleEnd, 50 }, { P::AngleVary, 20 }, { P::FaceLight, 0.8f }, { P::SizeVary, 0.35f }, { P::Roughness, 0.36f }, { P::Translucent, 0.25f }, { P::Detail, 0.5f } });
				r.Find(leaves)->Colors = { { { 0.035f, 0.1f, 0.022f }, { 0.13f, 0.22f, 0.06f } } };
				Photo(r, leaves, "IvyLeaf", 0.6f, 1.1f);
				return leaves;
			} },
			{ "Branches From An Atlas", "Flat twigs cut from a picture of yours, crossed for volume", Icon::AssetImage, Needs::Nothing, [](Recipe& r, uint32_t on) {
				const uint32_t id = Grow(r, Kind::Leaf, "Branches", on, { { P::Amount, 12 }, { P::Length, 0.4f }, { P::Width, 0.6f }, { P::Stalk, 0 }, { P::Cross, 2 }, { P::Angle, 55 }, { P::AngleEnd, 35 } });
				if (on) r.Find(id)->Set(P::Place, Place::Along);
				return id;
			} },
			{ "A 3D Model", "A .lumesh of the project, as many times as you want", Icon::EntityMesh, Needs::Nothing, [](Recipe& r, uint32_t on) {
				return Grow(r, Kind::Model, "Model", on, { { P::Amount, on ? 5.0f : 1.0f } });
			} },
		};

		// A card of the menu of parts: a drawing, its name and what it is
		bool Card(const char* id, const char* name, const char* help, float width, bool enabled, const std::function<void(ImDrawList*, ImVec2, float)>& symbol) {
			const float height = ImGui::GetTextLineHeight() * 3.0f + 12.0f;
			const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + width, at.y + height);
			ImGui::BeginDisabled(!enabled);
			const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, height));
			const bool hovered = ImGui::IsItemHovered();
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(at, end, (hovered ? UI::Colors::BgHover() : UI::Colors::BgCard()).ToImU32(), 6.0f);
			if (hovered) dl->AddRect(at, end, UI::Colors::Primary().ToImU32(), 6.0f);
			symbol(dl, ImVec2(at.x + 8.0f, at.y + 8.0f), 24.0f);
			dl->AddText(ImVec2(at.x + 40.0f, at.y + 5.0f), ImGui::GetColorU32(ImGuiCol_Text), name);
			dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.88f, ImVec2(at.x + 40.0f, at.y + 6.0f + ImGui::GetTextLineHeight()), UI::Colors::TextMuted().ToImU32(), help, nullptr, width - 46.0f);
			ImGui::EndDisabled();
			return pressed && enabled;
		}
	}

	// ------------------------------------------------------------------ parts

	void NaturePanel::AddPart(Kind kind, uint32_t on) {
		Part& part = m_Asset->Of.Add(kind, KindName(kind), on);
		if (on) {
			// Something to see at once
			part.Set(P::Amount, kind == Kind::Leaf ? 24.0f : kind == Kind::Stem ? 8.0f : 5.0f);
			const Part* host = m_Asset->Of.Find(on);
			if (kind == Kind::Stem && host->Is == Kind::Stem) part.Set(P::Length, 0.4f).Set(P::Radius, 0.45f).Set(P::From, 0.25f);
			if (host->Is != Kind::Stem) part.Set(P::Place, Place::Surface);
		}
		m_Selected = part.Id;
		Changed();
	}

	void NaturePanel::DrawPartMenu(Part& part) {
		if (!UI::ContextMenu::BeginForLastItem("##part")) return;
		const uint32_t id = part.Id;
		m_Selected = id;
		UI::ContextMenu::Header(part.Is == Kind::Leaf ? Icon::Child : Icon::Hierarchy, ColorOf(part.Is), part.Name, KindHelp(part.Is));
		if (UI::ContextMenu::BeginSubmenu("Grow On It", Icon::Plus)) {
			for (int k = 0; k < static_cast<int>(Kind::Count); k++) if (UI::ContextMenu::Item(KindName(static_cast<Kind>(k)), Icon::Child)) { AddPart(static_cast<Kind>(k), id); UI::ContextMenu::EndSubmenu(); UI::ContextMenu::End(); return; }
			UI::ContextMenu::EndSubmenu();
		}
		if (UI::ContextMenu::Item("Rename", Icon::Pencil, "Double-click")) { m_RenamedPart = id; m_Renaming = part.Name; }
		if (UI::ContextMenu::Item("Duplicate", Icon::Duplicate)) { m_Selected = m_Asset->Of.Duplicate(id); Changed(); }
		else if (UI::ContextMenu::CheckItem("Hidden", Icon::Eye, part.Hidden)) { part.Hidden = !part.Hidden; Changed(); }
		else if (UI::ContextMenu::DangerItem("Delete", Icon::Trash)) { m_Asset->Of.Remove(id); m_Selected = 0; Changed(); }
		UI::ContextMenu::End();
	}

	float NaturePanel::DrawPart(uint32_t id, int depth) {
		Recipe& recipe = m_Asset->Of;
		Part* part = recipe.Find(id);
		if (!part) return 0.0f;
		ImGui::PushID(static_cast<int>(id));
		const float height = ImGui::GetFrameHeight() + 6.0f, width = ImGui::GetContentRegionAvail().x, eye = ImGui::GetFrameHeight() * 0.9f;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float x = at.x + 6.0f + depth * 16.0f, middle = at.y + height * 0.5f, textY = at.y + (height - ImGui::GetTextLineHeight()) * 0.5f;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGui::SetNextItemAllowOverlap();
		if (m_RenamedPart == id) {
			ImGui::SetCursorScreenPos(ImVec2(x + 24.0f, at.y + 3.0f));
			ImGui::SetNextItemWidth(at.x + width - x - 24.0f);
			char text[96];
			snprintf(text, sizeof(text), "%s", m_Renaming.c_str());
			if (!ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
			const bool done = ImGui::InputText("##name", text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
			m_Renaming = text;
			if (done || ImGui::IsItemDeactivated()) {
				if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !m_Renaming.empty() && m_Renaming != part->Name) { part->Name = m_Renaming; Changed(); }
				m_RenamedPart = 0;
			}
			ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
			ImGui::Dummy(ImVec2(0, 0));
		}
		else {
			if (ImGui::InvisibleButton("##row", ImVec2(std::max(width - eye - 4.0f, 1.0f), height))) m_Selected = id;
			const bool hovered = ImGui::IsItemHovered();
			if (hovered) m_Hovered = id;
			if (hovered && ImGui::IsMouseDoubleClicked(0)) { m_RenamedPart = id; m_Renaming = part->Name; }
			if (id == m_Selected || hovered) dl->AddRectFilled(at, ImVec2(at.x + width, at.y + height), (id == m_Selected ? UI::Colors::Primary().WithAlpha(0.35f) : UI::Colors::BgHover()).ToImU32(), 4.0f);
			if (ImGui::BeginDragDropSource()) {
				ImGui::SetDragDropPayload("NATURE_PART", &id, sizeof(id));
				ImGui::Text("%s: drop it on what it grows on", part->Name.c_str());
				ImGui::EndDragDropSource();
			}
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("NATURE_PART"))
					if (recipe.Move(*static_cast<const uint32_t*>(payload->Data), id)) { Changed(); ImGui::EndDragDropTarget(); ImGui::PopID(); return 0.0f; }
				ImGui::EndDragDropTarget();
			}
			const size_t count = recipe.Parts.size();
			DrawPartMenu(*part);
			if (recipe.Parts.size() != count) { ImGui::PopID(); return 0.0f; }
			part = recipe.Find(id);
			const ImU32 text = (part->Hidden ? UI::Colors::TextDisabled() : UI::Colors::TextPrimary()).ToImU32();
			DrawKind(dl, part->Is, ImVec2(x, middle - 9.0f), 18.0f, part->Hidden ? text : ColorOf(part->Is));
			// Pieces and triangles
			std::string numbers;
			if (m_Grown && m_Grown->Shown && !part->Hidden) {
				size_t pieces = 0, triangles = 0;
				for (const auto& [of, many] : m_Grown->Pieces) if (of == id) pieces = many;
				const auto& meshes = m_Grown->Shown->GetMeshes();
				for (size_t m = 0; m < meshes.size() && m < m_Grown->Parts.size(); m++) if (m_Grown->Parts[m].first == id) triangles += meshes[m]->GetIndices().size() / 3;
				if (pieces > 1) numbers = Count(pieces) + " | ";
				if (triangles) numbers += Count(triangles);
			}
			const float small = ImGui::GetFontSize() * 0.85f;
			const float wide = numbers.empty() ? 0.0f : ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, 0.0f, numbers.c_str()).x;
			const float right = at.x + width - eye - 8.0f;
			dl->PushClipRect(at, ImVec2(std::max(right - wide - 6.0f, x + 40.0f), at.y + height), true);
			dl->AddText(ImVec2(x + 24.0f, textY), text, part->Name.c_str());
			dl->PopClipRect();
			if (wide > 0.0f && right - wide > x + 44.0f) dl->AddText(ImGui::GetFont(), small, ImVec2(right - wide, middle - small * 0.5f), UI::Colors::TextMuted().ToImU32(), numbers.c_str());
			ImGui::SameLine(0, 0);
			ImGui::SetCursorScreenPos(ImVec2(at.x + width - eye - 2.0f, middle - eye * 0.5f));
			if (UI::IconButton("##eye", Icon::Eye, { .Size = eye, .Tooltip = "Show or hide it, with all that grows on it", .Color = (part->Hidden ? UI::Colors::TextDisabled() : UI::Colors::TextPrimary()).ToImU32() })) { part->Hidden = !part->Hidden; Changed(); }
			ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
			ImGui::Dummy(ImVec2(0, 0));
		}
		ImGui::PopID();
		std::vector<uint32_t> children;
		for (const Part& one : recipe.Parts) if (one.On == id) children.push_back(one.Id);
		float last = 0.0f;
		for (uint32_t child : children) {
			const float at2 = DrawPart(child, depth + 1);
			if (at2 == 0.0f) return 0.0f;
			dl->AddLine(ImVec2(x + 8.0f, at2), ImVec2(x + 14.0f, at2), UI::Colors::BorderLight().ToImU32());
			last = at2;
		}
		if (last > 0.0f) dl->AddLine(ImVec2(x + 8.0f, at.y + height - 4.0f), ImVec2(x + 8.0f, last), UI::Colors::BorderLight().ToImU32());
		return middle;
	}

	void NaturePanel::DrawParts() {
		Recipe& recipe = m_Asset->Of;
		ImGui::BeginChild("##tree");
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 0));
		std::vector<uint32_t> ground;
		for (const Part& one : recipe.Parts) if (one.On == 0) ground.push_back(one.Id);
		for (uint32_t id : ground) if (DrawPart(id, 0) == 0.0f) break;
		ImGui::PopStyleVar();
		ImGui::Spacing();
		if (ImGui::Button("+ Add Part##nature", ImVec2(-FLT_MIN, ImGui::GetFrameHeight() + 6.0f))) ImGui::OpenPopup("##addPart");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("A new part, on the chosen one or on the ground");
		DrawAddMenu();
		// The rest of the list: nothing chosen, or a part that goes back to the ground
		const ImVec2 rest = ImGui::GetContentRegionAvail();
		if (ImGui::InvisibleButton("##ground", ImVec2(std::max(rest.x, 1.0f), std::max(rest.y, 24.0f)))) m_Selected = 0;
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("NATURE_PART")) if (recipe.Move(*static_cast<const uint32_t*>(payload->Data), 0)) Changed();
			ImGui::EndDragDropTarget();
		}
		ImGui::EndChild();
	}

	void NaturePanel::DrawAddMenu() {
		constexpr float kCard = 230.0f;
		ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, ImGui::GetMainViewport()->WorkSize.y * 0.8f));
		if (!ImGui::BeginPopup("##addPart")) return;
		const Part* chosen = m_Asset->Of.Find(m_Selected);
		const uint32_t selected = chosen ? chosen->Id : 0;
		const bool stem = chosen && chosen->Is == Kind::Stem;
		ImGui::BeginDisabled(!chosen);
		if (NatureUI::Chip("On The Selected Part##nature", chosen && m_AddOnSelected)) m_AddOnSelected = true;
		ImGui::EndDisabled();
		ImGui::SameLine(0, 4);
		if (NatureUI::Chip("On The Ground##nature", !chosen || !m_AddOnSelected)) m_AddOnSelected = false;
		if (chosen) { ImGui::SameLine(); ImGui::TextDisabled("%s", chosen->Name.c_str()); }
		const uint32_t on = m_AddOnSelected ? selected : 0;

		ImGui::SeparatorText("Kinds");
		for (int k = 0; k < static_cast<int>(Kind::Count); k++) {
			const Kind kind = static_cast<Kind>(k);
			if (k % 2) ImGui::SameLine();
			if (Card((std::string(KindName(kind)) + "##addKind").c_str(), KindName(kind), KindHelp(kind), kCard, true,
				[kind](ImDrawList* dl, ImVec2 p, float size) { DrawKind(dl, kind, p, size, ColorOf(kind)); })) { AddPart(kind, on); ImGui::CloseCurrentPopup(); }
		}
		ImGui::SeparatorText("Ready Made");
		int i = 0;
		for (const Ready& ready : kReady) {
			if (i++ % 2) ImGui::SameLine();
			// (those that change a part are always of the chosen one)
			const bool enabled = ready.Of == Needs::Nothing || (ready.Of == Needs::Part ? selected != 0 : stem);
			const char* help = enabled ? ready.Help : ready.Of == Needs::Stem ? "Choose a stem first" : "Choose a part first";
			if (Card((std::string(ready.Name) + "##addReady").c_str(), ready.Name, help, kCard, enabled,
				[&ready](ImDrawList* dl, ImVec2 p, float size) { UI::DrawIcon(dl, ready.Symbol, p, size, UI::Colors::Primary().ToImU32()); })) {
				m_Selected = ready.Add(m_Asset->Of, ready.Of == Needs::Nothing ? on : selected);
				if (std::string_view(ready.Name) == "Branches From An Atlas") { m_MadeFor = m_Selected; m_Maker.Open(false); }
				Changed();
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndPopup();
	}

}
