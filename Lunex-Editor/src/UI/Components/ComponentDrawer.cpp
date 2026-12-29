/**
 * @file ComponentDrawer.cpp
 * @brief ECS Component UI Drawer Implementation
 */

#include "stpch.h"
#include "ComponentDrawer.h"
#include "PropertyCard.h"
#include "UI/Controls/ContextMenu.h"

#include "ImGui/ImGuiLayer.h"

#include <cctype>
#include <cmath>

namespace Lunex::UI {

	// ============================================================================
	// CATEGORIES AND ICONS
	// ============================================================================

	namespace {
		struct Filter {
			char Text[64] = {};
			ComponentCategory Category = ComponentCategory::All;
			int ForceOpen = -1;          // 0 / 1: collapse / expand every card this frame
		};
		Filter s_Filter;

		ImU32 U32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }

		bool ContainsNoCase(const std::string& text, const char* what) {
			if (!what[0]) return true;
			auto lower = [](std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
			return lower(text).find(lower(what)) != std::string::npos;
		}

		bool Has(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }
	}

	ComponentCategory ComponentDrawer::CategoryOf(const std::string& name) {
		if (Has(name, "Collider") || Has(name, "Rigidbody") || Has(name, "Character") || name == "Joint" || name == "Cloth" || name == "Cable" || name == "Soft Body" || name == "Water" || name == "Ragdoll" || name == "Destructible") return ComponentCategory::Physics;
		if (Has(name, "Script") || name == "Blueprint" || name == "Behavior Tree" || name == "Sequence" || name == "Gameplay Tags" || Has(name, "Interact")
			|| Has(name, "Nav ") || name == "Perception" || name == "Network Object" || name == "Curve" || name == "Route") return ComponentCategory::Logic;
		if (name == "Animator" || name == "Bone Attachment" || name == "Rig" || name == "Vertex Groups" || name == "Shape Keys" || name == "Armature") return ComponentCategory::Animation;
		if (Has(name, "Audio") || name == "Music" || name == "Footsteps") return ComponentCategory::Audio;
		if (Has(name, "UI")) return ComponentCategory::Interface;
		if (name == "Transform") return ComponentCategory::Object;
		return ComponentCategory::Rendering;
	}

	const char* ComponentDrawer::CategoryName(ComponentCategory category) {
		switch (category) {
			case ComponentCategory::Object:    return "Object";
			case ComponentCategory::Rendering: return "Rendering";
			case ComponentCategory::Animation: return "Animation";
			case ComponentCategory::Physics:   return "Physics";
			case ComponentCategory::Logic:     return "Logic";
			case ComponentCategory::Audio:     return "Audio";
			case ComponentCategory::Interface: return "Interface";
			default:                           return "All";
		}
	}

	ImVec4 ComponentDrawer::CategoryColor(ComponentCategory category) {
		switch (category) {
			case ComponentCategory::Object:    return ImVec4(0.92f, 0.62f, 0.28f, 1.0f);
			case ComponentCategory::Rendering: return ImVec4(0.36f, 0.68f, 0.96f, 1.0f);
			case ComponentCategory::Animation: return ImVec4(0.80f, 0.52f, 0.94f, 1.0f);
			case ComponentCategory::Physics:   return ImVec4(0.42f, 0.82f, 0.50f, 1.0f);
			case ComponentCategory::Logic:     return ImVec4(0.96f, 0.82f, 0.36f, 1.0f);
			case ComponentCategory::Audio:     return ImVec4(0.96f, 0.50f, 0.56f, 1.0f);
			case ComponentCategory::Interface: return ImVec4(0.36f, 0.84f, 0.82f, 1.0f);
			default:                           return ToImVec4(Colors::Primary());
		}
	}

