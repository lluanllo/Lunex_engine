#include "stpch.h"
#include "NaturePanel.h"

#include "NatureCommon.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Nature/Looks.h"
#include "Nature/Presets.h"
#include "Nature/Scan.h"
#include "Project/Project.h"
#include "Renderer/MaterialPreviewRenderer.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Input/Shortcuts.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <random>

namespace Lunex {

	using namespace Nature;
	using UI::Icon;

	namespace {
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

		// An icon with its name after it
		bool ToolButton(const char* id, Icon icon, const char* label, const char* tooltip, bool enabled = true, bool accent = false) {
			const float height = ImGui::GetFrameHeight(), glyph = height * 0.62f;
			const float width = glyph + ImGui::CalcTextSize(label).x + 20.0f;
			const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + width, at.y + height);
			ImGui::BeginDisabled(!enabled);
			const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, height));
			const bool hovered = ImGui::IsItemHovered();
			ImDrawList* dl = ImGui::GetWindowDrawList();
			if (accent) dl->AddRectFilled(at, end, (hovered ? UI::Colors::PrimaryHover() : UI::Colors::Primary()).ToImU32(), 4.0f);
			else if (hovered) dl->AddRectFilled(at, end, UI::Colors::BgHover().ToImU32(), 4.0f);
			const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
			UI::DrawIcon(dl, icon, ImVec2(at.x + 7.0f, at.y + (height - glyph) * 0.5f), glyph, color);
			dl->AddText(ImVec2(at.x + glyph + 13.0f, at.y + (height - ImGui::GetTextLineHeight()) * 0.5f), color, label);
			ImGui::EndDisabled();
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tooltip);
			ImGui::SameLine(0, 4);
			return pressed && enabled;
		}
	}

	// ------------------------------------------------------------------ files

	NaturePanel::NaturePanel() {
		s_Instance = this;
		m_Preview.Grab = [this] { return DrawHandles(); };
		m_Preview.ShowButtons(false);
		m_Preview.SetOutdoors({ m_View.Sky });   // (it opens looking at the horizon)
		m_Photos.OnNew = [this](bool skins) { m_MadeFor = m_Selected; m_Maker.Open(skins); };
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
			m_History = { asset->Of };
			m_At = 0;
			m_Replace = nullptr;
			m_Shown.reset(); m_Asked.reset(); m_OthersOf.reset();
			m_Grown = nullptr;
			m_ShowOthers = m_Placed = false;
			m_Sprout = true;
			m_WholeTime = 0.0f;
			if (m_Job) { m_Job->Stop(); m_Job = nullptr; }
			m_Preview.Clear();
		}
		if (m_AskPreset) { m_ShowLibrary = true; m_AskPreset = false; }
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

	// ------------------------------------------------------------------ undo

	void NaturePanel::Record() {
		if (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
		if (!m_History.empty() && m_History[m_At] == m_Asset->Of) return;
		if (!m_History.empty()) m_History.resize(m_At + 1);
		m_History.push_back(m_Asset->Of);
		if (m_History.size() > kSteps + 1) m_History.erase(m_History.begin());
		m_At = m_History.size() - 1;
	}

	void NaturePanel::Step(int way) {
		if (way < 0 ? m_At == 0 : m_At + 1 >= m_History.size()) return;
		m_At += way;
		m_Asset->Of = m_History[m_At];
		m_RenamedPart = 0;
		if (!m_Asset->Of.Find(m_Selected) && !m_Asset->Of.Parts.empty()) m_Selected = m_Asset->Of.Parts.front().Id;
		Changed();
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
				if (m_Sprout) { m_SproutAt = ImGui::GetTime(); m_Sprout = false; }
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
				if (part->Is != Kind::Model && part->Material.empty() && material && material->GetPath().empty()) SetLook(*material, *part, m_Grown->Parts[i].second);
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
		const std::string title = "Nature - " + m_Asset->Path.stem().string() + (m_Dirty ? " *" : "") + "###NaturePanel";
		bool open = true;
		const bool visible = UI::BeginGraphWindow(title.c_str(), open, m_Focus);
		if (visible) {
			Shortcuts::ActivateIfFocused(ShortcutScope::NatureEditor);
			if (Shortcuts::Pressed("Nature.Save")) Save();
			if (!ImGui::IsAnyItemActive()) {
				if (Shortcuts::Pressed("Nature.Undo", true)) Step(-1);
				else if (Shortcuts::Pressed("Nature.Redo", true)) Step(1);
			}
			Grow();
			DrawToolbar();
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
			const float height = ImGui::GetContentRegionAvail().y;
			ImGui::BeginChild("##left", ImVec2(260.0f, height), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_ResizeX);
			DrawLeft();
			ImGui::EndChild();
			ImGui::SameLine(0, 2);
			const float right = std::clamp(ImGui::GetContentRegionAvail().x * 0.34f, 280.0f, 420.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
			ImGui::BeginChild("##view", ImVec2(std::max(ImGui::GetContentRegionAvail().x - right - 2.0f, 80.0f), height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			DrawView(ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y - StripHeight()));
			DrawOthers();
			ImGui::EndChild();
			ImGui::PopStyleVar();
			ImGui::SameLine(0, 2);
			ImGui::BeginChild("##values", ImVec2(0, height), ImGuiChildFlags_AlwaysUseWindowPadding);
			if (Part* part = m_Asset->Of.Find(m_Selected)) DrawValues(*part);
			else DrawRecipe();
			ImGui::EndChild();
			ImGui::PopStyleVar();
			AskReplace();
		}
		ImGui::End();

		std::string made;
		if (m_Maker.Draw(made)) if (Part* part = m_Asset->Of.Find(m_MadeFor)) {
			part->Scan = made;
			// (a leaf has the shape of the one it was cut from)
			if (const auto scan = OpenScan(made, Project::ResolveAssetPath(made)); scan && !scan->Skin) part->Set(P::Width, scan->Wide).Set(P::Stalk, 0.0f);
			Changed();
		}
		Record();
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
		if (ToolButton("Save##nature", Icon::Save, "Save", "Save (Ctrl+S)")) Save();
		if (ToolButton("Undo##nature", Icon::Undo, "Undo", "Take back the last change (Ctrl+Z)", m_At > 0)) Step(-1);
		if (ToolButton("Redo##nature", Icon::Redo, "Redo", "Do it again (Ctrl+Y)", m_At + 1 < m_History.size())) Step(1);
		ImGui::SameLine(0, 14);
		if (ToolButton("New Shape##nature", Icon::Refresh, "New Shape", "Another one of its kind")) { recipe.Seed = std::random_device{}() % 1'000'000; m_Sprout = true; Changed(); }
		int seed = static_cast<int>(recipe.Seed);
		ImGui::SetNextItemWidth(74.0f);
		if (ImGui::DragInt("##seed", &seed, 0.2f, 0, 1'000'000)) { recipe.Seed = static_cast<uint32_t>(std::max(seed, 0)); Changed(); }
		if (ImGui::IsItemDeactivatedAfterEdit()) m_Sprout = true;
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Seed: another number, another one of its kind");
		const auto field = [](const char* label) { ImGui::SameLine(0, 14); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", label); ImGui::SameLine(0, 4); ImGui::SetNextItemWidth(90.0f); };
		field("Size");
		if (UI::SliderFloat("##size", &recipe.Size, 0.01f, 20.0f, "x %.2f", ImGuiSliderFlags_Logarithmic)) Changed();
		field("Detail");
		if (UI::SliderFloat("##detail", &recipe.Detail, 0.05f, 4.0f, "x %.2f", ImGuiSliderFlags_Logarithmic)) Changed();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Triangles of all of it");

		const float width = ImGui::CalcTextSize("Place In Scene").x + ImGui::GetFrameHeight() * 0.62f + 20.0f;
		ImGui::SameLine();
		ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - width - 8.0f));
		if (ToolButton("Place In Scene##nature", Icon::Plus, "Place In Scene", "Puts it in the scene. It can also be dragged from the Content Browser, or painted with the Scatter brush", true, true)) {
			Save();
			if (OnPlace) OnPlace(m_Asset->Path);
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	// ------------------------------------------------------------------ left column

	void NaturePanel::DrawLeft() {
		m_Hovered = 0;
		if (!ImGui::BeginTabBar("##leftTabs")) return;
		if (ImGui::BeginTabItem("Plant")) {
			DrawParts();
			ImGui::EndTabItem();
		}
		const bool wanted = m_ShowLibrary;
		m_ShowLibrary = false;
		if (ImGui::BeginTabItem("Library", nullptr, wanted ? ImGuiTabItemFlags_SetSelected : 0)) {
			m_Library.Draw(
				[this](const Preset& preset) { if (m_Dirty) m_Replace = &preset; else LoadPreset(preset); },
				[this](const Preset& preset) { AddPreset(preset); });
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}

	void NaturePanel::LoadPreset(const Preset& preset) {
		m_Asset->Of = preset.Make();
		m_Selected = m_Asset->Of.Parts.empty() ? 0 : m_Asset->Of.Parts.front().Id;
		m_OthersOf.reset();
		m_Placed = false;
		m_Sprout = true;
		Changed();
	}

	void NaturePanel::AddPreset(const Preset& preset) {
		std::vector<std::pair<uint32_t, uint32_t>> renamed;
		for (const Part& from : preset.Make().Parts) {   // (each one after what it grows on)
			uint32_t on = 0;
			for (const auto& [was, is] : renamed) if (was == from.On) on = is;
			Part& part = m_Asset->Of.Add(from.Is, from.Name, on);
			const uint32_t id = part.Id;
			part = from;
			part.Id = id;
			part.On = on;
			renamed.push_back({ from.Id, id });
		}
		if (!renamed.empty()) m_Selected = renamed.front().second;
		Changed();
	}

	void NaturePanel::AskReplace() {
		if (!m_Replace) return;
		constexpr const char* kTitle = "Replace The Plant?##nature";
		if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
		if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
		ImGui::Text("It has changes that are not saved. Put \"%s\" in its place?", m_Replace->Name);
		ImGui::TextDisabled("Undo brings it back while it is open.");
		ImGui::Spacing();
		if (NatureUI::Chip("Replace##nature", true, 120.0f)) { LoadPreset(*m_Replace); m_Replace = nullptr; ImGui::CloseCurrentPopup(); }
		ImGui::SameLine();
		if (ImGui::Button("Cancel##nature", ImVec2(120.0f, 0))) { m_Replace = nullptr; ImGui::CloseCurrentPopup(); }
		ImGui::EndPopup();
	}

}
