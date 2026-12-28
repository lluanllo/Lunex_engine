#include "stpch.h"
#include "NaturePanel.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Editor/Undo/UndoDocuments.h"
#include "Nature/Looks.h"
#include "Nature/Presets.h"
#include "Nature/Scan.h"
#include "Project/Project.h"
#include "Renderer/MaterialPreviewRenderer.h"
#include "Resources/Mesh/Model.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Input/Shortcuts.h"
#include "UI/LunexUI.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace Lunex {

	using namespace Nature;
	using UI::Icon;

	namespace {
		constexpr int kOthers = 8;

		ImU32 ColorOf(Kind kind) {
			constexpr ImU32 colors[] = { IM_COL32(176, 128, 84, 255), IM_COL32(120, 190, 80, 255), IM_COL32(224, 120, 110, 255), IM_COL32(150, 116, 92, 255), IM_COL32(160, 160, 158, 255), IM_COL32(130, 190, 240, 255) };
			return colors[static_cast<int>(kind)];
		}

		// A small drawing of each kind
		void DrawKind(ImDrawList* dl, Kind kind, ImVec2 p, float size, ImU32 color) {
			const auto at = [&](float x, float y) { return ImVec2(p.x + x * size, p.y + y * size); };
			const float line = std::max(1.2f, size * 0.09f);
			switch (kind) {
				case Kind::Stem:
					dl->AddBezierQuadratic(at(0.42f, 0.95f), at(0.5f, 0.5f), at(0.62f, 0.06f), color, line * 1.7f);
					dl->AddLine(at(0.48f, 0.56f), at(0.14f, 0.26f), color, line); dl->AddLine(at(0.53f, 0.42f), at(0.9f, 0.24f), color, line);
					break;
				case Kind::Leaf:
					dl->PathLineTo(at(0.12f, 0.9f)); dl->PathBezierQuadraticCurveTo(at(0.08f, 0.2f), at(0.9f, 0.1f)); dl->PathBezierQuadraticCurveTo(at(0.9f, 0.86f), at(0.12f, 0.9f));
					dl->PathStroke(color, 0, line);
					dl->AddLine(at(0.12f, 0.9f), at(0.62f, 0.38f), color, line * 0.8f);
					break;
				case Kind::Body:
					dl->PathArcTo(at(0.5f, 0.52f), size * 0.42f, 3.14159f, 6.28318f); dl->PathFillConvex(color);
					dl->AddLine(at(0.5f, 0.5f), at(0.5f, 0.95f), color, line * 2.2f);
					break;
				case Kind::Plate: {
					const ImVec2 q[] = { at(0.2f, 0.12f), at(0.62f, 0.05f), at(0.8f, 0.5f), at(0.68f, 0.95f), at(0.26f, 0.86f) };
					dl->AddPolyline(q, 5, color, ImDrawFlags_Closed, line); dl->AddLine(at(0.4f, 0.2f), at(0.46f, 0.8f), color, line * 0.7f);
					break;
				}
				case Kind::Rock: {
					const ImVec2 q[] = { at(0.05f, 0.85f), at(0.16f, 0.4f), at(0.46f, 0.14f), at(0.82f, 0.3f), at(0.96f, 0.85f) };
					dl->AddPolyline(q, 5, color, ImDrawFlags_Closed, line); dl->AddLine(at(0.46f, 0.14f), at(0.56f, 0.5f), color, line * 0.8f); dl->AddLine(at(0.56f, 0.5f), at(0.96f, 0.85f), color, line * 0.8f);
					break;
				}
				default: {
					const ImVec2 q[] = { at(0.5f, 0.03f), at(0.78f, 0.3f), at(0.7f, 0.96f), at(0.3f, 0.96f), at(0.22f, 0.3f) };
					dl->AddPolyline(q, 5, color, ImDrawFlags_Closed, line); dl->AddLine(at(0.22f, 0.3f), at(0.52f, 0.38f), color, line * 0.8f); dl->AddLine(at(0.52f, 0.38f), at(0.78f, 0.3f), color, line * 0.8f); dl->AddLine(at(0.52f, 0.38f), at(0.5f, 0.96f), color, line * 0.8f);
					break;
				}
			}
		}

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
				case P::Tint: return !part.Scan.empty();
				case P::Place: return host != nullptr;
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
				case P::Hollow: return part.As<StemEnd>(P::End) == StemEnd::Sawn || part.As<StemEnd>(P::End) == StemEnd::Broken;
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
				case P::GlowAt: case P::Pulse: return part.Get(P::Glow) > 0.0f;
				default: return true;
			}
		}

		// Only what is asked for the mesh: colours and the rest of its look need no new one
		Recipe ShapeOf(Recipe recipe) {
			for (Part& part : recipe.Parts) {
				for (const ParamInfo& info : Params()) if (std::string_view(info.Group) == "Look") part.Set(info.Id, 0.0f);
				part.Colors = {};
				part.Material.clear();
				part.Name.clear();
			}
			return recipe;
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
			dl->AddLine(ImVec2(at.x, place(0, 1).y), ImVec2(end.x, place(0, 1).y), IM_COL32(255, 255, 255, 26));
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
			for (int i = 0; i < 5; i++) dl->AddCircleFilled(place(i / 4.0f, curve.Y[i]), active && memory->GetInt(key) == i ? 5.0f : 3.6f, IM_COL32_WHITE);
			if (hovered && !active) ImGui::SetTooltip("Drag the points. Double-click: flat again");
			ImGui::PopID();
			return changed;
		}

		bool ToolButton(const char* label, const char* tooltip, bool on = false) {
			if (on) ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Primary().ToImVec4());
			const bool pressed = ImGui::Button(label);
			if (on) ImGui::PopStyleColor();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
			ImGui::SameLine();
			return pressed;
		}

		std::string Count(size_t n) {
			char text[32];
			if (n >= 1'000'000) snprintf(text, sizeof(text), "%.2f M", n / 1e6);
			else if (n >= 10'000) snprintf(text, sizeof(text), "%.0f k", n / 1e3);
			else snprintf(text, sizeof(text), "%zu", n);
			return text;
		}
	}

	// ------------------------------------------------------------------ files

	NaturePanel::NaturePanel() {
		s_Instance = this;
		m_Preview.Grab = [this] { return DrawHandles(); };
	}
	NaturePanel::~NaturePanel() {
		if (m_Job) m_Job->Stop();
		for (Other& o : m_Others) if (o.Job) o.Job->Stop();
		if (s_Instance == this) s_Instance = nullptr;
	}

	void NaturePanel::Open(const std::filesystem::path& path) { if (s_Instance) s_Instance->OpenFile(path); }

	std::filesystem::path NaturePanel::CreateIn(const std::filesystem::path& folder, const std::string& name, const Recipe* recipe) {
		std::filesystem::path path = folder / (name + kAssetExtension);
		for (int i = 1; std::filesystem::exists(path); i++) path = folder / (name + "_" + std::to_string(i) + kAssetExtension);
		NatureAsset asset;
		asset.Path = path;
		asset.Name = path.stem().string();
		asset.Of = recipe ? *recipe : FindPreset("Oak")->Make();
		if (!asset.Save()) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		LNX_LOG_INFO("Nature created: {0}", path.string());
		if (s_Instance && !recipe) s_Instance->m_AskPreset = true;
		return path;
	}

	void NaturePanel::OpenFile(const std::filesystem::path& path) {
		const auto asset = NatureAsset::GetOrLoad(path);
		if (!asset) { LNX_LOG_ERROR("Cannot open {0}", path.string()); return; }
		if (asset != m_Asset) {
			if (m_Asset && m_Dirty) Save();
			m_Asset = asset;
			m_Dirty = false;
			m_Selected = asset->Of.Parts.empty() ? 0 : asset->Of.Parts.front().Id;
			m_Shown.reset(); m_Asked.reset(); m_OthersOf.reset();
			m_Grown = nullptr;
			m_ShowOthers = m_Placed = false;
			m_WholeTime = 0.0f;
			if (m_Job) { m_Job->Stop(); m_Job = nullptr; }
			m_Preview.Clear();
		}
		m_Open = true;
		m_Focus = 3;
	}

	void NaturePanel::Save() {
		if (!m_Asset) return;
		if (m_Asset->Save()) m_Dirty = false;
		else LNX_LOG_ERROR("Failed to save {0}", m_Asset->Path.string());
	}

	void NaturePanel::CollectDocuments(OpenDocuments& out) {
		if (!m_Asset) return;
		out.push_back({ m_Asset->Path, m_Dirty, [this] { Save(); return !m_Dirty; }, [this] { return m_Asset->FileText(); }, [this] {
			m_Asset->Forget();
			m_Asset = nullptr;
			m_Open = m_Dirty = false;
		} });
	}

	// ------------------------------------------------------------------ growing

	void NaturePanel::Grow() {
		const Recipe& now = m_Asset->Of;
		const bool holding = ImGui::IsMouseDown(ImGuiMouseButton_Left);
		if (m_Job && m_Job->IsDone()) {
			if (!m_Job->Result().Stopped) {
				if (m_AskedWhole) m_WholeTime = static_cast<float>(ImGui::GetTime() - m_AskedAt);
				m_Grown = Finish(m_Job->Of(), std::move(m_Job->Result()), m_Grown.get());
				m_Shown = m_Asked;
				m_ShownWhole = m_AskedWhole;
				if (!m_Placed) { m_Preview.ShowPerson(m_Grown->Max.y - m_Grown->Min.y > 1.0f); m_Placed = true; }   // (next to a flower it hides it)
				m_Preview.SetModel(m_Grown->Shown, m_Grown->Materials);
			}
			m_Job = nullptr;
		}
		if (m_Job) {
			// (what it is making is not wanted any more: a short one ends, a long one is stopped)
			if (*m_Asked != now && (!holding || ImGui::GetTime() - m_AskedAt > 0.4)) m_Job->Stop();
			return;
		}
		const bool shape = !m_Shown || ShapeOf(*m_Shown) != ShapeOf(now);
		if (!shape && *m_Shown != now && m_Grown) {
			for (size_t i = 0; i < m_Grown->Parts.size(); i++) {
				const Part *part = now.Find(m_Grown->Parts[i].first), *before = m_Shown->Find(m_Grown->Parts[i].first);
				if (!part || (before && *before == *part)) continue;
				Ref<MaterialAsset>& material = m_Grown->Materials[i];
				if (part->Material.empty() && material && material->GetPath().empty()) SetLook(*material, *part, m_Grown->Parts[i].second);
				else material = MaterialOf(*part, m_Grown->Parts[i].second);
			}
			m_Preview.SetMaterials(m_Grown->Materials);
			m_Shown = now;
		}
		if (!shape && (m_ShownWhole || holding)) return;
		// While it is dragged, as much detail as gives a new one in time
		const bool whole = !holding || (m_WholeTime > 0.0f && m_WholeTime < 0.07f);
		Recipe recipe = now;
		if (!whole) recipe.Detail *= glm::clamp(0.07f / std::max(m_WholeTime, 0.1f), 0.12f, 0.6f);
		m_Asked = now;
		m_AskedWhole = whole;
		m_AskedAt = ImGui::GetTime();
		m_Job = Growing::Start(std::move(recipe));
	}

	// ------------------------------------------------------------------ frame

	void NaturePanel::OnImGuiRender() {
		if (!m_Open || !m_Asset) return;
		UndoDocuments::TrackNature(m_Asset, [this] { m_Dirty = true; });
		const std::string title = "Nature - " + m_Asset->Path.stem().string() + (m_Dirty ? " *" : "") + "###NaturePanel";
		bool open = true;
		const bool visible = UI::BeginGraphWindow(title.c_str(), open, m_Focus);
		if (visible) {
			Shortcuts::ActivateIfFocused(ShortcutScope::NatureEditor);
			if (Shortcuts::Pressed("Nature.Save")) Save();
			Grow();
			DrawToolbar();
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
			const float height = ImGui::GetContentRegionAvail().y;
			ImGui::BeginChild("##parts", ImVec2(230.0f, height), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_ResizeX);
			DrawParts();
			ImGui::EndChild();
			ImGui::SameLine(0, 2);
			const float right = std::clamp(ImGui::GetContentRegionAvail().x * 0.34f, 260.0f, 420.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
			ImGui::BeginChild("##view", ImVec2(ImGui::GetContentRegionAvail().x - right - 2.0f, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			DrawView();
			ImGui::EndChild();
			ImGui::PopStyleVar();
			ImGui::SameLine(0, 2);
			ImGui::BeginChild("##values", ImVec2(0, height), ImGuiChildFlags_AlwaysUseWindowPadding);
			if (Part* part = m_Asset->Of.Find(m_Selected)) DrawValues(*part);
			else DrawRecipe();
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		ImGui::End();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void NaturePanel::DrawToolbar() {
		Recipe& recipe = m_Asset->Of;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		if (ToolButton("Save", "Save (Ctrl+S)")) Save();
		if (ToolButton("Presets", "Begin again from a tree, a flower, a rock, a crystal...") || m_AskPreset) { ImGui::OpenPopup("##presets"); m_AskPreset = false; }
		DrawPresets();
		if (ToolButton("Place In Scene", "Puts it in the scene. It can also be dragged from the Content Browser, or painted with the Scatter brush")) { Save(); if (OnPlace) OnPlace(m_Asset->Path); }
		ImGui::TextDisabled("|"); ImGui::SameLine();
		const auto field = [&](const char* label, float width) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", label); ImGui::SameLine(0, 4); ImGui::SetNextItemWidth(width); };
		int seed = static_cast<int>(recipe.Seed);
		field("Seed", 74.0f);
		if (ImGui::DragInt("##seed", &seed, 0.2f, 0, 1'000'000)) { recipe.Seed = static_cast<uint32_t>(std::max(seed, 0)); Changed(); }
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Another number, another one of its kind");
		ImGui::SameLine(0, 2);
		if (UI::IconButton("##dice", Icon::Refresh, { .Size = ImGui::GetFrameHeight(), .Tooltip = "Another one" })) { recipe.Seed = std::random_device{}() % 1'000'000; Changed(); }
		ImGui::SameLine();
		field("Size", 90.0f);
		if (UI::SliderFloat("##size", &recipe.Size, 0.01f, 20.0f, "x %.2f", ImGuiSliderFlags_Logarithmic)) Changed();
		ImGui::SameLine();
		field("Detail", 90.0f);
		if (UI::SliderFloat("##detail", &recipe.Detail, 0.05f, 4.0f, "x %.2f", ImGuiSliderFlags_Logarithmic)) Changed();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Triangles of all of it");
		ImGui::SameLine();
		if (ToolButton("Variations", "Others of its kind to choose from", m_ShowOthers)) { m_ShowOthers = !m_ShowOthers; m_OthersOf.reset(); }
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	void NaturePanel::DrawPresets() {
		if (!UI::PickerMenu::Begin("##presets")) return;
		std::vector<UI::PickerItem> items;
		for (const Preset& preset : Presets()) {
			const Kind kind = preset.Make().Parts.empty() ? Kind::Stem : preset.Make().Parts.back().Is;
			UI::PickerItem item;
			item.Category = preset.Group; item.Name = preset.Name; item.Help = preset.Help; item.Color = ColorOf(kind);
			item.Pick = [this, &preset] {
				m_Asset->Of = preset.Make();
				m_Selected = m_Asset->Of.Parts.front().Id;
				m_OthersOf.reset();
				m_Placed = false;
				Changed();
			};
			item.DrawSymbol = [kind](ImDrawList* dl, ImVec2 p, float size, ImU32 color) { DrawKind(dl, kind, p, size, color); };
			items.push_back(std::move(item));
		}
		UI::PickerMenu::Draw("NaturePresets", "What do you want to grow?", items);
		UI::PickerMenu::End();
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

	void NaturePanel::DrawPart(uint32_t id, int depth) {
		Recipe& recipe = m_Asset->Of;
		Part* part = recipe.Find(id);
		if (!part) return;
		ImGui::PushID(static_cast<int>(id));
		const float height = ImGui::GetFrameHeight() + 2.0f, width = ImGui::GetContentRegionAvail().x, eye = height * 0.8f;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float x = at.x + 6.0f + depth * 14.0f;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ImGui::SetNextItemAllowOverlap();
		if (m_RenamedPart == id) {
			ImGui::SetCursorScreenPos(ImVec2(x + height, at.y));
			ImGui::SetNextItemWidth(at.x + width - x - height);
			char text[96];
			snprintf(text, sizeof(text), "%s", m_Renaming.c_str());
			if (!ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
			const bool done = ImGui::InputText("##name", text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
			m_Renaming = text;
			if (done || ImGui::IsItemDeactivated()) {
				if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !m_Renaming.empty() && m_Renaming != part->Name) { part->Name = m_Renaming; Changed(); }
				m_RenamedPart = 0;
			}
		}
		else {
			if (ImGui::InvisibleButton("##row", ImVec2(width - eye - 4.0f, height))) m_Selected = id;
			const bool hovered = ImGui::IsItemHovered();
			if (hovered && ImGui::IsMouseDoubleClicked(0)) { m_RenamedPart = id; m_Renaming = part->Name; }
			if (id == m_Selected || hovered) dl->AddRectFilled(at, ImVec2(at.x + width, at.y + height), id == m_Selected ? UI::Colors::Primary().WithAlpha(0.35f).ToImU32() : IM_COL32(255, 255, 255, 14), 4.0f);
			if (ImGui::BeginDragDropSource()) {
				ImGui::SetDragDropPayload("NATURE_PART", &id, sizeof(id));
				ImGui::Text("%s: drop it on what it grows on", part->Name.c_str());
				ImGui::EndDragDropSource();
			}
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("NATURE_PART"))
					if (recipe.Move(*static_cast<const uint32_t*>(payload->Data), id)) { Changed(); ImGui::EndDragDropTarget(); ImGui::PopID(); return; }
				ImGui::EndDragDropTarget();
			}
			const std::vector<Part>* list = &recipe.Parts;
			const size_t count = list->size();
			DrawPartMenu(*part);
			if (recipe.Parts.size() != count) { ImGui::PopID(); return; }
			part = recipe.Find(id);
			const ImU32 text = part->Hidden ? IM_COL32(130, 130, 132, 255) : IM_COL32(225, 225, 228, 255);
			DrawKind(dl, part->Is, ImVec2(x, at.y + height * 0.16f), height * 0.68f, part->Hidden ? text : ColorOf(part->Is));
			dl->AddText(ImVec2(x + height, at.y + (height - ImGui::GetTextLineHeight()) * 0.5f), text, part->Name.c_str());
			if (m_Grown) for (const auto& [of, pieces] : m_Grown->Pieces) if (of == id && pieces > 1) {
				const std::string many = Count(pieces);
				dl->AddText(ImVec2(at.x + width - eye - 10.0f - ImGui::CalcTextSize(many.c_str()).x, at.y + (height - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(140, 140, 144, 255), many.c_str());
			}
			ImGui::SameLine(0, 0);
			ImGui::SetCursorScreenPos(ImVec2(at.x + width - eye - 2.0f, at.y + height * 0.1f));
			if (UI::IconButton("##eye", Icon::Eye, { .Size = eye, .Tooltip = "Show or hide it, with all that grows on it", .Color = part->Hidden ? IM_COL32(90, 90, 92, 255) : IM_COL32(200, 200, 204, 255) })) { part->Hidden = !part->Hidden; Changed(); }
		}
		ImGui::PopID();
		std::vector<uint32_t> children;
		for (const Part& one : recipe.Parts) if (one.On == id) children.push_back(one.Id);
		for (uint32_t child : children) DrawPart(child, depth + 1);
	}

	void NaturePanel::DrawParts() {
		Recipe& recipe = m_Asset->Of;
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Parts");
		ImGui::SameLine(ImGui::GetContentRegionAvail().x - 52.0f);
		if (ImGui::Button("+ Add", ImVec2(60.0f, 0))) ImGui::OpenPopup("##add");
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("A new part, on the chosen one or on the ground");
		if (UI::ContextMenu::Begin("##add")) {
			const Part* on = recipe.Find(m_Selected);
			const auto kinds = [&](uint32_t host) {
				for (int k = 0; k < static_cast<int>(Kind::Count); k++) {
					const Kind kind = static_cast<Kind>(k);
					ImGui::PushID(k + (host ? 100 : 0));
					if (UI::ContextMenu::Item(KindName(kind), Icon::Child)) AddPart(kind, host);
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", KindHelp(kind));
					ImGui::PopID();
				}
			};
			if (on) { const uint32_t id = on->Id; UI::ContextMenu::Section(("On " + on->Name).c_str()); kinds(id); }
			UI::ContextMenu::Section("On the ground");
			kinds(0);
			UI::ContextMenu::End();
		}
		ImGui::Spacing();
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 1));
		std::vector<uint32_t> ground;
		for (const Part& one : recipe.Parts) if (one.On == 0) ground.push_back(one.Id);
		for (uint32_t id : ground) DrawPart(id, 0);
		ImGui::PopStyleVar();
		// The rest of the list: nothing chosen, or a part that goes back to the ground
		const ImVec2 rest = ImGui::GetContentRegionAvail();
		if (ImGui::InvisibleButton("##ground", ImVec2(std::max(rest.x, 1.0f), std::max(rest.y, 24.0f)))) m_Selected = 0;
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("NATURE_PART")) if (recipe.Move(*static_cast<const uint32_t*>(payload->Data), 0)) Changed();
			ImGui::EndDragDropTarget();
		}
	}

	// ------------------------------------------------------------------ view

	void NaturePanel::DrawView() {
		const float footer = ImGui::GetTextLineHeightWithSpacing() + 8.0f;
		const ImVec2 size(ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y - footer);
		if (m_ShowOthers) DrawOthers(size);
		else {
			m_Preview.Draw(glm::mat4(1.0f), size, true);
			if (m_Preview.WasClicked()) if (const uint32_t part = PartAt(ImGui::GetIO().MousePos)) m_Selected = part;
		}
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8.0f);
		if (!m_Grown) { ImGui::TextDisabled("Growing..."); return; }
		if (!m_Grown->Warning.empty()) ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.25f, 1.0f), "%s", m_Grown->Warning.c_str());
		else if (m_ShowOthers) ImGui::TextDisabled("Click the one you like: the next ones come from it. Undo brings the old one back");
		else ImGui::TextDisabled("%s triangles%s | %.2f x %.2f x %.2f m | Click: choose a part. Drag: turn. Shift+drag: move. Wheel: zoom", Count(m_Grown->Triangles).c_str(), m_ShownWhole ? "" : " (draft)",
			m_Grown->Max.x - m_Grown->Min.x, m_Grown->Max.y - m_Grown->Min.y, m_Grown->Max.z - m_Grown->Min.z);
	}

	uint32_t NaturePanel::PartAt(const ImVec2& mouse) const {
		if (!m_Grown || !m_Grown->Shown) return 0;
		glm::vec3 from, along;
		if (!m_Preview.RayAt(mouse, from, along)) return 0;
		float nearest = FLT_MAX;
		uint32_t part = 0;
		const auto& meshes = m_Grown->Shown->GetMeshes();
		for (size_t m = 0; m < meshes.size(); m++) {
			const auto& vertices = meshes[m]->GetVertices();
			const auto& indices = meshes[m]->GetIndices();
			for (size_t i = 0; i + 2 < indices.size(); i += 3) {
				const glm::vec3 a = vertices[indices[i]].Position, e1 = vertices[indices[i + 1]].Position - a, e2 = vertices[indices[i + 2]].Position - a;
				const glm::vec3 p = glm::cross(along, e2);
				const float det = glm::dot(e1, p);
				if (std::abs(det) < 1e-14f) continue;
				const glm::vec3 t = from - a;
				const float u = glm::dot(t, p) / det;
				if (u < 0.0f || u > 1.0f) continue;
				const glm::vec3 q = glm::cross(t, e1);
				const float v = glm::dot(along, q) / det, d = glm::dot(e2, q) / det;
				if (v < 0.0f || u + v > 1.0f || d <= 0.0f || d >= nearest) continue;
				nearest = d;
				part = m_Grown->Parts[m].first;
			}
		}
		return part;
	}

	bool NaturePanel::DrawHandles() {
		// Two balls on one piece of the chosen part: how long, and how wide
		Part* part = m_Asset ? m_Asset->Of.Find(m_Selected) : nullptr;
		const auto grip = m_Grown ? std::find_if(m_Grown->Grips.begin(), m_Grown->Grips.end(), [&](const Grip& g) { return g.Part == m_Selected; }) : std::vector<Grip>::iterator{};
		if (!part || !m_Grown || grip == m_Grown->Grips.end()) { m_Handle.Active = false; m_Preview.Hold(false); return false; }
		const P wide = part->Is == Kind::Stem || part->Is == Kind::Crystal ? P::Radius : P::Width;
		const glm::vec3 ends[2] = { grip->Base + grip->Along * grip->Length, grip->Base + grip->Along * (part->Is == Kind::Stem ? 0.0f : grip->Length * 0.5f) + grip->Side * grip->Width };
		const glm::vec3 roots[2] = { grip->Base, ends[1] - grip->Side * grip->Width };
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		bool over = false;
		for (int i = 0; i < 2; i++) {
			ImVec2 root, end;
			if (!m_Preview.ToScreen(roots[i], root) || !m_Preview.ToScreen(ends[i], end)) continue;
			// (a radius of a few pixels gets a longer arm to pull from)
			ImVec2 way(end.x - root.x, end.y - root.y);
			const float length = std::max(std::sqrt(way.x * way.x + way.y * way.y), 0.001f), arm = std::max(length, 26.0f);
			if (length < 0.5f) way = ImVec2(1, 0); else way = ImVec2(way.x / length, way.y / length);
			end = ImVec2(root.x + way.x * arm, root.y + way.y * arm);
			const float away = std::hypot(mouse.x - end.x, mouse.y - end.y);
			const bool mine = m_Handle.Active && m_Handle.Which == i, close = !m_Handle.Active && away < 11.0f && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
			const P id = i == 0 ? P::Length : wide;
			if (close && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_Handle = { true, i, (mouse.x - root.x) * way.x + (mouse.y - root.y) * way.y, part->Get(id) };
			else if (mine && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				const ImVec2 moved = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f);
				const float pulled = moved.x * way.x + moved.y * way.y;
				const float value = glm::clamp(m_Handle.Value * std::max(0.02f, 1.0f + pulled / std::max(m_Handle.From, 12.0f)), Info(id).Min, Info(id).Max);
				if (value != part->Get(id)) { part->Set(id, value); Changed(); }
			}
			const ImU32 color = i == 0 ? IM_COL32(120, 220, 110, 255) : IM_COL32(245, 170, 70, 255);
			m_Preview.After([=](ImDrawList* over2) {
				over2->AddLine(root, end, IM_COL32(0, 0, 0, 120), 4.0f);
				over2->AddLine(root, end, color, 2.0f);
				over2->AddCircleFilled(end, mine || close ? 8.0f : 6.0f, color);
				over2->AddCircle(end, mine || close ? 8.0f : 6.0f, IM_COL32(0, 0, 0, 200), 0, 1.5f);
			});
			if (close || mine) {
				ImGui::SetTooltip("%s: %.3f", Info(id).Label, part->Get(id));
				over = true;
			}
		}
		if (m_Handle.Active && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Handle.Active = false;
		m_Preview.Hold(m_Handle.Active);
		return over || m_Handle.Active;
	}

	// ------------------------------------------------------------------ others of its kind

	void NaturePanel::MakeOthers() {
		for (Other& o : m_Others) if (o.Job) o.Job->Stop();
		m_Others.assign(kOthers, {});
		m_OthersOf = m_Asset->Of;
		// (small pictures: they need no more)
		const float triangles = m_Grown ? static_cast<float>(m_Grown->Triangles) : 200'000.0f;
		for (int i = 0; i < kOthers; i++) {
			m_Others[i].Of = Vary(m_Asset->Of, m_HowMuch, m_OthersSeed * 131u + i);
			Recipe light = m_Others[i].Of;
			light.Detail *= glm::clamp(90'000.0f / std::max(triangles, 1.0f), 0.15f, 1.0f);
			m_Others[i].Job = Growing::Start(std::move(light));
		}
	}

	void NaturePanel::DrawOthers(const ImVec2& size) {
		if (!m_OthersOf || *m_OthersOf != m_Asset->Of) MakeOthers();
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos(ImVec2(origin.x + 8.0f, origin.y + 8.0f));
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("How different");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(180.0f);
		UI::SliderFloat("##much", &m_HowMuch, 0.02f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) m_OthersOf.reset();
		ImGui::SameLine();
		if (ImGui::Button("Others")) { m_OthersSeed++; m_OthersOf.reset(); }
		ImGui::SameLine();
		if (ImGui::Button("Back")) m_ShowOthers = false;

		const float top = ImGui::GetFrameHeight() + 16.0f, gap = 6.0f;
		int columns = 1;
		float side = 48.0f;
		for (int c = 1; c <= kOthers; c++) {
			const int rows = (kOthers + c - 1) / c;
			if (const float s = std::min((size.x - gap * (c + 1)) / c, (size.y - top - gap * (rows + 1)) / rows); s > side) { side = s; columns = c; }
		}
		bool painted = false;
		for (int i = 0; i < static_cast<int>(m_Others.size()); i++) {
			Other& other = m_Others[i];
			if (other.Job && other.Job->IsDone() && !painted) {
				painted = true;   // (one each frame)
				if (!m_Painter) { m_Painter = CreateScope<MaterialPreviewRenderer>(); m_Painter->SetAutoRotate(false); m_Painter->SetResolution(384, 384); m_Painter->SetBackgroundColor(glm::vec4(0.13f, 0.13f, 0.14f, 1.0f)); }
				if (const Ref<Grown> grown = Finish(other.Job->Of(), std::move(other.Job->Result())); grown->Shown) {
					m_Painter->SetPreviewModel(grown->Shown);
					m_Painter->SetSubmeshMaterials(grown->Materials);
					m_Painter->FrameBounds(grown->Min, grown->Max);
					other.Picture = m_Painter->RenderToTexture(grown->Materials.front());
				}
				other.Job = nullptr;
			}
			const ImVec2 at(origin.x + gap + (i % columns) * (side + gap), origin.y + top + gap + (i / columns) * (side + gap)), end(at.x + side, at.y + side);
			ImGui::SetCursorScreenPos(at);
			ImGui::PushID(i);
			const bool pressed = ImGui::InvisibleButton("##other", ImVec2(side, side));
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(at, end, UI::Colors::BgDark().ToImU32(), 5.0f);
			if (other.Picture) dl->AddImageRounded((ImTextureID)(intptr_t)other.Picture->GetRendererID(), at, end, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 5.0f);
			else dl->AddText(ImVec2(at.x + 10.0f, at.y + 10.0f), IM_COL32(150, 150, 154, 255), "Growing...");
			if (ImGui::IsItemHovered()) dl->AddRect(at, end, UI::Colors::Primary().ToImU32(), 5.0f, 0, 2.5f);
			ImGui::PopID();
			if (pressed) {
				m_Asset->Of = Recipe(other.Of);
				m_OthersSeed++;
				Changed();
				break;
			}
		}
		ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + size.y));
		ImGui::Dummy(ImVec2(0, 0));
	}

	// ------------------------------------------------------------------ values

	void NaturePanel::DrawRecipe() {
		UI::TextWrapped("Choose a part at the left, or click on it in the picture.", UI::TextVariant::Muted);
		ImGui::Spacing();
		UI::TextWrapped("A tree is a stem on the ground, stems on it, and leaves on those. A rock may have crystals on its surface, a trunk mushrooms on its bark. Any part may grow on any other.", UI::TextVariant::Muted);
	}

	void NaturePanel::DrawValue(Part& part, const ParamInfo& info) {
		const char* help = *info.Help ? info.Help : nullptr;
		if (!info.Options.empty()) {
			int now = part.Int(info.Id);
			if (UI::PropertyDropdown(info.Label, now, info.Options.data(), static_cast<int>(info.Options.size()), help)) { part.Set(info.Id, static_cast<float>(now)); Changed(); }
			return;
		}
		ImGui::PushID(info.Key);
		UI::BeginPropertyRow(info.Label, help);
		ImGui::SetNextItemWidth(-FLT_MIN);
		float value = part.Get(info.Id);
		const bool onStem = part.On && m_Asset->Of.Find(part.On) && m_Asset->Of.Find(part.On)->Is == Kind::Stem;
		// (long ranges: as fine near 0 as far from it)
		const bool wide = info.Min >= 0.0f && info.Max >= 20.0f && std::string_view(info.Format).find('\xC2') == std::string_view::npos;
		const char* format = part.Is == Kind::Stem && onStem && (info.Id == P::Length || info.Id == P::Radius) ? "x %.3f" : info.Id == P::Length ? "%.3f m" : info.Id == P::Radius ? "%.4f m" : info.Format;
		const float most = part.Is == Kind::Leaf && info.Id == P::Width ? 3.0f : info.Max;
		if (UI::SliderFloat("##v", &value, info.Min, most, format, wide ? ImGuiSliderFlags_Logarithmic : 0)) {
			part.Set(info.Id, info.Whole ? std::round(value) : value);
			Changed();
		}
		if (UI::ContextMenu::BeginForLastItem("##reset")) {
			if (UI::ContextMenu::Item("Usual Value", Icon::Undo)) { part.Set(info.Id, MakePart(part.Is).Get(info.Id)); Changed(); }
			UI::ContextMenu::End();
		}
		UI::EndPropertyRow();
		ImGui::PopID();
	}

	void NaturePanel::DrawLook(Part& part) {
		const auto color = [&](const char* label, int which, const char* help) {
			UI::Color3 c(part.Colors[which]);
			if (UI::PropertyColor(label, c, help)) { part.Colors[which] = c; Changed(); }
		};
		if (part.Material.empty() && part.Is != Kind::Crystal && m_Photos.Row("Photo", part.Scan, part.Is != Kind::Leaf, "A real leaf, bark or stone, with its outline and its relief. None: the engine draws it")) {
			// (a leaf has the shape of the one it was cut from)
			if (const auto scan = Nature::FindScan(part.Scan); scan && !scan->Skin) part.Set(P::Width, scan->Wide).Set(P::Stalk, 0.0f);
			Changed();
		}
		if (part.Material.empty()) {
			const Pattern pattern = part.As<Pattern>(P::Pattern);
			const bool plant = pattern == Pattern::Leaf || pattern == Pattern::Petal || pattern == Pattern::Needles || pattern == Pattern::Flesh || pattern == Pattern::Crystal;
			color("Color", 0, "Its main colour");
			if (plant) color(pattern == Pattern::Petal ? "Heart" : pattern == Pattern::Flesh ? "Spots" : pattern == Pattern::Crystal ? "Milky" : "Other Tone", 1, "Leaves go from one to the other; the base of a petal, the spots of a mushroom, the root of a crystal");
			else if (part.Get(P::Growth) > 0.0f) color("Moss Or Snow", 1, "What grows on it");
			if (part.Is == Kind::Stem || part.Is == Kind::Rock || part.Is == Kind::Plate || (part.Is == Kind::Body && part.As<BodyForm>(P::Form) == BodyForm::Cap) || pattern == Pattern::Ore)
				color(part.Is == Kind::Rock ? "Hollows" : part.Is == Kind::Body ? "Gills" : "Inside", 2, "Where it was cut, its hollows, what is under it");
			if (part.Get(P::Glow) > 0.0f || (part.Is == Kind::Rock && part.Get(P::Veins) > 0.0f)) color(part.Is == Kind::Rock ? "Veins And Light" : "Light", 3, "Of what glows, and of the veins of a rock");
			for (const ParamInfo& info : Params()) if (std::string_view(info.Group) == "Look" && info.For(part.Is) && Matters(m_Asset->Of, part, info.Id)) DrawValue(part, info);
		}
		if (UI::PropertyAssetPath("Material", part.Material, { ".lumat" })) Changed();
		if (part.Material.empty()) {
			if (UI::ButtonBlock("Edit As Nodes", UI::ButtonVariant::Default)) EditMaterial(part);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Saves this look as a material of the project, to change it with nodes");
		}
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

	void NaturePanel::DrawValues(Part& part) {
		Recipe& recipe = m_Asset->Of;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		DrawKind(ImGui::GetWindowDrawList(), part.Is, at, 20.0f, ColorOf(part.Is));
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 28.0f);
		ImGui::TextUnformatted(part.Name.c_str());
		ImGui::SameLine();
		ImGui::TextDisabled("%s", KindName(part.Is));
		ImGui::Spacing();
		{
			UI::BeginPropertyRow("Grows On", "What it grows on. It can also be dragged in the list");
			ImGui::SetNextItemWidth(-FLT_MIN);
			const Part* host = recipe.Find(part.On);
			uint32_t to = part.On;
			if (ImGui::BeginCombo("##on", host ? host->Name.c_str() : "The ground")) {
				if (ImGui::Selectable("The ground", part.On == 0)) to = 0;
				for (const Part& one : recipe.Parts) {
					if (one.Id == part.Id) continue;
					ImGui::PushID(static_cast<int>(one.Id));
					if (ImGui::Selectable(one.Name.c_str(), part.On == one.Id)) to = one.Id;
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			UI::EndPropertyRow();
			if (to != part.On) { if (recipe.Move(part.Id, to)) Changed(); return; }   // (the list was put in order: `part` is not where it was)
		}
		struct Group { const char* Name; bool Open; };
		constexpr Group groups[] = { { "Place", true }, { "Shape", true }, { "Relief", false }, { "Veins", false }, { "Look", true }, { "Detail", false } };
		for (const Group& group : groups) {
			const auto params = Params();
			if (std::none_of(params.begin(), params.end(), [&](const ParamInfo& i) { return std::string_view(i.Group) == group.Name && i.For(part.Is) && Matters(recipe, part, i.Id); })) continue;
			if (!ImGui::CollapsingHeader(group.Name, group.Open ? ImGuiTreeNodeFlags_DefaultOpen : 0)) continue;
			ImGui::PushID(group.Name);
			if (std::string_view(group.Name) == "Look") DrawLook(part);
			else for (const ParamInfo& info : params) if (std::string_view(info.Group) == group.Name && info.For(part.Is) && Matters(recipe, part, info.Id)) DrawValue(part, info);
			if (std::string_view(group.Name) == "Place" && part.On) {
				ImGui::TextDisabled("Sizes, from the base to the tip of what it grows on");
				if (CurveField("sizes", part.Sizes)) Changed();
			}
			if (std::string_view(group.Name) == "Shape" && (part.Is == Kind::Stem || (part.Is == Kind::Body && part.As<BodyForm>(P::Form) == BodyForm::Drawn))) {
				ImGui::TextDisabled("Thickness, from its base to its tip");
				if (CurveField("profile", part.Profile)) Changed();
			}
			ImGui::PopID();
			ImGui::Spacing();
		}
	}

}