	void ComponentDrawer::DrawIcon(ImDrawList* dl, const std::string& name, ImVec2 p, float size, ImU32 col) {
		const float u = size / 16.0f, w = std::max(1.2f, 1.25f * u);
		auto at = [&](float x, float y) { return ImVec2(p.x + x * u, p.y + y * u); };
		auto line = [&](float x0, float y0, float x1, float y1) { dl->AddLine(at(x0, y0), at(x1, y1), col, w); };
		if (name == "Transform") {
			line(3, 13, 3, 3); line(3, 13, 13, 13); line(3, 13, 10, 6);
			dl->AddTriangleFilled(at(1, 4), at(5, 4), at(3, 1), col);
			dl->AddTriangleFilled(at(12, 11), at(12, 15), at(15, 13), col);
		}
		else if (Has(name, "Script")) { line(5, 4, 1.5f, 8); line(1.5f, 8, 5, 12); line(11, 4, 14.5f, 8); line(14.5f, 8, 11, 12); line(9, 3, 7, 13); }
		else if (name == "Blueprint") {
			dl->AddRect(at(1, 2), at(7, 6), col, 1.0f, 0, w); dl->AddRect(at(9, 10), at(15, 14), col, 1.0f, 0, w);
			dl->AddBezierCubic(at(7, 4), at(12, 4), at(4, 12), at(9, 12), col, w);
		}
		else if (name == "Camera") { dl->AddRect(at(1, 4), at(10, 12), col, 1.5f, 0, w); dl->AddTriangleFilled(at(10, 8), at(15, 4.5f), at(15, 11.5f), col); }
		else if (Has(name, "Sprite") || Has(name, "Image")) { dl->AddRect(at(2, 3), at(14, 13), col, 1.5f, 0, w); dl->AddTriangleFilled(at(3.5f, 12), at(7, 7), at(10.5f, 12), col); dl->AddCircleFilled(at(11, 6), 1.5f * u, col); }
		else if (name == "Mesh Renderer") {
			line(8, 1.5f, 14, 5); line(14, 5, 14, 11); line(14, 11, 8, 14.5f); line(8, 14.5f, 2, 11); line(2, 11, 2, 5); line(2, 5, 8, 1.5f);
			line(2, 5, 8, 8.2f); line(14, 5, 8, 8.2f); line(8, 8.2f, 8, 14.5f);
		}
		else if (name == "Material") { dl->AddCircle(at(8, 8), 6.2f * u, col, 24, w); dl->AddCircleFilled(at(6, 6), 2.0f * u, col); }
		else if (name == "Light") {
			dl->AddCircleFilled(at(8, 8), 3.0f * u, col);
			for (int i = 0; i < 8; i++) { const float a = i * 0.7853982f; line(8 + 4.6f * std::cos(a), 8 + 4.6f * std::sin(a), 8 + 6.8f * std::cos(a), 8 + 6.8f * std::sin(a)); }
		}
		else if (name == "Animator") { dl->AddCircle(at(8, 3.2f), 1.9f * u, col, 12, w); line(8, 5, 8, 10); line(8, 6.5f, 3.5f, 8.5f); line(8, 6.5f, 12.5f, 5); line(8, 10, 5, 14.5f); line(8, 10, 11.5f, 14); }
		else if (name == "Particle System") { const float d[][3] = { { 8, 12, 2 }, { 5, 8, 1.5f }, { 11, 8, 1.5f }, { 8, 5, 1.2f }, { 3, 3.5f, 1 }, { 13, 4, 1 } }; for (auto& c : d) dl->AddCircleFilled(at(c[0], c[1]), c[2] * u, col); }
		else if (Has(name, "Gas ")) { dl->PathLineTo(at(8, 1.5f)); dl->PathBezierCubicCurveTo(at(9, 5), at(13, 6.5f), at(13, 10)); dl->PathBezierCubicCurveTo(at(13, 13), at(10.5f, 14.5f), at(8, 14.5f)); dl->PathBezierCubicCurveTo(at(5.5f, 14.5f), at(3, 13), at(3, 10)); dl->PathBezierCubicCurveTo(at(3, 7.5f), at(5, 7), at(5.5f, 5.5f)); dl->PathStroke(col, ImDrawFlags_Closed, w); dl->AddCircleFilled(at(8, 11.2f), 1.9f * u, col); }
		else if (Has(name, "UI")) { dl->AddRect(at(1.5f, 3), at(14.5f, 13), col, 1.5f, 0, w); dl->AddRectFilled(at(4, 8.5f), at(12, 11), col, 1.0f); line(4, 5.8f, 9, 5.8f); }
		else if (name == "Gameplay Tags") { dl->PathLineTo(at(2, 3)); dl->PathLineTo(at(9, 3)); dl->PathLineTo(at(14.5f, 8.5f)); dl->PathLineTo(at(8.5f, 14)); dl->PathLineTo(at(2, 8.5f)); dl->PathStroke(col, ImDrawFlags_Closed, w); dl->AddCircleFilled(at(5.3f, 6), 1.3f * u, col); }
		else if (name == "Behavior Tree") { dl->AddCircleFilled(at(8, 3), 2.0f * u, col); line(8, 5, 8, 8); line(3, 8, 13, 8); for (float x : { 3.0f, 8.0f, 13.0f }) { line(x, 8, x, 11); dl->AddCircle(at(x, 12.8f), 1.7f * u, col, 12, w); } }
		else if (name == "Sequence") { dl->AddRect(at(1.5f, 3.5f), at(14.5f, 12.5f), col, 1.0f, 0, w); for (float x : { 4.0f, 8.0f, 12.0f }) { dl->AddRectFilled(at(x - 1.0f, 1.5f), at(x + 1.0f, 3.5f), col); dl->AddRectFilled(at(x - 1.0f, 12.5f), at(x + 1.0f, 14.5f), col); } dl->AddTriangleFilled(at(6.5f, 5.5f), at(11, 8), at(6.5f, 10.5f), col); }
		else if (name == "Nav Mesh Volume") { dl->AddRect(at(1.5f, 1.5f), at(14.5f, 14.5f), col, 1.0f, 0, w); line(1.5f, 10, 6, 6); line(6, 6, 10, 9); line(10, 9, 14.5f, 4.5f); line(6, 6, 6, 14.5f); line(10, 9, 10, 14.5f); }
		else if (name == "Nav Modifier") { dl->AddRect(at(2, 2), at(14, 14), col, 1.0f, 0, w); line(2, 8, 8, 2); line(2, 14, 14, 2); line(8, 14, 14, 8); }
		else if (name == "Nav Link") { dl->AddCircleFilled(at(3, 12), 1.8f * u, col); dl->AddCircleFilled(at(13, 12), 1.8f * u, col); dl->AddBezierCubic(at(3, 12), at(4, 2), at(12, 2), at(13, 12), col, w); }
		else if (name == "Nav Obstacle") { dl->AddRectFilled(at(5, 4), at(11, 14), col, 1.0f); line(1, 14.5f, 15, 14.5f); }
		else if (name == "Nav Agent") { dl->AddCircle(at(5, 11), 3.0f * u, col, 14, w); line(8, 8, 13.5f, 2.5f); dl->AddTriangleFilled(at(14.5f, 1.5f), at(10, 3), at(13, 6), col); }
		else if (name == "Perception") { dl->AddBezierCubic(at(1, 8), at(5, 2.5f), at(11, 2.5f), at(15, 8), col, w); dl->AddBezierCubic(at(1, 8), at(5, 13.5f), at(11, 13.5f), at(15, 8), col, w); dl->AddCircleFilled(at(8, 8), 2.5f * u, col); }
		else if (name == "Interactable") { dl->AddCircle(at(8, 8), 6.2f * u, col, 24, w); dl->AddCircleFilled(at(8, 8), 2.6f * u, col); }
		else if (name == "Interactor") { dl->AddCircle(at(4, 8), 2.2f * u, col, 12, w); line(7.5f, 8, 14, 8); line(11, 5, 14, 8); line(11, 11, 14, 8); }
		else if (name == "Cloth") { for (int i = 0; i < 3; i++) { const float y = 3.5f + i * 4.5f; dl->AddBezierCubic(at(2, y), at(6, y - 2.5f), at(10, y + 2.5f), at(14, y), col, w); } line(2, 3.5f, 2, 12.5f); line(14, 3.5f, 14, 12.5f); line(8, 3.5f, 8, 12.5f); }
		else if (name == "Render Style") { dl->AddCircle(at(8, 8), 5.6f * size / 16.0f, col, 0, w); for (int i = 0; i < 3; i++) line(6.0f + i * 2.2f, 12.6f - i * 1.0f, 12.4f - i * 0.4f, 6.2f + i * 2.4f); }
		else if (name == "Water") { for (int i = 0; i < 3; i++) { const float y = 4.0f + i * 4.0f; dl->AddBezierCubic(at(1.5f, y), at(4, y - 3.0f), at(5.5f, y + 3.0f), at(8, y), col, w); dl->AddBezierCubic(at(8, y), at(10.5f, y - 3.0f), at(12, y + 3.0f), at(14.5f, y), col, w); } }
		else if (name == "Soft Body") { dl->AddBezierCubic(at(2.5f, 12.5f), at(1.5f, 5), at(5, 3), at(8, 3), col, w); dl->AddBezierCubic(at(8, 3), at(11, 3), at(14.5f, 5), at(13.5f, 12.5f), col, w); dl->AddBezierCubic(at(2.5f, 12.5f), at(5, 14.5f), at(11, 14.5f), at(13.5f, 12.5f), col, w); dl->AddBezierCubic(at(5, 6.5f), at(6, 5), at(7.5f, 5), at(8, 5.2f), col, w); }
		else if (name == "Destructible") { line(3, 3, 9, 2.5f); line(9, 2.5f, 7.5f, 6.5f); line(7.5f, 6.5f, 3, 7.5f); line(3, 7.5f, 3, 3); line(11, 3.5f, 14, 6); line(14, 6, 10, 9); line(10, 9, 11, 3.5f); line(3.5f, 10, 7.5f, 9); line(7.5f, 9, 9, 13.5f); line(9, 13.5f, 4, 13); line(4, 13, 3.5f, 10); }
		else if (name == "Ragdoll") { dl->AddCircle(at(8, 3.2f), 1.9f * u, col, 12, w); line(8, 5.2f, 8, 10); line(3.5f, 9, 8, 6.5f); line(8, 6.5f, 12.5f, 5); line(8, 10, 5, 14); line(8, 10, 12, 13); }
		else if (name == "Bone Attachment") { line(3, 13, 9, 7); dl->AddCircle(at(3, 13), 1.6f * u, col, 12, w); dl->AddRect(at(8, 2), at(14, 8), col, 1.0f * u, 0, w); }
		else if (name == "Joint") { dl->AddCircle(at(4, 12), 2.6f * u, col, 14, w); dl->AddCircle(at(12, 4), 2.6f * u, col, 14, w); line(6, 10, 10, 6); }
		else if (name == "Network Object") { line(8, 3.5f, 3.5f, 12); line(8, 3.5f, 12.5f, 12); line(3.5f, 12, 12.5f, 12); dl->AddCircleFilled(at(8, 3.5f), 2.1f * u, col); dl->AddCircleFilled(at(3.5f, 12), 2.1f * u, col); dl->AddCircleFilled(at(12.5f, 12), 2.1f * u, col); }
		else if (name == "Footsteps") { dl->AddRectFilled(at(3, 3), at(7, 9), col, 2.0f * u); dl->AddCircleFilled(at(5, 11.4f), 1.6f * u, col); dl->AddRectFilled(at(9.5f, 6), at(13.5f, 12), col, 2.0f * u); dl->AddCircleFilled(at(11.5f, 14.4f), 1.6f * u, col); }
		else if (name == "Music") { dl->AddCircleFilled(at(4.5f, 12), 2.3f * u, col); dl->AddCircleFilled(at(11.5f, 10.5f), 2.3f * u, col); line(6.6f, 12, 6.6f, 3.5f); line(13.6f, 10.5f, 13.6f, 2); dl->AddQuadFilled(at(6, 3.5f), at(14.2f, 2), at(14.2f, 4.5f), at(6, 6), col); }
		else if (name == "Audio Zone") { dl->AddCircle(at(8, 8), 6.4f * u, col, 24, w); dl->AddTriangleFilled(at(4.5f, 8), at(8.5f, 4.8f), at(8.5f, 11.2f), col); dl->PathArcTo(at(8, 8), 3.2f * u, -0.8f, 0.8f, 8); dl->PathStroke(col, 0, w); }
		else if (name == "Audio Parameter") { line(2, 12.5f, 6, 11); line(6, 11, 10, 4.5f); line(10, 4.5f, 14, 3.5f); dl->AddCircleFilled(at(10, 4.5f), 2.0f * u, col); line(2, 14.5f, 14, 14.5f); }
		else if (Has(name, "Audio")) {
			dl->AddTriangleFilled(at(2, 8), at(8, 3), at(8, 13), col); dl->AddRectFilled(at(1.5f, 6), at(5, 10), col);
			dl->PathArcTo(at(8, 8), 3.5f * u, -0.8f, 0.8f, 8); dl->PathStroke(col, 0, w);
			dl->PathArcTo(at(8, 8), 6.2f * u, -0.8f, 0.8f, 10); dl->PathStroke(col, 0, w);
		}
		else if (Has(name, "Character")) { dl->AddRect(at(5, 1.5f), at(11, 14.5f), col, 3.0f * u, 0, w); dl->AddCircleFilled(at(8, 5), 1.4f * u, col); }
		else if (Has(name, "Rigidbody")) { dl->AddCircle(at(8, 6), 4.2f * u, col, 20, w); line(8, 11, 8, 14.5f); dl->AddTriangleFilled(at(5.8f, 12.8f), at(10.2f, 12.8f), at(8, 15.6f), col); }
		else if (Has(name, "Circle") || Has(name, "Sphere")) { dl->AddCircle(at(8, 8), 5.8f * u, col, 24, w); if (Has(name, "Collider")) dl->AddEllipse(at(8, 8), ImVec2(5.8f * u, 2.2f * u), col, 0.0f, 20, w * 0.8f); }
		else if (Has(name, "Collider")) { dl->AddRect(at(2.5f, 2.5f), at(13.5f, 13.5f), col, 1.0f, 0, w); for (float x : { 2.5f, 13.5f }) for (float y : { 2.5f, 13.5f }) dl->AddCircleFilled(at(x, y), 1.6f * u, col); }
		else dl->AddRect(at(3, 3), at(13, 13), col, 2.0f, 0, w);
	}

