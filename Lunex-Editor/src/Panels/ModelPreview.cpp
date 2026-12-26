#include "stpch.h"
#include "ModelPreview.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Renderer/MaterialPreviewRenderer.h"
#include "Resources/Mesh/Model.h"
#include "UI/UICore.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kPersonHeight = 1.8f;

		std::string Length(float meters) {
			char text[32];
			if (meters >= 1000.0f) snprintf(text, sizeof(text), "%.2f km", meters / 1000.0f);
			else if (meters >= 1.0f) snprintf(text, sizeof(text), "%.2f m", meters);
			else if (meters >= 0.01f) snprintf(text, sizeof(text), "%.1f cm", meters * 100.0f);
			else snprintf(text, sizeof(text), "%.2f mm", meters * 1000.0f);
			return text;
		}

		bool Toggle(const char* label, bool& value, const char* tooltip) {
			ImGui::PushStyleColor(ImGuiCol_Button, value ? UI::Colors::Primary().WithAlpha(0.85f).ToImVec4() : ImVec4(0.0f, 0.0f, 0.0f, 0.45f));
			const bool pressed = ImGui::Button(label);
			ImGui::PopStyleColor();
			if (pressed) value = !value;
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
			return pressed;
		}
	}

	ModelPreview::ModelPreview() = default;
	ModelPreview::~ModelPreview() = default;

	void ModelPreview::SetModel(Ref<Model> model, std::vector<Ref<MaterialAsset>> materials) {
		m_Model = std::move(model);
		m_Materials = std::move(materials);
		if (m_Model) MaterialPreviewRenderer::ComputeModelBounds(m_Model, m_FileMin, m_FileMax);
	}

	void ModelPreview::Clear() {
		m_Model = nullptr;
		m_Materials.clear();
		if (m_Renderer) { m_Renderer->SetPreviewModel(Model::CreateSphere(4)); m_Renderer->SetSubmeshMaterials({}); }
		m_Yaw = 0.6f; m_Pitch = 0.35f; m_Zoom = 1.0f;
		m_Pan = glm::vec2(0.0f);
	}

	void ModelPreview::Draw(const glm::mat4& transform, const ImVec2& size, bool useMaterials) {
		m_Origin = ImGui::GetCursorScreenPos();
		m_Size = ImVec2(std::max(size.x, 64.0f), std::max(size.y, 64.0f));
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 end(m_Origin.x + m_Size.x, m_Origin.y + m_Size.y);
		dl->AddRectFilled(m_Origin, end, UI::Colors::BgDark().ToImU32(), 4.0f);
		if (!m_Model) { ImGui::Dummy(m_Size); return; }

		if (!m_Renderer) {
			m_Renderer = CreateScope<MaterialPreviewRenderer>();
			m_Renderer->SetAutoRotate(false);
			m_Renderer->SetBackgroundColor(glm::vec4(0.13f, 0.13f, 0.14f, 1.0f));
			m_Gray = CreateRef<MaterialAsset>("Import Preview");
			m_Gray->SetAlbedo(glm::vec4(0.62f, 0.62f, 0.64f, 1.0f));
			m_Gray->SetRoughness(0.6f);
		}

		// Box of the model once transformed
		m_Min = glm::vec3(FLT_MAX); m_Max = glm::vec3(-FLT_MAX);
		for (int i = 0; i < 8; i++) {
			const glm::vec3 corner((i & 1) ? m_FileMax.x : m_FileMin.x, (i & 2) ? m_FileMax.y : m_FileMin.y, (i & 4) ? m_FileMax.z : m_FileMin.z);
			const glm::vec3 p = glm::vec3(transform * glm::vec4(corner, 1.0f));
			m_Min = glm::min(m_Min, p); m_Max = glm::max(m_Max, p);
		}
		const float radius = std::max(glm::length(m_Max - m_Min) * 0.5f, 1e-6f);
		const float aspect = m_Size.x / m_Size.y;
		// With the person whole, unless it would leave the model small
		float shown = radius;
		if (m_ShowPerson && radius > 0.35f) {
			const float half = glm::length(glm::vec2(m_Max.x - m_Min.x, m_Max.z - m_Min.z)) * 0.5f;
			shown = std::max({ radius, (kPersonHeight + 0.25f - (m_Max.y - m_Min.y) * 0.5f) / 1.1f, (half + 0.7f) / (1.1f * std::max(aspect, 1.0f)) });
		}
		const float distance = shown / std::sin(glm::radians(MaterialPreviewRenderer::kFieldOfView) * 0.5f) * 1.15f / std::min(aspect, 1.0f) * m_Zoom;

		HandleMouse(distance);

		// The camera stays and the model turns, so the light is always on the side one sees
		const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), m_Pitch, glm::vec3(1, 0, 0)) * glm::rotate(glm::mat4(1.0f), -m_Yaw, glm::vec3(0, 1, 0));
		const glm::mat4 place = glm::translate(glm::mat4(1.0f), glm::vec3(m_Pan * radius, 0.0f)) * turn * glm::translate(glm::mat4(1.0f), -(m_Min + m_Max) * 0.5f);
		const float nearClip = std::max(distance - radius * 1.6f, distance * 0.01f), farClip = distance + radius * 2.5f;
		m_ViewProjection = glm::perspective(glm::radians(MaterialPreviewRenderer::kFieldOfView), aspect, nearClip, farClip) *
			glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -distance)) * place;
		const glm::mat3 back = glm::transpose(glm::mat3(turn));
		m_Right = back * glm::vec3(1, 0, 0);
		m_Toward = back * glm::vec3(0, 0, 1);

		const bool colored = useMaterials && m_ShowMaterials && !m_Materials.empty();
		m_Renderer->SetResolution(static_cast<uint32_t>(m_Size.x), static_cast<uint32_t>(m_Size.y));
		m_Renderer->SetPreviewModel(m_Model);
		m_Renderer->SetSubmeshMaterials(colored ? m_Materials : std::vector<Ref<MaterialAsset>>{});
		m_Renderer->SetView(place * transform, distance, nearClip, farClip);
		m_Renderer->RenderPreview(m_Gray);
		if (const uint32_t image = m_Renderer->GetPreviewTextureID())
			dl->AddImageRounded((ImTextureID)(intptr_t)image, m_Origin, end, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 4.0f);

		dl->PushClipRect(m_Origin, end, true);
		if (m_ShowPerson) DrawPerson(dl);
		if (m_ShowSize) DrawSize(dl);
		dl->PopClipRect();

		// What is shown
		const ImVec2 after = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos(ImVec2(m_Origin.x + 8.0f, m_Origin.y + 8.0f));
		ImGui::BeginDisabled(!useMaterials || m_Materials.empty());
		Toggle("Materials", m_ShowMaterials, "The materials of the file, or plain gray to look at the shape");
		ImGui::EndDisabled();
		ImGui::SameLine(0, 4);
		Toggle("Size", m_ShowSize, "The size it will have in the scene");
		ImGui::SameLine(0, 4);
		Toggle("Person", m_ShowPerson, "Someone 1.80 m tall next to it");
		ImGui::SetCursorScreenPos(after);
		ImGui::Dummy(ImVec2(0, 0));
	}

	void ModelPreview::HandleMouse(float distance) {
		(void)distance;
		ImGui::SetNextItemAllowOverlap();
		ImGui::InvisibleButton("##ModelPreview", m_Size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const ImGuiIO& io = ImGui::GetIO();
		if (ImGui::IsItemActive()) {
			if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f) && !io.KeyShift) {
				m_Yaw -= io.MouseDelta.x * 0.01f;
				m_Pitch = std::clamp(m_Pitch + io.MouseDelta.y * 0.01f, -1.55f, 1.55f);
			}
			else m_Pan += glm::vec2(io.MouseDelta.x, -io.MouseDelta.y) * (2.2f * m_Zoom / m_Size.y);
		}
		if (!ImGui::IsItemHovered()) return;
		if (io.MouseWheel != 0.0f) m_Zoom = std::clamp(m_Zoom * std::pow(0.88f, io.MouseWheel), 0.05f, 20.0f);
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { m_Yaw = 0.6f; m_Pitch = 0.35f; m_Zoom = 1.0f; m_Pan = glm::vec2(0.0f); }
	}

	// ============================================================================
	// OVER THE IMAGE
	// ============================================================================

	bool ModelPreview::Project(const glm::vec3& point, ImVec2& out) const {
		const glm::vec4 clip = m_ViewProjection * glm::vec4(point, 1.0f);
		if (clip.w <= 1e-6f) return false;
		out = ImVec2(m_Origin.x + (clip.x / clip.w * 0.5f + 0.5f) * m_Size.x, m_Origin.y + (0.5f - clip.y / clip.w * 0.5f) * m_Size.y);
		return true;
	}

	void ModelPreview::Line(ImDrawList* dl, const glm::vec3& a, const glm::vec3& b, ImU32 color, float thickness) const {
		ImVec2 p, q;
		if (Project(a, p) && Project(b, q)) dl->AddLine(p, q, color, thickness);
	}

	void ModelPreview::Label(ImDrawList* dl, const glm::vec3& at, ImU32 color, const char* text) const {
		ImVec2 p;
		if (!Project(at, p)) return;
		const ImVec2 size = ImGui::CalcTextSize(text);
		p.x = std::clamp(p.x - size.x * 0.5f, m_Origin.x + 6.0f, m_Origin.x + m_Size.x - size.x - 6.0f);
		p.y = std::clamp(p.y - size.y * 0.5f, m_Origin.y + 6.0f, m_Origin.y + m_Size.y - size.y - 6.0f);
		dl->AddRectFilled(ImVec2(p.x - 5.0f, p.y - 2.0f), ImVec2(p.x + size.x + 5.0f, p.y + size.y + 2.0f), IM_COL32(12, 12, 13, 215), 3.0f);
		dl->AddText(p, color, text);
	}

	// The three edges of the box on the side of the camera, with their lengths
	void ModelPreview::DrawSize(ImDrawList* dl) const {
		const float x = m_Toward.x >= 0.0f ? m_Max.x : m_Min.x, z = m_Toward.z >= 0.0f ? m_Max.z : m_Min.z;
		const float otherX = m_Min.x + m_Max.x - x, otherZ = m_Min.z + m_Max.z - z;
		const glm::vec3 size = m_Max - m_Min;
		const ImU32 faint = IM_COL32(255, 255, 255, 40);
		Line(dl, { x, m_Min.y, otherZ }, { otherX, m_Min.y, otherZ }, faint, 1.0f);
		Line(dl, { otherX, m_Min.y, z }, { otherX, m_Min.y, otherZ }, faint, 1.0f);

		const ImU32 red = UI::Colors::AxisX().ToImU32(), green = UI::Colors::AxisY().ToImU32(), blue = UI::Colors::AxisZ().ToImU32();
		Line(dl, { m_Min.x, m_Min.y, z }, { m_Max.x, m_Min.y, z }, red, 2.0f);
		Line(dl, { x, m_Min.y, m_Min.z }, { x, m_Min.y, m_Max.z }, blue, 2.0f);
		// The height goes on the outline: the corner furthest to the left
		glm::vec3 side(m_Min);
		float best = FLT_MAX;
		for (const glm::vec3& corner : { glm::vec3(m_Min.x, m_Min.y, m_Min.z), glm::vec3(m_Max.x, m_Min.y, m_Min.z), glm::vec3(m_Min.x, m_Min.y, m_Max.z), glm::vec3(m_Max.x, m_Min.y, m_Max.z) }) {
			const float at = glm::dot(corner, m_Right);
			if (at < best) { best = at; side = corner; }
		}
		Line(dl, side, { side.x, m_Max.y, side.z }, green, 2.0f);

		Label(dl, { (m_Min.x + m_Max.x) * 0.5f, m_Min.y, z }, IM_COL32_WHITE, Length(size.x).c_str());
		Label(dl, { x, m_Min.y, (m_Min.z + m_Max.z) * 0.5f }, IM_COL32_WHITE, Length(size.z).c_str());
		Label(dl, { side.x, (m_Min.y + m_Max.y) * 0.5f, side.z }, IM_COL32_WHITE, Length(size.y).c_str());
	}

	// Flat and facing the camera, standing where the model stands
	void ModelPreview::DrawPerson(ImDrawList* dl) const {
		const glm::vec3 center = (m_Min + m_Max) * 0.5f;
		float half = 0.0f;   // of the model, across the screen
		for (int i = 0; i < 4; i++)
			half = std::max(half, glm::dot(glm::vec3((i & 1) ? m_Max.x : m_Min.x, 0.0f, (i & 2) ? m_Max.z : m_Min.z) - glm::vec3(center.x, 0.0f, center.z), m_Right));
		const glm::vec3 across = glm::normalize(glm::vec3(m_Right.x, 0.0f, m_Right.z));
		const glm::vec3 feet = glm::vec3(center.x, m_Min.y, center.z) + across * (half * 1.05f + 0.35f);

		ImVec2 bottom, top;
		if (!Project(feet, bottom) || !Project(feet + glm::vec3(0, kPersonHeight, 0), top)) return;
		const float pixels = bottom.y - top.y;
		if (pixels < 3.0f || pixels > m_Size.y * 40.0f) return;   // a speck, or only a leg

		// Rounded strokes of one opaque color, so where they overlap does not show
		const float meter = pixels / kPersonHeight;
		const UI::Color accent = UI::Colors::Primary();
		const ImU32 fill = UI::Color(accent.r * 0.62f, accent.g * 0.62f, accent.b * 0.62f, 1.0f).ToImU32();
		auto at = [&](float x, float y) { return ImVec2(bottom.x + x * meter, bottom.y - y * meter); };
		auto limb = [&](ImVec2 from, ImVec2 to, float width) {
			dl->AddLine(from, to, fill, width * meter);
			dl->AddCircleFilled(from, width * 0.5f * meter, fill, 20);
			dl->AddCircleFilled(to, width * 0.5f * meter, fill, 20);
		};
		dl->AddCircleFilled(at(0.0f, 1.68f), 0.12f * meter, fill, 32);
		limb(at(0.0f, 1.44f), at(0.0f, 1.58f), 0.11f);                                       // neck
		dl->AddRectFilled(at(-0.21f, 1.47f), at(0.21f, 0.90f), fill, 0.09f * meter);         // trunk
		for (float side : { -1.0f, 1.0f }) {
			limb(at(side * 0.245f, 1.40f), at(side * 0.285f, 0.86f), 0.10f);                 // arm
			limb(at(side * 0.115f, 0.95f), at(side * 0.115f, 0.08f), 0.16f);                 // leg
		}
		if (pixels > 40.0f) Label(dl, feet + glm::vec3(0, kPersonHeight + 0.12f, 0), UI::Colors::TextSecondary().ToImU32(), "1.80 m");
	}

}
