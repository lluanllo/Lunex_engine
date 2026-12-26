#include "stpch.h"
#include "SceneHierarchyPanel.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"

#include "Editor/Selection/EntitySelection.h"
#include "Editor/Entities/EntityOperations.h"
#include "Editor/Entities/EntityCreateMenu.h"
#include "Editor/Entities/EntityIcons.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PickerMenu.h"

#include "Asset/PrefabLinks.h"
#include "Scene/Components.h"

#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"
#include "../UI/Icons/Icons.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <string>
#include "UI/Input/Shortcuts.h"
#include "UI/Input/ShortcutScopes.h"

namespace Lunex {

	namespace {
		constexpr const char* kEntityPayload = "ENTITY_NODE";

		// Play or Simulate: hides that are only for editing do not count
		bool Running(const Scene& scene) { return scene.GetContext().Mode != SceneMode::Edit; }

		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}
	}

	void SceneHierarchyPanel::SetContext(const Ref<Scene>& context) {
		m_Context = context;
		m_IsRenaming = false;
		m_DrawOrder.clear();
		m_LastActive = {};
	}

	// ============================================================================
	// PANEL
	// ============================================================================

	void SceneHierarchyPanel::OnImGuiRender() {
		using namespace UI;

		ScopedColor colors({
			{ ImGuiCol_WindowBg, m_Style.WindowBg },
			{ ImGuiCol_ChildBg, m_Style.ChildBg },
			{ ImGuiCol_Border, m_Style.Border },
			{ ImGuiCol_Header, m_Style.ItemSelected },
			{ ImGuiCol_HeaderHovered, Color(m_Style.ItemSelected.r, m_Style.ItemSelected.g, m_Style.ItemSelected.b, 0.50f) },
			{ ImGuiCol_HeaderActive, Color(m_Style.ItemSelected.r, m_Style.ItemSelected.g, m_Style.ItemSelected.b, 0.65f) },
			{ ImGuiCol_Text, m_Style.TextPrimary }
		});
		ScopedStyle indentStyle(ImGuiStyleVar_IndentSpacing, m_Style.IndentSpacing);
		ScopedStyle spacingStyles({
			{ ImGuiStyleVar_ItemSpacing, ImVec2(4, 1) },
			{ ImGuiStyleVar_FramePadding, ImVec2(6, 3) }
		});

		if (!BeginPanel("Scene Hierarchy")) {
			EndPanel();
			return;
		}
		m_Selection.Validate();
		RenderToolbar();
		RenderSearchBar();
		Separator();
		AddSpacing(SpacingValues::XS);
		RenderEntityList();
		RenderContextMenu();
		EndPanel();
	}

	void SceneHierarchyPanel::RenderToolbar() {
		using namespace UI;
		if (!m_Context) return;

		ScopedStyle padding(ImGuiStyleVar_FramePadding, ImVec2(8, 4));
		ScopedColor buttonColors({
			{ ImGuiCol_Button, Color(0.167f, 0.167f, 0.167f, 1.0f) },
			{ ImGuiCol_ButtonHovered, Color(0.227f, 0.227f, 0.227f, 1.0f) },
			{ ImGuiCol_ButtonActive, Color(0.851f, 0.510f, 0.169f, 0.6f) }
		});
		if (Button("+ Create")) OpenPopup("CreateEntityPopup");

		// What was put out of the way, so that it is not forgotten
		const int hidden = Running(*m_Context) ? 0 : m_Operations.CountHiddenWhileEditing();
		if (hidden > 0) {
			SameLine();
			if (Button((std::to_string(hidden) + " hidden###HiddenCount").c_str())) m_Operations.ShowAll();
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hidden while editing (the game draws them). Click to show all");
		}

		SameLine();
		ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 80);
		ScopedColor textColor(ImGuiCol_Text, m_Style.TextMuted);
		if (!m_Selection.IsEmpty()) Text("%d/%d", static_cast<int>(m_Selection.Count()), m_TotalEntities);
		else Text("%d", m_TotalEntities);
	}

	void SceneHierarchyPanel::RenderSearchBar() {
		using namespace UI;
		ScopedColor frameColors({
			{ ImGuiCol_FrameBg, Color(0.117f, 0.117f, 0.117f, 1.0f).ToImVec4() },
			{ ImGuiCol_FrameBgHovered, Color(0.157f, 0.157f, 0.157f, 1.0f).ToImVec4() },
			{ ImGuiCol_FrameBgActive, Color(0.851f, 0.510f, 0.169f, 0.3f).ToImVec4() }
		});
		ImGui::SetNextItemWidth(-1);
		InputText("##HierarchySearch", m_SearchFilter, sizeof(m_SearchFilter), "Search entities...");
	}

	std::vector<Entity> SceneHierarchyPanel::GetRootEntities() const {
		std::vector<Entity> roots;
		for (auto id : m_Context->GetAllEntitiesWith<TagComponent>()) {
			Entity e{ id, m_Context.get() };
			if (!e.HasComponent<RelationshipComponent>() || !e.GetComponent<RelationshipComponent>().HasParent()) roots.push_back(e);
		}
		return roots;
	}

	void SceneHierarchyPanel::RenderEntityList() {
		using namespace UI;
		if (!m_Context) return;

		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_EyeStroke = EyeStroke::None;
		m_RowIndex = 0;
		m_DrawOrderBuilding.clear();
		m_TotalEntities = static_cast<int>(m_Context->GetAllEntitiesWith<TagComponent>().size());

		const Entity active = m_Selection.GetActive();
		m_Reveal = {};
		if (active != m_LastActive) {
			m_LastActive = active;
			m_RevealPath.clear();
			if (active && m_Context->IsEntityValid(active)) {
				m_Reveal = active;
				for (Entity e = m_Context->GetParent(active); e; e = m_Context->GetParent(e)) m_RevealPath.push_back(e);
			}
		}

		if (BeginChild("##EntityList", Size(0, 0), false)) {
			// Searching: every entity that matches, wherever it is, in one flat list (its parent at the right)
			if (IsSearching()) for (Entity entity : FindMatches()) DrawEntityNode(entity, 0);
			else for (Entity entity : GetRootEntities()) DrawEntityNode(entity, 0);

			// Empty area: drop to unparent, prefabs to instantiate, click to deselect
			ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, std::max(ImGui::GetContentRegionAvail().y, 20.0f)));
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kEntityPayload)) {
					const Entity dropped = *static_cast<const Entity*>(payload->Data);
					if (m_Selection.Contains(dropped)) m_Operations.ParentSelectionTo({});
					else m_Operations.Parent({ dropped }, {});
				}
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (std::string(data->Extension) == ".luprefab") m_Operations.InstantiatePrefab(data->FilePath, glm::vec3(0.0f));
				}
				ImGui::EndDragDropTarget();
			}
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) m_Selection.Clear();
			HandleShortcuts();
		}
		ImGui::EndChild();
		m_DrawOrder = m_DrawOrderBuilding;
	}

	void SceneHierarchyPanel::RenderContextMenu() {
		if (!m_Context) return;
		// A right click where there is no entity: the same as "+ Create"
		if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !ImGui::IsAnyItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
			ImGui::OpenPopup("CreateEntityPopup");
		if (UI::PickerMenu::Begin("CreateEntityPopup")) {
			EntityCreateMenu::Draw(*m_Context, m_Selection, m_Operations);
			UI::PickerMenu::End();
		}
	}

	// ============================================================================
	// ROWS
	// ============================================================================

	UI::Color SceneHierarchyPanel::GetEntityTypeColor(Entity entity) const {
		if (entity.HasComponent<CameraComponent>()) return m_Style.TypeCamera;
		if (entity.HasComponent<LightComponent>()) return m_Style.TypeLight;
		if (entity.HasComponent<MeshComponent>()) return m_Style.TypeMesh;
		if (entity.HasComponent<SpriteRendererComponent>()) return m_Style.TypeSprite;
		return m_Style.TypeDefault;
	}

	std::vector<Entity> SceneHierarchyPanel::FindMatches() const {
		const std::string wanted = Lower(m_SearchFilter);
		std::vector<std::pair<std::string, Entity>> found;
		for (auto handle : m_Context->GetAllEntitiesWith<TagComponent>()) {
			Entity entity{ handle, m_Context.get() };
			std::string name = Lower(entity.GetName());
			if (name.find(wanted) != std::string::npos) found.emplace_back(std::move(name), entity);
		}
		// The names that start with it first, then by name
		std::stable_sort(found.begin(), found.end(), [&](const auto& a, const auto& b) {
			const bool startA = a.first.rfind(wanted, 0) == 0, startB = b.first.rfind(wanted, 0) == 0;
			return startA != startB ? startA : a.first < b.first;
		});
		std::vector<Entity> entities;
		for (const auto& match : found) entities.push_back(match.second);
		return entities;
	}

	void SceneHierarchyPanel::DrawEntityNode(Entity entity, int depth) {
		using namespace UI;
		m_DrawOrderBuilding.push_back(entity);

		const bool hasChildren = entity.HasComponent<RelationshipComponent>() && entity.GetComponent<RelationshipComponent>().HasChildren();
		bool hasSubmeshes = false;
		if (!hasChildren && entity.HasComponent<MeshComponent>()) {
			auto& mesh = entity.GetComponent<MeshComponent>();
			hasSubmeshes = mesh.MeshModel && mesh.MeshModel->GetMeshes().size() > 1;
		}
		const bool expandable = !IsSearching() && (hasChildren || hasSubmeshes);

		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 rowMin = ImGui::GetCursorScreenPos();
		const float rowHeight = m_Style.ItemHeight;
		const ImVec2 rowMax(rowMin.x + ImGui::GetContentRegionAvail().x, rowMin.y + rowHeight);

		const bool selected = m_Selection.Contains(entity);
		const bool active = entity == m_Selection.GetActive();
		const bool multi = m_Selection.Count() > 1;
		const bool renaming = m_IsRenaming && m_EntityBeingRenamed == entity;
		const bool rowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(rowMin, rowMax);
		const bool unseen = m_Context->IsHidden(entity);

		// Background: zebra, selection (active lighter when several), hover under the label
		const float bar = m_Style.TypeIndicatorWidth;
		if (selected) {
			const Color& fill = multi ? (active ? m_Style.ItemActive : m_Style.ItemSelectedMulti) : m_Style.ItemSelected;
			const Color& edge = multi ? (active ? m_Style.ItemActiveBorder : m_Style.ItemSelectedMultiBorder) : m_Style.ItemSelectedBorder;
			dl->AddRectFilled(rowMin, rowMax, fill.ToImU32());
			dl->AddRectFilled(rowMin, ImVec2(rowMin.x + bar, rowMax.y), edge.ToImU32());
		}
		else {
			dl->AddRectFilled(rowMin, rowMax, ((m_RowIndex % 2 == 0) ? m_Style.ItemEven : m_Style.ItemOdd).ToImU32());
			if (!renaming && rowHovered)
				dl->AddRectFilled(rowMin, rowMax, m_Style.ItemHover.ToImU32());
			dl->AddRectFilled(rowMin, ImVec2(rowMin.x + bar, rowMax.y), GetEntityTypeColor(entity).ToImU32());
		}
		m_RowIndex++;

		ScopedID entityScope(reinterpret_cast<void*>(static_cast<uint64_t>(static_cast<uint32_t>(entity))));
		const float indent = depth * m_Style.IndentSpacing + bar + 4.0f;
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);

		const Icon icon = EntityIcons::IconOf(entity);
		DrawIcon(dl, icon, ImVec2(rowMin.x + indent, rowMin.y + (rowHeight - m_Style.IconSize) * 0.5f), m_Style.IconSize, EntityIcons::ColorOf(icon));
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + m_Style.IconSize + 4.0f);

		// A linked copy of a prefab: its names in the prefab's colour, the icon on its root
		const bool linked = static_cast<bool>(PrefabLinks::RootOf(entity));   // (one moved out of its copy is not)
		if (linked && !entity.GetComponent<PrefabLinkComponent>().Prefab.empty()) {
			const float s = m_Style.IconSize - 2.0f;
			const float right = s + 6.0f;   // the eye
			DrawIcon(dl, Icon::AssetPrefab, ImVec2(rowMax.x - s - 6.0f - right, rowMin.y + (rowHeight - s) * 0.5f), s, EntityIcons::ColorOf(Icon::AssetPrefab));
		}
		if (IsSearching()) {
			if (Entity parent = m_Context->GetParent(entity)) {
				const float x = rowMin.x + indent + m_Style.IconSize + 24.0f + ImGui::CalcTextSize(entity.GetName().c_str()).x;
				dl->AddText(ImVec2(x, rowMin.y + (rowHeight - ImGui::GetTextLineHeight()) * 0.5f), m_Style.TextMuted.ToImU32(), parent.GetName().c_str());
			}
		}

		bool opened = false;
		if (renaming) {
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (rowHeight - ImGui::GetFrameHeight()) * 0.5f);
			ImGui::SetKeyboardFocusHere();
			ScopedColor frameColor(ImGuiCol_FrameBg, Color(0.851f, 0.510f, 0.169f, 0.2f).ToImVec4());
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - m_Style.IconSize - 12.0f);
			if (ImGui::InputText("##RenameEntity", m_RenameBuffer, sizeof(m_RenameBuffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
				entity.GetComponent<TagComponent>().Tag = m_RenameBuffer;
				m_IsRenaming = false;
			}
			if (!ImGui::IsItemActive() && !ImGui::IsItemFocused()) m_IsRenaming = false;
		}
		else {
			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding;
			if (!expandable) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
			if (selected) flags |= ImGuiTreeNodeFlags_Selected;
			ScopedColor treeColors({
				{ ImGuiCol_Header, Color(0, 0, 0, 0) },
				{ ImGuiCol_HeaderHovered, Color(0, 0, 0, 0) },
				{ ImGuiCol_HeaderActive, Color(0, 0, 0, 0) }
			});
			if (m_Reveal && std::find(m_RevealPath.begin(), m_RevealPath.end(), entity) != m_RevealPath.end()) ImGui::SetNextItemOpen(true);
			ImVec4 nameColor = linked ? ImGui::ColorConvertU32ToFloat4(EntityIcons::ColorOf(Icon::AssetPrefab)) : m_Style.TextPrimary.ToImVec4();
			if (unseen) {   // not drawn: dimmed
				if (linked) nameColor.w *= 0.5f;
				else nameColor = UI::Colors::TextMuted().ToImVec4();
			}
			ImGui::PushStyleColor(ImGuiCol_Text, nameColor);
			ImGui::SetNextItemAllowOverlap();   // the eye is over it and takes its own clicks
			opened = ImGui::TreeNodeEx(entity.GetName().c_str(), flags);
			ImGui::PopStyleColor();
			if (m_Reveal == entity && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.5f);
			HandleClick(entity);
			HandleDragDrop(entity);
		}
		RenderEntityContextMenu(entity);

		const float advance = rowHeight - ImGui::GetFrameHeight();
		if (advance > 0.0f) {
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + advance);
			Dummy(Size(0, 0));
		}

		if (!m_Context->IsEntityValid(entity)) {   // deleted from its own context menu
			if (opened && expandable) TreePop();
			return;
		}
		DrawEye(entity, rowMin, rowMax, rowHovered);
		if (!expandable) return;
		if (opened && hasChildren) {
			for (Entity child : m_Context->GetChildren(entity)) DrawEntityNode(child, depth + 1);
			TreePop();
		}
		else if (opened && hasSubmeshes) {
			DrawSubmeshes(entity, depth);
			TreePop();
		}
	}

	void SceneHierarchyPanel::DrawEye(Entity entity, const ImVec2& rowMin, const ImVec2& rowMax, bool rowHovered) {
		using UI::Color;
		namespace Colors = UI::Colors;
		const ImGuiIO& io = ImGui::GetIO();
		const bool running = Running(*m_Context);
		const bool has = entity.HasComponent<HiddenComponent>();
		const bool inGame = has && entity.GetComponent<HiddenComponent>().InGame;
		const bool own = has && (!running || inGame);   // hidden by itself, as things stand
		const float s = m_Style.IconSize - 2.0f;
		const ImVec2 hit(rowMax.x - s - 12.0f, rowMin.y);

		const ImVec2 cursor = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos(hit);
		ImGui::InvisibleButton("##Eye", ImVec2(rowMax.x - hit.x, rowMax.y - rowMin.y));
		const bool over = ImGui::IsItemHovered();
		const bool tooltip = ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip);
		const bool pressed = ImGui::IsItemActivated();
		ImGui::SetCursorScreenPos(cursor);

		if (pressed) {
			const bool selected = m_Selection.Contains(entity);
			const std::vector<Entity> all = selected ? std::vector<Entity>(m_Selection.GetAll().begin(), m_Selection.GetAll().end()) : std::vector<Entity>{ entity };
			if (io.KeyAlt) {
				if (!running) {
					if (m_Operations.IsIsolated(all)) m_Operations.ShowAll();
					else m_Operations.Isolate(all);
				}
			}
			else {
				m_EyeStroke = own ? EyeStroke::Show : EyeStroke::Hide;
				if (own) m_Operations.Show(all, inGame);
				else m_Operations.Hide(selected ? m_Selection.GetTopLevel() : all);
			}
		}
		else if (m_EyeStroke != EyeStroke::None && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
			// The way the mouse went since the last frame: a quick drag skips no row
			const float from = io.MousePos.y - io.MouseDelta.y, to = io.MousePos.y;
			if (io.MousePos.x >= hit.x && io.MousePos.x < rowMax.x && std::max(from, to) >= rowMin.y && std::min(from, to) < rowMax.y) {
				if (m_EyeStroke == EyeStroke::Show) m_Operations.Show({ entity }, false);
				else m_Operations.Hide({ entity });
			}
		}

		// Open: faint. Closed: while editing, also in the game (warning), or by a parent (faint)
		const bool unseen = m_Context->IsHidden(entity);
		const bool closed = has || unseen;
		Color color = over ? Colors::TextPrimary() : rowHovered && !closed ? Colors::TextMuted() : Colors::TextDisabled();
		if (inGame) color = Colors::Warning();
		else if (has && !over) color = Colors::TextSecondary();

		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 eye(rowMax.x - s - 6.0f, rowMin.y + (rowMax.y - rowMin.y - s) * 0.5f);
		UI::DrawIcon(dl, UI::Icon::Eye, eye, s, color.ToImU32());
		if (closed) dl->AddLine(ImVec2(eye.x, eye.y + s), ImVec2(eye.x + s, eye.y), color.ToImU32(), 1.5f);

		if (tooltip && m_EyeStroke == EyeStroke::None) {
			const char* state = inGame ? "Hidden, also in the game" : has ? "Hidden while editing (the game draws it)" : unseen ? "Hidden by its parent" : "Visible";
			const char* click = own ? "show it" : running ? "hide it" : "hide it while editing";
			ImGui::SetTooltip("%s\nClick: %s\nDrag over other eyes: the same for them\nAlt+click: isolate (again: show all)", state, click);
		}
	}

	void SceneHierarchyPanel::DrawSubmeshes(Entity entity, int depth) {
		using namespace UI;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		auto& meshComp = entity.GetComponent<MeshComponent>();
		const auto& meshes = meshComp.MeshModel->GetMeshes();
		const auto& materialData = meshComp.MeshModel->GetMaterialData();
		const auto& matIndices = meshComp.MeshModel->GetSubmeshMaterialIndices();
		constexpr float kHeight = 20.0f;
		for (size_t i = 0; i < meshes.size(); i++) {
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const float w = ImGui::GetContentRegionAvail().x;
			const Color bg = (i % 2 == 0) ? Color(0.075f, 0.095f, 0.120f, 1.0f) : Color(0.085f, 0.105f, 0.135f, 1.0f);
			dl->AddRectFilled(p, ImVec2(p.x + w, p.y + kHeight), bg.ToImU32());
			dl->AddRectFilled(p, ImVec2(p.x + 2.0f, p.y + kHeight), Color(0.30f, 0.60f, 0.35f, 0.6f).ToImU32());

			std::string label = "Submesh " + std::to_string(i);
			if (i < matIndices.size() && matIndices[i] < materialData.size() && !materialData[matIndices[i]].Name.empty())
				label += " [" + materialData[matIndices[i]].Name + "]";
			const std::string stats = std::to_string(meshes[i]->GetVertices().size()) + "v / " + std::to_string(meshes[i]->GetIndices().size() / 3) + "t";

			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (depth + 1) * m_Style.IndentSpacing + m_Style.TypeIndicatorWidth + 4.0f);
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (kHeight - ImGui::GetTextLineHeight()) * 0.5f);
			{ ScopedColor c(ImGuiCol_Text, m_Style.TextMuted); Text("%s", label.c_str()); }
			{
				ScopedColor c(ImGuiCol_Text, Color(0.45f, 0.50f, 0.55f, 1.0f));
				SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(stats.c_str()).x - 12.0f);
				Text("%s", stats.c_str());
			}
			const float remaining = kHeight - ImGui::GetTextLineHeightWithSpacing();
			if (remaining > 0.0f) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + remaining);
		}
	}

	void SceneHierarchyPanel::HandleClick(Entity entity) {
		if (!ImGui::IsItemClicked() || ImGui::IsItemToggledOpen()) return;
		const ImGuiIO& io = ImGui::GetIO();
		if (io.KeyCtrl) m_Selection.Toggle(entity);
		else if (io.KeyShift) {
			const Entity active = m_Selection.GetActive();
			if (active && active != entity) SelectRange(active, entity);
			else m_Selection.Add(entity);
		}
		// Clicking a member of a multi-selection keeps it (it may be the start of a drag)
		else if (m_Selection.Contains(entity) && m_Selection.Count() > 1) m_Selection.SetActive(entity);
		else m_Selection.Select(entity);
	}

	void SceneHierarchyPanel::HandleDragDrop(Entity entity) {
		// A selected entity drags the whole selection
		if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
			ImGui::SetDragDropPayload(kEntityPayload, &entity, sizeof(Entity));
			if (m_Selection.Contains(entity) && m_Selection.Count() > 1) UI::Text("%d entities", static_cast<int>(m_Selection.Count()));
			else UI::Text("%s", entity.GetName().c_str());
			ImGui::EndDragDropSource();
		}
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kEntityPayload)) {
				const Entity dropped = *static_cast<const Entity*>(payload->Data);
				std::vector<Entity> moving = m_Selection.Contains(dropped) ? m_Selection.GetTopLevel() : std::vector<Entity>{ dropped };
				// Dropping a single child on its own parent takes it out again
				if (moving.size() == 1 && m_Context->GetParent(moving[0]) == entity) m_Operations.Parent(moving, {});
				else m_Operations.Parent(moving, entity);
			}
			ImGui::EndDragDropTarget();
		}
	}

	void SceneHierarchyPanel::RenderEntityContextMenu(Entity entity) {
		using UI::Icon;
		namespace Menu = UI::ContextMenu;
		if (!Menu::BeginForLastItem()) return;
		// The menu works on the selection: right-clicking outside of it selects the entity
		if (!m_Selection.Contains(entity)) m_Selection.Select(entity);
		const Icon kind = EntityIcons::IconOf(entity);
		std::string subtitle = EntityIcons::KindOf(entity);
		if (Entity parent = m_Context->GetParent(entity)) subtitle += ", in " + parent.GetName();
		Menu::Header(kind, EntityIcons::ColorOf(kind), entity.GetName(), subtitle);

		Menu::Section("EDIT");
		if (Menu::Item("Rename", Icon::Pencil, "F2")) BeginRename(entity);
		if (Menu::Item("Duplicate", Icon::Duplicate, "Shift+D")) m_Operations.DuplicateSelection();
		if (Menu::Item("Instance", Icon::Link, "Alt+D")) m_Operations.InstanceSelection();
		if (Menu::Item("Create Prefab", Icon::AssetPrefab)) m_Operations.CreatePrefab(entity);

		Menu::Section("VISIBILITY");
		const std::vector<Entity> chosen(m_Selection.GetAll().begin(), m_Selection.GetAll().end());
		const bool running = Running(*m_Context);
		const bool inGame = entity.HasComponent<HiddenComponent>() && entity.GetComponent<HiddenComponent>().InGame;
		const bool hidden = entity.HasComponent<HiddenComponent>() && (!running || inGame);
		if (Menu::Item(hidden ? "Show" : "Hide", Icon::Eye, hidden ? nullptr : Shortcuts::Label("Editor.HideSelected").c_str())) {
			if (hidden) m_Operations.Show(chosen, inGame);
			else m_Operations.HideSelection();
		}
		if (Menu::CheckItem("Hidden In Game", Icon::Eye, inGame)) {
			// Off: it stays hidden, only while editing
			for (Entity e : inGame ? chosen : m_Selection.GetTopLevel())
				if (!inGame || (e.HasComponent<HiddenComponent>() && e.GetComponent<HiddenComponent>().InGame)) m_Context->SetHidden(e, true, !inGame);
		}
		if (!running) {
			if (Menu::Item("Isolate", Icon::Frame, Shortcuts::Label("Editor.IsolateSelected").c_str())) m_Operations.Isolate(chosen);
			if (Menu::Item("Show All", Icon::Eye, Shortcuts::Label("Editor.ShowAll").c_str())) m_Operations.ShowAll();
		}

		Menu::Section("ORGANIZE");
		if (Menu::Item("Create Child", Icon::Child)) m_Operations.CreateChild(entity);
		if (m_Context->GetParent(entity) && Menu::Item("Unparent", Icon::Close)) m_Operations.ParentSelectionTo({});
		if (Menu::Item("Select Children", Icon::Hierarchy)) m_Operations.SelectChildren();
		if (Menu::Item("Group Selection", Icon::EntityGroup, "Ctrl+G")) m_Operations.GroupSelection();
		if (entity.HasComponent<GroupComponent>() && Menu::Item("Ungroup", Icon::EntityGroup, "Alt+G")) m_Operations.Ungroup(entity);

		UI::Separator();
		if (Menu::DangerItem("Delete", Icon::Trash, "Del")) m_Operations.DeleteSelection();
		if (Menu::DangerItem("Delete Hierarchy", Icon::Trash)) m_Operations.DeleteSelectionWithChildren();
		Menu::End();
	}

	// ============================================================================
	// SELECTION HELPERS
	// ============================================================================

	void SceneHierarchyPanel::SelectRange(Entity from, Entity to) {
		auto a = std::find(m_DrawOrder.begin(), m_DrawOrder.end(), from);
		auto b = std::find(m_DrawOrder.begin(), m_DrawOrder.end(), to);
		if (a == m_DrawOrder.end() || b == m_DrawOrder.end()) { m_Selection.Add(to); return; }
		if (a > b) std::swap(a, b);
		for (auto it = a; it <= b; ++it)
			if (!m_Selection.Contains(*it)) m_Selection.Add(*it);
		m_Selection.SetActive(to);
	}

	void SceneHierarchyPanel::HandleShortcuts() {
		Shortcuts::ActivateIfFocused(ShortcutScope::Hierarchy);
		if (Shortcuts::Pressed("Hierarchy.Group")) m_Operations.GroupSelection();
		if (Shortcuts::Pressed("Hierarchy.Ungroup")) {
			Entity active = m_Selection.GetActive();
			if (active && active.HasComponent<GroupComponent>()) m_Operations.Ungroup(active);
		}
	}

	void SceneHierarchyPanel::BeginRename(Entity entity) {
		if (!entity) return;
		m_IsRenaming = true;
		m_EntityBeingRenamed = entity;
		strncpy_s(m_RenameBuffer, sizeof(m_RenameBuffer), entity.GetName().c_str(), _TRUNCATE);
	}

	void SceneHierarchyPanel::RenameSelectedEntity() {
		BeginRename(m_Selection.GetActive());
	}

}