	// ============================================================================
	// FILTER BAR
	// ============================================================================

	void ComponentDrawer::DrawFilterBar(const std::vector<ComponentCategory>& present) {
		s_Filter.ForceOpen = -1;
		const float h = ImGui::GetFrameHeight();

		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 2.0f * (h + 4.0f));
		ImGui::InputTextWithHint("##componentfilter", "Search components", s_Filter.Text, sizeof(s_Filter.Text));

		auto glyph = [&](const char* id, bool expand, const char* tip) {
			ImGui::SameLine(0.0f, 4.0f);
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const bool pressed = ImGui::InvisibleButton(id, ImVec2(h, h));
			const bool hov = ImGui::IsItemHovered();
			ImDrawList* dl = ImGui::GetWindowDrawList();
			if (hov) { dl->AddRectFilled(p, ImVec2(p.x + h, p.y + h), U32(ToImVec4(Colors::BgHover())), 4.0f); ImGui::SetTooltip("%s", tip); }
			const ImU32 c = U32(ToImVec4(hov ? Colors::TextPrimary() : Colors::TextSecondary()));
			const float cx = p.x + h * 0.5f, cy = p.y + h * 0.5f, s = h * 0.17f, d = expand ? 1.0f : -1.0f;
			for (float o : { -s * 1.2f, s * 1.2f }) {
				dl->AddLine(ImVec2(cx - s, cy + o - d * s * 0.5f), ImVec2(cx, cy + o + d * s * 0.5f), c, 1.5f);
				dl->AddLine(ImVec2(cx, cy + o + d * s * 0.5f), ImVec2(cx + s, cy + o - d * s * 0.5f), c, 1.5f);
			}
			return pressed;
		};
		if (glyph("##expand", true, "Expand every component")) s_Filter.ForceOpen = 1;
		if (glyph("##collapse", false, "Collapse every component")) s_Filter.ForceOpen = 0;

