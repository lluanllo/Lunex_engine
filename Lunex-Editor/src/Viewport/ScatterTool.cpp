#include "stpch.h"
#include "ScatterTool.h"

#include "Editor/Entities/EntityOperations.h"
#include "Editor/Selection/EntitySelection.h"
#include "UI/Controls/UIText.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Icons/Icons.h"

#include "Assets/Mesh/MeshAsset.h"
#include "Renderer/Texture.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>

namespace Lunex {

	namespace {
		constexpr int kCursorSegments = 48;
		constexpr int kMaxTries = 90;          // of one dab
		constexpr int kMaxDabsPerFrame = 4;
		constexpr float kChip = 56.0f;
		constexpr float kPadding = 6.0f;
		constexpr const char* kFile = "EditorScatter.txt";

		void Tip(const char* text) {
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text);
		}

		std::string ExtensionOf(const std::filesystem::path& path) {
			std::string e = path.extension().string();
			for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return e;
		}

		// Two directions across a surface
		std::pair<glm::vec3, glm::vec3> Across(const glm::vec3& normal) {
			const glm::vec3 side = glm::normalize(glm::cross(normal, std::abs(normal.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
			return { side, glm::cross(normal, side) };
		}

		void Collect(Scene& scene, Entity entity, std::unordered_set<uint32_t>& out) {
			out.insert(static_cast<uint32_t>(entity));
			for (Entity child : scene.GetChildren(entity)) Collect(scene, child, out);
		}

		void Destroy(Scene& scene, Entity entity) {
			for (Entity child : scene.GetChildren(entity)) Destroy(scene, child);
			scene.RemoveParent(entity);
			scene.DestroyEntity(entity);
		}

		// The turn and the size of a matrix, without its place
		glm::mat4 WithoutPlace(glm::mat4 m) { m[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f); return m; }
	}

	// ============================================================================
	// PALETTE
	// ============================================================================

	void ScatterTool::Open(const std::filesystem::path& project) {
		Save();
		m_Stroking = m_Active = false;
		m_Group = 0;
		m_Project = project;
		std::ifstream file(m_Project / kFile, std::ios::binary);
		std::ostringstream text;
		if (file) text << file.rdbuf();
		ScatterPalette palette = ScatterPalette::FromText(text.str(), m_Project);
		m_Settings = palette.Settings;
		m_Brushes = std::move(palette.Brushes);
		m_GroupName = palette.Group;
		m_Saved = ScatterPalette{ m_Settings, m_Brushes, m_GroupName }.ToText(m_Project);
	}

	void ScatterTool::Save() {
		if (m_Project.empty()) return;
		std::string text = ScatterPalette{ m_Settings, m_Brushes, m_GroupName }.ToText(m_Project);
		if (text == m_Saved) return;
		std::ofstream file(m_Project / kFile, std::ios::binary | std::ios::trunc);
		if (!(file << text)) { LNX_LOG_WARN("Scatter: its palette could not be saved in {0}", m_Project.string()); return; }
		m_Saved = std::move(text);
	}

	void ScatterTool::Cancel() {
		m_Stroking = false;
		if (std::exchange(m_Active, false)) Save();
	}

	void ScatterTool::Measure(Scene& scene, Entity entity, Brush& brush) const {
		glm::vec3 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
		std::unordered_set<uint32_t> all;
		Collect(scene, entity, all);
		for (uint32_t id : all) {
			Entity e{ static_cast<entt::entity>(id), &scene };
			if (!e.HasComponent<MeshComponent>() || !e.GetComponent<MeshComponent>().MeshModel) continue;
			const glm::mat4 world = scene.GetWorldTransform(e);
			for (const Ref<Mesh>& part : e.GetComponent<MeshComponent>().MeshModel->GetMeshes()) {
				if (!part) continue;
				for (const Vertex& v : part->GetVertices()) {
					const glm::vec3 p(world * glm::vec4(v.Position, 1.0f));
					low = glm::min(low, p);
					high = glm::max(high, p);
				}
			}
		}
		if (low.x > high.x) return;   // nothing to see in it (lights, sounds)
		brush.Base = low.y - scene.GetWorldTransform(entity)[3].y;
		brush.Width = std::max(high.x - low.x, high.z - low.z);
	}

	void ScatterTool::Add(Brush brush) {
		// The first says how far apart they go: next to each other, some on a brush
		if (m_Brushes.empty() && brush.Width > 0.0f) {
			m_Settings.Spacing = std::clamp(brush.Width * 0.8f, 0.05f, 200.0f);
			m_Settings.Radius = std::clamp(m_Settings.Spacing * 1.5f, 0.05f, 200.0f);
		}
		m_Brushes.push_back(std::move(brush));
	}

	void ScatterTool::AddFile(const std::filesystem::path& file) {
		std::filesystem::path path = file;
		std::string extension = ExtensionOf(path);
		if (extension != ".lumesh" && extension != ".luprefab" && extension != ".lunature") {
			std::error_code ec;
			path.replace_extension(".lumesh");
			if (!std::filesystem::exists(path, ec)) {
				LNX_LOG_WARN("Scatter: {0} can't be painted (meshes, prefabs and nature can; import the model first)", file.filename().string());
				return;
			}
		}
		for (Brush& b : m_Brushes) if (b.File == path) { b.Use = true; return; }
		Brush brush;
		brush.Name = path.stem().string();
		brush.File = brush.Picture = path;
		const Ref<Scene>& scene = m_Operations.GetContext();
		if (scene && Prepare(*scene, brush)) Add(std::move(brush));
	}

	void ScatterTool::AddSelection() {
		const Ref<Scene>& scene = m_Operations.GetContext();
		if (!scene) return;
		for (Entity entity : m_Selection.GetTopLevel()) {
			if (static_cast<uint64_t>(entity.GetUUID()) == m_Group) continue;
			Brush brush;
			brush.Name = entity.GetName();
			brush.Copy = m_Operations.Copy({ entity });
			Measure(*scene, entity, brush);
			std::unordered_set<uint32_t> all;
			Collect(*scene, entity, all);
			for (uint32_t id : all) {
				Entity e{ static_cast<entt::entity>(id), scene.get() };
				if (e.HasComponent<MeshComponent>() && e.GetComponent<MeshComponent>().Asset) { brush.Picture = e.GetComponent<MeshComponent>().Asset->GetPath(); break; }
			}
			// Taken again: as it is now
			const auto same = std::find_if(m_Brushes.begin(), m_Brushes.end(), [&](const Brush& b) { return b.File.empty() && b.Copy.front().ID == brush.Copy.front().ID; });
			if (same == m_Brushes.end()) { Add(std::move(brush)); continue; }
			brush.Weight = same->Weight;
			*same = std::move(brush);
		}
	}

	bool ScatterTool::Prepare(Scene& scene, Brush& brush) {
		if (!brush.Copy.empty()) return true;
		// One of the file is made as a drop on the viewport makes it; the painted ones are copies of it
		const std::vector<Entity> selected(m_Selection.GetAll().begin(), m_Selection.GetAll().end());
		Entity first;
		if (ExtensionOf(brush.File) == ".luprefab") first = m_Operations.InstantiatePrefab(brush.File, glm::vec3(0.0f));
		else if (ExtensionOf(brush.File) == ".lunature") first = m_Operations.CreateNatureEntity(brush.File);
		else if (Ref<MeshAsset> mesh = MeshAsset::LoadShared(brush.File)) first = m_Operations.CreateMeshEntity(mesh);
		if (first) {
			brush.Copy = m_Operations.Copy({ first });
			brush.Copy.front().Name = brush.Name;
			Measure(scene, first, brush);
		}
		m_Selection.Set(selected);
		if (first) Destroy(scene, first);
		if (brush.Copy.empty()) LNX_LOG_ERROR("Scatter: {0} could not be loaded", brush.File.filename().string());
		return !brush.Copy.empty();
	}

	ScatterTool::Brush* ScatterTool::Choose() {
		float total = 0.0f;
		for (const Brush& b : m_Brushes) if (b.Use) total += b.Weight;
		if (total <= 0.0f) return nullptr;
		float at = Random(0.0f, total);
		Brush* last = nullptr;
		for (Brush& b : m_Brushes) {
			if (!b.Use || b.Weight <= 0.0f) continue;
			last = &b;
			at -= b.Weight;
			if (at <= 0.0f) break;
		}
		return last;
	}

	Entity ScatterTool::Group(Scene& scene, bool create) {
		if (m_Group) if (Entity group = scene.GetEntityByUUID(UUID(m_Group))) return group;
		m_Group = 0;
		// Opened again: the one of the last time
		for (auto id : scene.GetAllEntitiesWith<GroupComponent, TagComponent>()) {
			Entity group{ id, &scene };
			if (group.GetComponent<TagComponent>().Tag != m_GroupName) continue;
			m_Group = static_cast<uint64_t>(group.GetUUID());
			return group;
		}
		if (!create) return {};
		Entity group = scene.CreateEntity(m_GroupName);
		group.AddComponent<GroupComponent>().Expanded = false;
		m_Group = static_cast<uint64_t>(group.GetUUID());
		return group;
	}

	// ============================================================================
	// STROKES
	// ============================================================================

	void ScatterTool::Update(Scene& scene, const ViewportProjection& projection, bool canStart) {
		const ImGuiIO& io = ImGui::GetIO();
		m_Active = true;
		if (m_Stroking && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Stroking = false;
		if (!canStart && !m_Stroking) return;
		if (!io.WantTextInput) HandleKeys();

		// Nothing is painted on what the brush painted
		Entity group = Group(scene, false);
		const size_t children = group ? scene.GetChildren(group).size() : 0;
		if (children != m_SkipCount || !group || !m_Skip.count(static_cast<uint32_t>(group))) {
			m_Skip.clear();
			if (group) Collect(scene, group, m_Skip);
			m_SkipCount = children;
		}

		const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
		if (!projection.GetRect().Contains(mouse)) return;
		// (what is erased is what is seen, painted things too)
		const bool erase = io.KeyCtrl;
		const auto hit = erase ? SurfacePick::Pick(scene, projection.ScreenToRay(mouse)) : SurfacePick::Pick(scene, projection.ScreenToRay(mouse), m_Skip);
		if (!hit) return;
		DrawCursor(projection, *hit, erase);

		if (canStart && !m_Stroking && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
			m_Stroking = true;
			m_Surface = static_cast<uint32_t>(hit->Of);
			m_LastDab = hit->Point;
			if (erase) Erase(scene, *hit);
			else Dab(scene, *hit, true);
			return;
		}
		if (!m_Stroking) return;
		if (erase) { Erase(scene, *hit); return; }
		const float step = std::max(m_Settings.Single ? m_Settings.Spacing : m_Settings.Radius * 0.4f, 0.02f);
		const float distance = glm::length(hit->Point - m_LastDab);
		if (distance < step) return;
		// A fast mouse leaves no holes
		const int dabs = m_Settings.Single ? 1 : std::min(static_cast<int>(distance / step), kMaxDabsPerFrame);
		const glm::vec3 from = m_LastDab;
		for (int i = 1; i <= dabs; i++) {
			SurfacePick::Hit at = *hit;
			at.Point = glm::mix(from, hit->Point, static_cast<float>(i) / static_cast<float>(dabs));
			Dab(scene, at, false);
		}
		m_LastDab = hit->Point;
	}

	void ScatterTool::Dab(Scene& scene, const SurfacePick::Hit& at, bool first) {
		const float reach = m_Settings.Single ? m_Settings.Spacing : m_Settings.Radius;
		m_Taken.clear();
		if (Entity group = Group(scene, false))
			for (Entity child : scene.GetChildren(group)) {
				const glm::vec3 p = scene.GetWorldTransform(child)[3];
				if (glm::length(p - at.Point) < reach + m_Settings.Spacing * 2.0f) m_Taken.push_back(p);
			}
		if (m_Settings.Single) { Place(scene, at); return; }

		// Every try is a point of the circle, sent down on the surfaces it covers
		const float spacing = std::max(m_Settings.Spacing, 0.02f), radius = m_Settings.Radius;
		const float fits = radius * radius / (spacing * spacing) * 3.0f;
		const int tries = std::clamp(static_cast<int>(std::ceil(fits * (first ? 4.0f : 2.0f))), 1, kMaxTries);
		const SurfacePick::Patch patch(scene, at.Point, radius * 1.5f, m_Skip);
		const auto [side, forward] = Across(at.Normal);
		for (int i = 0; i < tries; i++) {
			const float angle = Random(0.0f, 6.2831853f), r = radius * std::sqrt(Random(0.0f, 1.0f));
			const glm::vec3 over = at.Point + side * (std::cos(angle) * r) + forward * (std::sin(angle) * r) + at.Normal * radius;
			if (const auto hit = patch.Cast({ over, -at.Normal }, radius * 2.0f)) Place(scene, *hit);
		}
	}

	bool ScatterTool::Place(Scene& scene, const SurfacePick::Hit& at) {
		if (glm::degrees(std::acos(std::clamp(at.Normal.y, -1.0f, 1.0f))) > m_Settings.MaxSlope) return false;
		if (m_Settings.OneSurface && static_cast<uint32_t>(at.Of) != m_Surface) return false;
		for (const glm::vec3& p : m_Taken) if (glm::length(p - at.Point) < m_Settings.Spacing) return false;
		Brush* brush = Choose();
		if (!brush) return false;
		// (one of the last time is made when it is first painted)
		if (brush->Copy.empty() && !Prepare(scene, *brush)) { brush->Use = false; return false; }

		const glm::vec3 world(0.0f, 1.0f, 0.0f);
		const glm::vec3 leaning = glm::mix(world, at.Normal, m_Settings.Align);
		const glm::vec3 up = glm::length(leaning) > 1e-3f ? glm::normalize(leaning) : at.Normal;
		glm::quat turn = up.y < -0.9999f ? glm::angleAxis(glm::pi<float>(), glm::vec3(1, 0, 0)) : glm::rotation(world, up);
		if (m_Settings.Tilt > 0.0f) {
			const float around = Random(0.0f, 6.2831853f);
			turn = turn * glm::angleAxis(glm::radians(Random(0.0f, m_Settings.Tilt)), glm::vec3(std::cos(around), 0.0f, std::sin(around)));
		}
		turn = turn * glm::angleAxis(glm::radians(Random(-m_Settings.Turn, m_Settings.Turn)), world);
		const float scale = std::max(Random(std::min(m_Settings.Scale.x, m_Settings.Scale.y), std::max(m_Settings.Scale.x, m_Settings.Scale.y)), 1e-3f);
		const float lift = (m_Settings.FromBase ? -brush->Base * scale : 0.0f) - m_Settings.Sink;

		Entity group = Group(scene, true);
		const std::vector<Entity> made = m_Operations.Build(brush->Copy);
		if (made.empty() || !made.front()) return false;
		Entity root = made.front();
		if (root.HasComponent<NatureComponent>()) root.GetComponent<NatureComponent>().Variation += static_cast<int>(Random(0.0f, std::max(m_Settings.Kinds, 1.0f) - 0.001f));
		scene.SetWorldTransform(root, glm::translate(glm::mat4(1.0f), at.Point + up * lift) * glm::toMat4(turn) *
			glm::scale(glm::mat4(1.0f), glm::vec3(scale)) * WithoutPlace(brush->Copy.front().World));
		scene.SetParent(root, group);
		m_Taken.push_back(at.Point);
		return true;
	}

	void ScatterTool::Erase(Scene& scene, const SurfacePick::Hit& at) {
		Entity group = Group(scene, false);
		if (!group) return;
		// The one under the mouse, by any part of it
		Entity under = at.Of;
		for (Entity above = under ? scene.GetParent(under) : Entity{}; above && above != group; above = scene.GetParent(under)) under = above;
		bool any = false;
		for (Entity child : scene.GetChildren(group)) {
			if (child != under && glm::length(glm::vec3(scene.GetWorldTransform(child)[3]) - at.Point) > m_Settings.Radius) continue;
			if (!any) m_Selection.Clear();
			any = true;
			Destroy(scene, child);
		}
	}

	void ScatterTool::HandleKeys() {
		const bool shift = ImGui::GetIO().KeyShift;
		auto change = [&](float by) {
			float& value = shift ? m_Settings.Spacing : m_Settings.Radius;
			value = std::clamp(value * by, 0.05f, 200.0f);
		};
		if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) change(1.0f / 1.15f);
		if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) change(1.15f);
	}

	void ScatterTool::DrawCursor(const ViewportProjection& projection, const SurfacePick::Hit& at, bool erase) const {
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImU32 color = erase ? IM_COL32(255, 120, 100, 235) : IM_COL32(120, 230, 170, 235);
		const auto [side, forward] = Across(at.Normal);
		const glm::vec3 lifted = at.Point + at.Normal * 0.01f;
		auto ring = [&, s = side, f = forward](float r, ImU32 c, float thickness) {
			ImVec2 points[kCursorSegments];
			for (int i = 0; i < kCursorSegments; i++) {
				const float a = 6.2831853f * static_cast<float>(i) / kCursorSegments;
				const auto screen = projection.WorldToScreen(lifted + s * (std::cos(a) * r) + f * (std::sin(a) * r));
				if (!screen) return;
				points[i] = ImVec2(screen->x, screen->y);
			}
			draw->AddPolyline(points, kCursorSegments, c, ImDrawFlags_Closed, thickness);
		};
		if (!m_Settings.Single || erase) ring(m_Settings.Radius, color, 1.8f);
		if (!erase) ring(m_Settings.Spacing * 0.5f, (color & 0x00FFFFFF) | 0x78000000, 1.0f);   // the room one object takes
		const auto from = projection.WorldToScreen(at.Point), to = projection.WorldToScreen(at.Point + at.Normal * std::max(m_Settings.Spacing * 0.5f, 0.1f));
		if (!from) return;
		if (to) draw->AddLine(ImVec2(from->x, from->y), ImVec2(to->x, to->y), color, 1.6f);
		draw->AddCircleFilled(ImVec2(from->x, from->y), 2.5f, color);
	}

	// ============================================================================
	// BARS
	// ============================================================================

	void ScatterTool::DrawSettings() {
		auto next = [](float width) { ImGui::SameLine(0.0f, 8.0f); ImGui::SetNextItemWidth(width); };
		ImGui::SetNextItemWidth(100.0f);
		ImGui::DragFloat("##Radius", &m_Settings.Radius, 0.02f, 0.05f, 200.0f, "Radius %.2f");
		Tip("Radius of the brush in metres ([ and ])");
		next(105.0f);
		ImGui::DragFloat("##Spacing", &m_Settings.Spacing, 0.01f, 0.05f, 200.0f, "Spacing %.2f");
		Tip("Metres between two objects (Shift+[ and ]): the small ring is the room of one");
		next(130.0f);
		ImGui::DragFloat2("##Scale", &m_Settings.Scale.x, 0.01f, 0.01f, 100.0f, "x%.2f");
		Tip("Size, from and to, times the size the object has");
		next(95.0f);
		UI::SliderFloat("##Align", &m_Settings.Align, 0.0f, 1.0f, "Align %.2f");
		Tip("0: upright. 1: as the surface it stands on");
		next(95.0f);
		UI::SliderFloat("##Turn", &m_Settings.Turn, 0.0f, 180.0f, "Turn %.0f");
		Tip("Degrees it can turn to each side around its up axis");
		ImGui::SameLine(0.0f, 8.0f);
		UI::Checkbox("Single", &m_Settings.Single);
		Tip("One object per click, exactly under the mouse; dragging lays a row, one every Spacing");
		ImGui::SameLine(0.0f, 8.0f);
		UI::Checkbox("One Surface", &m_Settings.OneSurface);
		Tip("A stroke stays on the object it began on: the floor, and not the furniture on it");
		ImGui::SameLine(0.0f, 8.0f);
		if (ImGui::Button("More##Scatter")) ImGui::OpenPopup("ScatterMore");
		if (ImGui::BeginPopup("ScatterMore")) {
			ImGui::PushItemWidth(150.0f);
			UI::SliderFloat("Tilt", &m_Settings.Tilt, 0.0f, 90.0f, "%.0f deg");
			Tip("Leans up to this, to any side");
			ImGui::DragFloat("Sink", &m_Settings.Sink, 0.005f, -100.0f, 100.0f, "%.3f m");
			Tip("How far it goes into the surface");
			UI::SliderFloat("Max Slope", &m_Settings.MaxSlope, 0.0f, 180.0f, "%.0f deg");
			Tip("Steeper surfaces take none: 40 keeps to floors, 180 takes walls and ceilings too");
			UI::SliderFloat("Kinds", &m_Settings.Kinds, 1.0f, 16.0f, "%.0f");
			Tip("Of a plant or a rock made with Nature: how many different ones are painted. Each one is a mesh more to draw");
			UI::Checkbox("From Base", &m_Settings.FromBase);
			Tip("Its lowest point is on the surface; else its origin");
			ImGui::PopItemWidth();
			ImGui::EndPopup();
		}
	}

	void ScatterTool::DrawPalette(Scene& scene, const ViewportRect& viewport, bool enabled) {
		m_Over = false;
		if (viewport.Size().x < 400.0f || viewport.Size().y < 200.0f) return;
		const float height = kChip + ImGui::GetTextLineHeight() + 6.0f;
		const ImVec2 origin(viewport.Min.x + 10.0f, viewport.Max.y - 10.0f - height - kPadding * 2.0f);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->ChannelsSplit(2);
		draw->ChannelsSetCurrent(1);
		ImGui::PushID("##Scatter");
		ImGui::BeginDisabled(!enabled);

		// Left: where they go, and how to fill the palette
		ImGui::SetCursorScreenPos(ImVec2(origin.x + kPadding, origin.y + kPadding));
		ImGui::BeginGroup();
		bool popup = false;
		ImGui::SetNextItemWidth(150.0f);
		Entity group = Group(scene, false);
		if (ImGui::BeginCombo("##Group", (group ? group.GetName() : m_GroupName).c_str())) {
			popup = true;
			if (ImGui::Selectable("New Group")) {
				m_GroupName = m_Operations.UniqueName("Scatter");
				m_Group = 0;
			}
			ImGui::Separator();
			for (auto id : scene.GetAllEntitiesWith<GroupComponent>()) {
				Entity e{ id, &scene };
				const uint64_t uuid = static_cast<uint64_t>(e.GetUUID());
				ImGui::PushID(static_cast<int>(id));
				if (ImGui::Selectable(e.GetName().c_str(), uuid == m_Group)) { m_Group = uuid; m_GroupName = e.GetName(); }
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		Tip("The group that takes what is painted. Ctrl erases only from it");
		ImGui::BeginDisabled(m_Selection.IsEmpty());
		if (ImGui::Button("Add Selection", ImVec2(150.0f, 0.0f))) AddSelection();
		ImGui::EndDisabled();
		Tip("The selected entities as they are, with their materials and components");
		ImGui::EndGroup();
		ImVec2 end = ImGui::GetItemRectMax();

		// The chips: click to use it or not, wheel for how often, right click to take it out
		const float right = viewport.Max.x - 20.0f;
		int remove = -1;
		for (int i = 0; i < static_cast<int>(m_Brushes.size()); i++) {
			const ImVec2 p(end.x + 8.0f, origin.y + kPadding);
			if (p.x + kChip > right) break;
			Brush& brush = m_Brushes[static_cast<size_t>(i)];
			ImGui::PushID(i);
			ImGui::SetCursorScreenPos(p);
			if (ImGui::InvisibleButton((brush.Name + "##Chip").c_str(), ImVec2(kChip, height))) brush.Use = !brush.Use;
			const bool hovered = ImGui::IsItemHovered();
			if (hovered && ImGui::GetIO().MouseWheel != 0.0f) brush.Weight = std::clamp(brush.Weight + ImGui::GetIO().MouseWheel * 0.1f, 0.1f, 5.0f);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) remove = i;
			if (hovered) ImGui::SetTooltip("%s\nHow often: %.1f (mouse wheel)\nClick: %s   Right click: take it out", brush.Name.c_str(), brush.Weight, brush.Use ? "don't paint it" : "paint it");
			const ImVec2 q(p.x + kChip, p.y + kChip);
			draw->AddRectFilled(p, q, IM_COL32(52, 52, 56, 255), 5.0f);
			const Ref<Texture2D> picture = Thumbnail && !brush.Picture.empty() ? Thumbnail(brush.Picture) : nullptr;
			const ImU32 tint = brush.Use ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 70);
			if (picture) draw->AddImageRounded((ImTextureID)(intptr_t)picture->GetRendererID(), p, q, ImVec2(0, 1), ImVec2(1, 0), tint, 5.0f);
			else UI::DrawIcon(draw, UI::Icon::EntityMesh, ImVec2(p.x + kChip * 0.25f, p.y + kChip * 0.25f), kChip * 0.5f, brush.Use ? IM_COL32(200, 200, 205, 255) : IM_COL32(200, 200, 205, 80));
			draw->AddRect(p, q, brush.Use ? IM_COL32(120, 230, 170, 255) : hovered ? IM_COL32(150, 150, 150, 255) : IM_COL32(80, 80, 84, 255), 5.0f, 0, brush.Use ? 2.0f : 1.0f);
			if (std::abs(brush.Weight - 1.0f) > 0.04f) {
				char text[16];
				std::snprintf(text, sizeof(text), "x%.1f", brush.Weight);
				draw->AddText(ImVec2(p.x + 5.0f, p.y + 3.0f), IM_COL32(255, 222, 110, 255), text);
			}
			const std::string name = UI::FitText(brush.Name, kChip);
			draw->AddText(ImVec2(p.x + (kChip - ImGui::CalcTextSize(name.c_str()).x) * 0.5f, q.y + 3.0f), brush.Use ? IM_COL32(225, 225, 225, 255) : IM_COL32(140, 140, 140, 255), name.c_str());
			ImGui::PopID();
			end.x = q.x;
		}
		if (remove >= 0) m_Brushes.erase(m_Brushes.begin() + remove);
		if (m_Brushes.empty()) {
			const char* lines[] = { "Drop meshes or prefabs on the viewport to paint with them,", "or take entities of the scene with Add Selection." };
			for (int i = 0; i < 2; i++)
				draw->AddText(ImVec2(end.x + 12.0f, origin.y + kPadding + 12.0f + static_cast<float>(i) * (ImGui::GetTextLineHeight() + 4.0f)), IM_COL32(170, 170, 175, 255), lines[i]);
			end.x += 24.0f + std::max(ImGui::CalcTextSize(lines[0]).x, ImGui::CalcTextSize(lines[1]).x);
		}
		ImGui::EndDisabled();
		ImGui::PopID();

		const ImVec2 max(end.x + kPadding, origin.y + height + kPadding * 2.0f);
		draw->ChannelsSetCurrent(0);
		draw->AddRectFilled(origin, max, IM_COL32(28, 28, 30, 225), 7.0f);
		draw->AddRect(origin, max, IM_COL32(72, 72, 78, 170), 7.0f);
		draw->ChannelsMerge();
		m_Over = popup || ImGui::IsMouseHoveringRect(origin, max);
	}

}
