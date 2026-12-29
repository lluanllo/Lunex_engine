#include "stpch.h"
#include "NaturePanel.h"

#include "NatureCommon.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Nature/Looks.h"
#include "Nature/Scan.h"
#include "Project/Project.h"
#include "RHI/RHI.h"
#include "Renderer/MaterialPreviewRenderer.h"
#include "Resources/Mesh/Model.h"
#include "UI/Controls/ContextMenu.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"

#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	using namespace Nature;
	using NatureUI::Count;
	using UI::Icon;

	namespace {
		constexpr int kOthers = 8;
		constexpr float kCard = 112.0f, kSprout = 0.25f;
	}

	Ref<MaterialAsset> NaturePanel::Ground() {
		if (m_View.Ground == 4) return m_GroundOwn;
		if (m_View.Ground < 1 || m_View.Ground > 3) return nullptr;
		Ref<MaterialAsset>& material = m_Grounds[m_View.Ground - 1];
		if (!material) {
			constexpr const char* scans[] = { "assets/nature/Moss", "assets/nature/Granite", "assets/nature/Sandstone" };
			Part part = MakePart(Kind::Rock);
			part.Name = "Ground";
			part.Scan = scans[m_View.Ground - 1];
			part.Set(P::PatternSize, 1.6f);
			OpenScan(part.Scan, Project::ResolveAssetPath(part.Scan));
			material = CreateRef<MaterialAsset>("Ground");
			SetLook(*material, part, Skin::Outside);
		}
		return material;
	}

	void NaturePanel::DrawView(const ImVec2& size) {
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const double now = ImGui::GetTime();
		ModelPreview::Outdoors outdoors;
		outdoors.On = m_View.Sky;
		if (m_View.Sky) {
			outdoors.Ground = Ground();
			const float t = static_cast<float>(now);
			outdoors.Wind = glm::vec3(0.88f, 0.0f, 0.47f) * m_View.Wind * (1.0f + 0.25f * std::sin(t * 0.7f) + 0.12f * std::sin(t * 1.9f));
		}
		m_Preview.SetOutdoors(std::move(outdoors));
		m_Preview.Spin(m_View.Turn ? 12.0f : 0.0f);
		// A new shape rises into place (height only: the view frames a uniform scale away)
		glm::mat4 transform(1.0f);
		if (const float t = static_cast<float>(now - m_SproutAt) / kSprout; m_SproutAt >= 0.0 && t < 1.0f)
			transform = glm::scale(transform, glm::vec3(1.0f, 1.0f - 0.06f * (1.0f - t) * (1.0f - t) * (1.0f - t), 1.0f));

		// What the list points at, marked on its largest piece
		if (m_Grown && m_Hovered) for (const Grip& grip : m_Grown->Grips) if (grip.Part == m_Hovered) {
			ImVec2 base, tip;
			if (!m_Preview.ToScreen(grip.Base, base) || !m_Preview.ToScreen(grip.Base + grip.Along * grip.Length, tip)) break;
			const ImU32 color = UI::Colors::Primary().ToImU32();
			m_Preview.After([=](ImDrawList* dl) {
				const ImVec2 middle((base.x + tip.x) * 0.5f, (base.y + tip.y) * 0.5f);
				dl->AddLine(base, tip, color, 3.0f);
				dl->AddCircle(middle, std::max(10.0f, std::hypot(tip.x - base.x, tip.y - base.y) * 0.6f), color, 0, 2.0f);
			});
			break;
		}

		m_Preview.Draw(transform, size, true);
		if (m_Preview.WasClicked()) if (const uint32_t part = PartAt(ImGui::GetIO().MousePos)) m_Selected = part;
		const ImVec2 after = ImGui::GetCursorScreenPos();
		DrawOverlay(origin, size);
		DrawNumbers(origin, size);
		ImGui::SetCursorScreenPos(after);
		ImGui::Dummy(ImVec2(0, 0));
	}

	void NaturePanel::DrawOverlay(const ImVec2& origin, const ImVec2& size) {
		const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
		const float side = ImGui::GetFrameHeight() + 4.0f, gap = 2.0f, slider = 90.0f;
		const float width = vulkan ? side * 10 + gap * 11 + slider : side * 5 + gap * 4;
		const ImVec2 at(std::max(origin.x + 8.0f, origin.x + size.x - width - 14.0f), origin.y + 8.0f);
		ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x - 5.0f, at.y - 4.0f), ImVec2(at.x + width + 5.0f, at.y + side + 4.0f), UI::Colors::BgDark().WithAlpha(0.7f).ToImU32(), 8.0f);
		ImGui::SetCursorScreenPos(at);
		const auto button = [&](const char* id, Icon icon, bool on, const char* tooltip) {
			const bool pressed = UI::IconButton(id, icon, { .Size = side, .Selected = on, .Tooltip = tooltip });
			ImGui::SameLine(0, gap);
			return pressed;
		};
		bool pickGround = false;
		if (vulkan) {
			if (button("##sky", m_View.Sky ? Icon::EntityEnvironment : Icon::EntityPointLight, m_View.Sky, m_View.Sky ? "Sky. Click: studio light" : "Studio. Click: our sky")) m_View.Sky = !m_View.Sky;
			ImGui::BeginDisabled(!m_View.Sky);
			if (button("##ground", Icon::Grid, m_View.Ground != 0, "Ground")) ImGui::OpenPopup("##groundMenu");
			if (UI::ContextMenu::Begin("##groundMenu")) {
				constexpr const char* names[] = { "None", "Moss", "Stone", "Sand" };
				for (int i = 0; i < 4; i++) if (UI::ContextMenu::CheckItem(names[i], Icon::Grid, m_View.Ground == i)) m_View.Ground = i;
				if (UI::ContextMenu::Item("A Material...", Icon::AssetMaterial)) pickGround = true;
				UI::ContextMenu::End();
			}
			UI::DrawIcon(ImGui::GetWindowDrawList(), Icon::Wind, ImVec2(ImGui::GetCursorScreenPos().x + 3.0f, at.y + 3.0f), side - 6.0f, ImGui::GetColorU32(ImGuiCol_Text));
			ImGui::Dummy(ImVec2(side, side));
			ImGui::SameLine(0, gap);
			ImGui::SetNextItemWidth(slider);
			UI::SliderFloat("##wind", &m_View.Wind, 0.0f, 15.0f, "%.1f m/s");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("Wind, with its gusts");
			ImGui::SameLine(0, gap);
			ImGui::EndDisabled();
		}
		if (pickGround) ImGui::OpenPopup("PickAsset");
		if (UI::PickAsset({ ".lumat" }, m_View.GroundFile)) {
			m_GroundOwn = MaterialRegistry::Get().LoadMaterial(Project::ResolveAssetPath(m_View.GroundFile));
			m_View.Ground = m_GroundOwn ? 4 : 0;
		}
		if (button("##materials", Icon::Palette, m_Preview.Materials(), "Materials, or plain gray to look at the shape")) m_Preview.Materials() = !m_Preview.Materials();
		if (button("##person", Icon::EntitySkinnedMesh, m_Preview.Person(), "Someone 1.80 m tall next to it")) m_Preview.Person() = !m_Preview.Person();
		if (button("##size", Icon::Frame, m_Preview.Size(), "The size it will have in the scene")) m_Preview.Size() = !m_Preview.Size();
		if (vulkan) {
			if (button("##triangles", Icon::Wireframe, m_Preview.Triangles(), "The edges of its triangles")) m_Preview.Triangles() = !m_Preview.Triangles();
			if (button("##distance", Icon::TriangleGroups, m_Preview.Distance(), "How it is drawn from far away")) m_Preview.Distance() = !m_Preview.Distance();
		}
		if (button("##turn", Icon::Loop, m_View.Turn, "Turn around")) m_View.Turn = !m_View.Turn;
		UI::IconButton("##help", Icon::Info, { .Size = side, .Tooltip = "Click: choose a part. Drag: turn. Shift+drag: move. Wheel: zoom. Double-click: the view again" });
	}

	void NaturePanel::DrawNumbers(const ImVec2& origin, const ImVec2& size) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		std::string text = "Growing...";
		if (m_Grown) {
			size_t pieces = 0;
			for (const auto& [part, many] : m_Grown->Pieces) pieces += many;
			char line[160];
			snprintf(line, sizeof(line), "%.2f m tall | %s triangles%s | %s pieces%s", m_Grown->Max.y - m_Grown->Min.y, Count(m_Grown->Triangles).c_str(), m_ShownWhole ? "" : " (draft)", Count(pieces).c_str(), m_Job ? " | growing..." : "");
			text = line;
		}
		const float small = ImGui::GetFontSize() * 0.9f;
		const ImVec2 wide = ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, 0.0f, text.c_str());
		const ImVec2 at(origin.x + 10.0f, origin.y + size.y - wide.y - 10.0f);
		dl->AddRectFilled(ImVec2(at.x - 6.0f, at.y - 3.0f), ImVec2(at.x + wide.x + 6.0f, at.y + wide.y + 3.0f), UI::Colors::BgDark().WithAlpha(0.65f).ToImU32(), 4.0f);
		dl->AddText(ImGui::GetFont(), small, at, UI::Colors::TextSecondary().ToImU32(), text.c_str());
		if (m_Grown && !m_Grown->Warning.empty()) dl->AddText(ImGui::GetFont(), small, ImVec2(at.x, at.y - wide.y - 8.0f), UI::Colors::Warning().ToImU32(), m_Grown->Warning.c_str());
		if (m_Job) {   // a line that goes by while it works
			const float t = static_cast<float>(std::fmod(ImGui::GetTime() * 0.9, 1.3)) - 0.3f;
			const float y = origin.y + size.y - 2.0f;
			dl->AddLine(ImVec2(origin.x + size.x * glm::clamp(t, 0.0f, 1.0f), y), ImVec2(origin.x + size.x * glm::clamp(t + 0.3f, 0.0f, 1.0f), y), UI::Colors::Primary().ToImU32(), 2.0f);
		}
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
		// Two balls on one piece of the chosen part: how long, and how wide (a model: only how tall)
		Part* part = m_Asset ? m_Asset->Of.Find(m_Selected) : nullptr;
		const auto grip = m_Grown ? std::find_if(m_Grown->Grips.begin(), m_Grown->Grips.end(), [&](const Grip& g) { return g.Part == m_Selected; }) : std::vector<Grip>::iterator{};
		if (!part || !m_Grown || grip == m_Grown->Grips.end()) { m_Handle.Active = false; m_Preview.Hold(false); return false; }
		const P wide = part->Is == Kind::Stem || part->Is == Kind::Crystal ? P::Radius : P::Width;
		const glm::vec3 ends[2] = { grip->Base + grip->Along * grip->Length, grip->Base + grip->Along * (part->Is == Kind::Stem ? 0.0f : grip->Length * 0.5f) + grip->Side * grip->Width };
		const glm::vec3 roots[2] = { grip->Base, ends[1] - grip->Side * grip->Width };
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		bool over = false;
		for (int i = 0; i < (part->Is == Kind::Model ? 1 : 2); i++) {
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
			const ImU32 color = (i == 0 ? UI::Colors::AxisY() : UI::Colors::Primary()).ToImU32();
			const ImU32 dark = UI::Colors::BgDark().WithAlpha(0.8f).ToImU32();
			m_Preview.After([=](ImDrawList* over2) {
				over2->AddLine(root, end, dark, 4.0f);
				over2->AddLine(root, end, color, 2.0f);
				over2->AddCircleFilled(end, mine || close ? 8.0f : 6.0f, color);
				over2->AddCircle(end, mine || close ? 8.0f : 6.0f, dark, 0, 1.5f);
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

	float NaturePanel::StripHeight() const {
		const float header = ImGui::GetFrameHeight() + 8.0f + ImGui::GetStyle().ItemSpacing.y * 2.0f;
		return m_ShowOthers ? header + kCard + ImGui::GetStyle().ScrollbarSize + 8.0f : header;
	}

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

	void NaturePanel::DrawOthers() {
		ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 8.0f, ImGui::GetCursorPosY() + 2.0f));
		if (ImGui::ArrowButton("##foldVariations", m_ShowOthers ? ImGuiDir_Down : ImGuiDir_Right)) { m_ShowOthers = !m_ShowOthers; m_OthersOf.reset(); }
		ImGui::SameLine(0, 4);
		if (NatureUI::Chip("Variations##nature", m_ShowOthers)) { m_ShowOthers = !m_ShowOthers; m_OthersOf.reset(); }
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Others of its kind to choose from");
		if (!m_ShowOthers) return;
		ImGui::SameLine(0, 12);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("How different");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(130.0f);
		UI::SliderFloat("##much", &m_HowMuch, 0.02f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) m_OthersOf.reset();
		ImGui::SameLine();
		if (ImGui::Button("Others##nature")) { m_OthersSeed++; m_OthersOf.reset(); }

		// (not while something is being changed: they would begin again every frame)
		if ((!m_OthersOf || *m_OthersOf != m_Asset->Of) && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) MakeOthers();

		ImGui::BeginChild("##strip", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
		bool painted = false;
		for (int i = 0; i < static_cast<int>(m_Others.size()); i++) {
			Other& other = m_Others[i];
			if (other.Job && other.Job->IsDone() && !painted) {
				painted = true;   // (one each frame)
				if (!m_Painter) { m_Painter = CreateScope<MaterialPreviewRenderer>(); m_Painter->SetAutoRotate(false); m_Painter->SetResolution(256, 256); m_Painter->SetBackgroundColor(NatureUI::kThumbBack); m_Painter->SetLightIntensity(3.5f); }
				if (const Ref<Grown> grown = Finish(other.Job->Of(), std::move(other.Job->Result())); grown->Shown) {
					Ref<MaterialAsset> any;
					for (const auto& material : grown->Materials) if (material) { any = material; break; }
					if (!any) any = CreateRef<MaterialAsset>("Variation");
					m_Painter->SetPreviewModel(grown->Shown);
					m_Painter->SetSubmeshMaterials(grown->Materials);
					m_Painter->FrameBounds(grown->Min, grown->Max);
					other.Picture = m_Painter->RenderToTexture(any);
				}
				other.Job = nullptr;
			}
			ImGui::SetCursorPos(ImVec2(8.0f + i * (kCard + 6.0f), 4.0f));
			const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + kCard, at.y + kCard);
			ImGui::PushID(i);
			const bool pressed = ImGui::InvisibleButton("##other", ImVec2(kCard, kCard));
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(at, end, UI::Colors::BgCard().ToImU32(), 6.0f);
			if (other.Picture) dl->AddImageRounded((ImTextureID)(intptr_t)other.Picture->GetRendererID(), at, end, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 6.0f);
			else dl->AddText(ImVec2(at.x + 10.0f, at.y + 10.0f), UI::Colors::TextMuted().ToImU32(), "Growing...");
			if (ImGui::IsItemHovered()) {
				dl->AddRect(at, end, UI::Colors::Primary().ToImU32(), 6.0f, 0, 2.5f);
				ImGui::SetTooltip("Take this one. Undo brings the old one back");
			}
			ImGui::PopID();
			if (pressed) {
				m_Asset->Of = Recipe(other.Of);
				m_OthersSeed++;
				m_Sprout = true;
				Changed();
				break;
			}
		}
		ImGui::EndChild();
	}

}