		if (present.size() < 3) { s_Filter.Category = ComponentCategory::All; return; }
		if (s_Filter.Category != ComponentCategory::All && std::find(present.begin(), present.end(), s_Filter.Category) == present.end())
			s_Filter.Category = ComponentCategory::All;

		// Category chips
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.0f, 2.0f));
		const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		bool first = true;
		auto chip = [&](ComponentCategory c) {
			const char* label = CategoryName(c);
			const float w = ImGui::CalcTextSize(label).x + 18.0f;
			if (!first && ImGui::GetItemRectMax().x + 4.0f + w <= right) ImGui::SameLine(0.0f, 4.0f);
			first = false;
			const bool on = s_Filter.Category == c;
			ImVec4 tint = CategoryColor(c);
			ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(tint.x, tint.y, tint.z, 0.24f) : ToImVec4(Colors::BgLight()));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(tint.x, tint.y, tint.z, 0.18f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(tint.x, tint.y, tint.z, 0.32f));
			ImGui::PushStyleColor(ImGuiCol_Text, on ? tint : ToImVec4(Colors::TextSecondary()));
			if (ImGui::Button(label)) s_Filter.Category = on ? ComponentCategory::All : c;
			ImGui::PopStyleColor(4);
		};
		chip(ComponentCategory::All);
		for (ComponentCategory c : present) chip(c);
		ImGui::PopStyleVar(2);
	}

	bool ComponentDrawer::IsFilteredOut(const std::string& name) {
		if (s_Filter.Category != ComponentCategory::All && CategoryOf(name) != s_Filter.Category) return true;
		return !ContainsNoCase(name, s_Filter.Text);
	}

	// ============================================================================
	// CARD
	// ============================================================================

	ComponentDrawResult ComponentDrawer::BeginCard(const std::string& name, bool canRemove) {
		ComponentDrawResult result;
		if (IsFilteredOut(name)) return result;

		const ImVec4 tint = CategoryColor(CategoryOf(name));
		PropertyCardOptions options;
		options.Tint = Color(tint.x, tint.y, tint.z, tint.w);
		options.DrawIcon = [name](ImDrawList* dl, ImVec2 pos, float size, ImU32 color) { DrawIcon(dl, name, pos, size, color); };
		options.ForceOpen = s_Filter.ForceOpen;
		options.MenuButton = canRemove;

		ImGui::PushID(name.c_str());   // the menu popup lives next to the card
		const PropertyCardState card = BeginPropertyCard(name.c_str(), options);
		if (card.MenuClicked) ImGui::OpenPopup("ComponentSettings");
		if (ContextMenu::Begin("ComponentSettings")) {
			if (ContextMenu::Item("Collapse all", Icon::ChevronRight)) s_Filter.ForceOpen = 0;
			if (ContextMenu::Item("Expand all", Icon::ChevronDown)) s_Filter.ForceOpen = 1;
			ImGui::Separator();
			if (ContextMenu::DangerItem("Remove component", Icon::Trash)) result.removeClicked = true;
			ContextMenu::End();
		}
		result.isOpen = card.Open;
		if (!card.Open) ImGui::PopID();
		return result;
	}

	void ComponentDrawer::End() {
		EndPropertyCard();
		ImGui::PopID();
	}

	void ComponentDrawer::DrawSectionHeader(const char* icon, const std::string& title) {
		(void)icon;
		if (ImGui::GetCursorPosY() > 24.0f) ImGui::Dummy(ImVec2(0.0f, 4.0f));
		ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 0.0f);
		{
			ScopedColor textColor(ImGuiCol_Text, ComponentStyle::HeaderColor());
			ImGui::TextUnformatted(title.c_str());
		}
		ImGui::PopFont();
		const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
		const float y = (mn.y + mx.y) * 0.5f + 1.0f, right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
		if (right > mx.x + 10.0f) ImGui::GetWindowDrawList()->AddLine(ImVec2(mx.x + 8.0f, y), ImVec2(right, y), U32(ToImVec4(Colors::BorderLight())));
	}

	// Rows already line up: sections are told apart by their header
	void ComponentDrawer::BeginIndent() {}
	void ComponentDrawer::EndIndent() {}

	bool ComponentDrawer::BeginInfoCard(const std::string& id, float height) {
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ToImVec4(ComponentStyle::BgDark()));
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f);
		return ImGui::BeginChild(id.c_str(), ImVec2(-1, height), true,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	}

	void ComponentDrawer::EndInfoCard() {
		ImGui::EndChild();
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();
	}

	void ComponentDrawer::DrawDropZone(const std::string& text, const Size& size) {
		ImGui::PushStyleColor(ImGuiCol_Button, ToImVec4(ComponentStyle::BgDark()));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ToImVec4(Colors::BgHover()));
		ImGui::PushStyleColor(ImGuiCol_Border, ToImVec4(Colors::BorderLight()));
		ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(Colors::TextSecondary()));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);

		ImGui::Button(text.c_str(), ToImVec2(size));

		ImGui::PopStyleVar();
		ImGui::PopStyleColor(4);
	}

	bool ComponentDrawer::AcceptDropPayload(const char* payloadType, void** outData) {
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(payloadType)) {
				*outData = payload->Data;
				ImGui::EndDragDropTarget();
				return true;
			}
			ImGui::EndDragDropTarget();
		}
		return false;
	}

	void ComponentDrawer::BeginPropertyGrid() {
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.0f, 4.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 5.0f));
		ImGui::PushStyleColor(ImGuiCol_FrameBg, ToImVec4(Colors::BgDark().Darker(0.02f)));
		ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ToImVec4(Colors::BgDark().Lighter(0.02f)));
	}

	void ComponentDrawer::EndPropertyGrid() {
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar(2);
	}

} // namespace Lunex::UI
