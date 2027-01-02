#include "stpch.h"
#include "ModelPreview.h"

#include "Assets/Materials/MaterialAsset.h"
#include "RHI/RHI.h"
#include "Renderer/MaterialPreviewRenderer.h"
#include "Resources/Mesh/Model.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Icons/Icons.h"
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
		m_Detail.Clear();
		PlayClip(-1);
		if (m_Model && !m_Held && !m_Framed) MaterialPreviewRenderer::ComputeModelBounds(m_Model, m_FileMin, m_FileMax);
	}

	void ModelPreview::Hold(bool hold) {
		if (m_Held && !hold && m_Model && !m_Framed) MaterialPreviewRenderer::ComputeModelBounds(m_Model, m_FileMin, m_FileMax);
		m_Held = hold;
	}

	bool ModelPreview::RayAt(const ImVec2& mouse, glm::vec3& from, glm::vec3& along) const {
		if (!m_Drawn) return false;
		const glm::vec2 at((mouse.x - m_Origin.x) / m_Size.x * 2.0f - 1.0f, 1.0f - (mouse.y - m_Origin.y) / m_Size.y * 2.0f);
		const glm::mat4 back = glm::inverse(m_ViewProjection);
		const glm::vec4 a = back * glm::vec4(at, -1.0f, 1.0f), b = back * glm::vec4(at, 1.0f, 1.0f);
		from = glm::vec3(a) / a.w;
		along = glm::normalize(glm::vec3(b) / b.w - from);
		return true;
	}

	void ModelPreview::Clear() {
		m_Model = nullptr;
		m_Materials.clear();
		m_Detail.Clear();
		PlayClip(-1);
		m_Distance = 0.0f;
		m_Drawn = false;
		if (m_Renderer) { m_Renderer->SetPreviewModel(Model::CreateSphere(4)); m_Renderer->SetSubmeshMaterials({}); }
		LookAgain();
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
		if (m_Spin != 0.0f && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Yaw += glm::radians(m_Spin) * ImGui::GetIO().DeltaTime;
		const bool outdoors = m_Outdoors.On && RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
		const float ground = m_Min.y < 0.0f && m_Max.y > 0.0f ? 0.0f : m_Min.y;
		// (over the ground, not under it)
		if (outdoors && m_Outdoors.Ground) m_Pitch = std::max(m_Pitch, std::asin(glm::clamp((ground + distance * 0.02f - (m_Min.y + m_Max.y) * 0.5f) / distance, -1.0f, 1.0f)));

		// The camera stays and the model turns, so the light is always on the side one sees
		const glm::mat4 turn = glm::rotate(glm::mat4(1.0f), m_Pitch, glm::vec3(1, 0, 0)) * glm::rotate(glm::mat4(1.0f), -m_Yaw, glm::vec3(0, 1, 0));
		const glm::mat4 place = glm::translate(glm::mat4(1.0f), glm::vec3(m_Pan * radius, 0.0f)) * turn * glm::translate(glm::mat4(1.0f), -(m_Min + m_Max) * 0.5f);
		const float nearClip = outdoors ? distance * 0.02f : std::max(distance - radius * 1.6f, distance * 0.01f), farClip = outdoors ? std::max(distance + radius * 8.0f, 600.0f) : distance + radius * 2.5f;
		m_ViewProjection = glm::perspective(glm::radians(MaterialPreviewRenderer::kFieldOfView), aspect, nearClip, farClip) *
			glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -distance)) * place;
		const glm::mat3 back = glm::transpose(glm::mat3(turn));
		m_Right = back * glm::vec3(1, 0, 0);
		m_Toward = back * glm::vec3(0, 0, 1);

		const bool colored = useMaterials && m_ShowMaterials && !m_Materials.empty();
		// (leaves and twigs are thinner than a pixel: outdoors each one is the middle of several)
		const float finer = outdoors ? std::clamp(std::sqrt(4.0e6f / std::max(m_Size.x * m_Size.y, 1.0f)), 1.0f, 2.0f) : 1.0f;
		m_Renderer->SetResolution(static_cast<uint32_t>(m_Size.x * finer), static_cast<uint32_t>(m_Size.y * finer));
		const float scale = std::cbrt(std::abs(glm::determinant(glm::mat3(transform))));
		if (m_ShowDetail && !m_Detail.HasModel()) m_Detail.Start(m_Model);
		m_Renderer->SetPreviewModel(m_ShowDetail ? m_Detail.At(m_Distance, scale) : m_Model);
		glm::vec3 walked = glm::mat3(transform) * UpdatePose();
		walked.y = 0.0f;   // it stays in the picture, but it jumps
		m_Renderer->SetWireframe(m_ShowTriangles);
		m_Renderer->SetSubmeshMaterials(colored ? m_Materials : std::vector<Ref<MaterialAsset>>{});
		m_Renderer->SetView(place * glm::translate(glm::mat4(1.0f), -walked) * transform, distance, nearClip, farClip);
		if (outdoors) {
			// There the camera moves, not the world
			MaterialPreviewRenderer::Stage stage;
			stage.View = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -distance)) * place;
			stage.Near = nearClip; stage.Far = farClip;
			stage.Ground = m_Outdoors.Ground;
			stage.GroundHeight = ground;
			stage.GroundSize = std::max(radius * 14.0f, 40.0f);
			if (glm::length(m_Outdoors.Wind) > 0.01f) {
				m_AirTime = std::fmod(m_AirTime + ImGui::GetIO().DeltaTime, 7200.0);
				const glm::vec4 now(m_Outdoors.Wind, static_cast<float>(m_AirTime));
				const glm::vec4 before = m_Air ? (*m_Air)[0][0] : now;
				m_Air = std::make_shared<std::vector<glm::mat4>>(1, glm::mat4(0.0f));   // (the frame before still has its own)
				(*m_Air)[0][0] = now; (*m_Air)[0][1] = before;
				stage.Wind = m_Air;
			}
			m_Renderer->SetView(glm::translate(glm::mat4(1.0f), -walked) * transform, distance, nearClip, farClip);
			m_Renderer->SetStage(stage);
		}
		else m_Renderer->SetStage(std::nullopt);
		m_Renderer->RenderPreview(m_Gray);
		if (const uint32_t image = m_Renderer->GetPreviewTextureID())
			dl->AddImageRounded((ImTextureID)(intptr_t)image, m_Origin, end, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 4.0f);

		dl->PushClipRect(m_Origin, end, true);
		for (const auto& draw : m_After) draw(dl);
		m_After.clear();
		m_Drawn = true;
		if (m_ShowPerson) DrawPerson(dl);
		if (m_ShowSize) DrawSize(dl);
		dl->PopClipRect();

		// What is shown
		const ImVec2 after = ImGui::GetCursorScreenPos();
		ImGui::SetCursorScreenPos(ImVec2(m_Origin.x + 8.0f, m_Origin.y + 8.0f));
		if (m_ShowButtons) {
		ImGui::BeginDisabled(!useMaterials || m_Materials.empty());
		Toggle("Materials", m_ShowMaterials, "The materials of the file, or plain gray to look at the shape");
		ImGui::EndDisabled();
		ImGui::SameLine(0, 4);
		Toggle("Size", m_ShowSize, "The size it will have in the scene");
		ImGui::SameLine(0, 4);
		Toggle("Person", m_ShowPerson, "Someone 1.80 m tall next to it");
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {   // (OpenGL draws every triangle at any distance)
			ImGui::SameLine(0, 4);
			Toggle("Triangles", m_ShowTriangles, "The edges of its triangles");
			ImGui::SameLine(0, 4);
			Toggle("Distance", m_ShowDetail, "How it is drawn from far away: with fewer triangles, where the difference is less than a pixel");
		}
		}
		float bottom = m_Origin.y + m_Size.y - ImGui::GetTextLineHeight() - 14.0f;   // (over the line of help)
		if (m_ShowDetail) DrawDetailBar(scale, bottom);
		if (Clip()) DrawClipBar(bottom);
		ImGui::SetCursorScreenPos(after);
		ImGui::Dummy(ImVec2(0, 0));
	}

	// ============================================================================
	// CLIPS AND DISTANCE
	// ============================================================================

	const AnimationClip* ModelPreview::Clip() const {
		return m_Model && m_Clip >= 0 && m_Clip < static_cast<int>(m_Model->GetAnimations().size()) ? m_Model->GetAnimations()[m_Clip].get() : nullptr;
	}

	void ModelPreview::PlayClip(int index) {
		m_Clip = index;
		m_Playing = index >= 0;
		m_Time = 0.0f;
	}

	glm::vec3 ModelPreview::UpdatePose() {
		std::vector<glm::mat4> bones = m_Bones;
		glm::vec3 moved(0.0f);
		const AnimationClip* clip = Clip();
		if (clip && m_Model->IsSkinned()) {
			const float length = clip->GetDurationSeconds();
			if (m_Playing) m_Time += ImGui::GetIO().DeltaTime;
			if (m_Playing && length > 0.0f) m_Time = std::fmod(m_Time, length);
			const Skeleton& skeleton = *m_Model->GetSkeleton();
			std::vector<NodeTRS> local;
			std::vector<glm::mat4> nodes;
			AnimationSampler::SampleLocalPose(skeleton, clip, m_Time, false, local);
			AnimationSampler::ComputePalette(skeleton, local, bones, &nodes);
			for (size_t i = 0; i < nodes.size(); i++)
				if (const int bone = skeleton.Nodes[i].BoneIndex; bone >= 0)
					moved += glm::vec3(nodes[i][3]) - glm::vec3(glm::inverse(skeleton.BoneOffsets[bone])[3]);
			moved /= static_cast<float>(skeleton.GetBoneCount());
		}
		m_Renderer->SetPose(std::move(bones));
		return moved;
	}

	void ModelPreview::DrawClipBar(float& bottom) {
		const AnimationClip& clip = *Clip();
		const float height = ImGui::GetFrameHeight(), length = std::max(clip.GetDurationSeconds(), 0.001f);
		bottom -= height + 4.0f;
		ImGui::SetCursorScreenPos(ImVec2(m_Origin.x + 8.0f, bottom));
		if (UI::IconButton("##clip", m_Playing ? UI::Icon::Pause : UI::Icon::Play, { .Size = height, .Tooltip = m_Playing ? "Pause" : "Play" })) m_Playing = !m_Playing;
		ImGui::SameLine(0, 6);
		ImGui::SetNextItemWidth(m_Size.x - height - 22.0f);
		char text[160];
		snprintf(text, sizeof(text), "%s   %%.2f / %.2f s", clip.Name.size() < 80 && clip.Name.find('%') == std::string::npos ? clip.Name.c_str() : "Clip", length);
		if (UI::SliderFloat("##time", &m_Time, 0.0f, length, text)) m_Playing = false;
	}

	void ModelPreview::DrawDetailBar(float scale, float& bottom) {
		const float height = ImGui::GetFrameHeight();
		bottom -= height + 4.0f;
		ImGui::SetCursorScreenPos(ImVec2(m_Origin.x + 8.0f, bottom));
		if (!m_Detail.IsReady()) { ImGui::TextDisabled("Making the levels of detail..."); return; }
		const float last = m_Detail.LastChange(scale);
		if (last <= 0.0f) { ImGui::TextDisabled("It cannot be simplified, or it is too small to be worth it: it is always drawn whole"); return; }
		char text[128];
		const size_t full = std::max<size_t>(m_Detail.GetFullTriangles(), 1);
		snprintf(text, sizeof(text), "%zu triangles (%.0f%%)", m_Detail.GetTriangles(), 100.0 * m_Detail.GetTriangles() / full);
		const float room = ImGui::CalcTextSize("00000000 triangles (100%)").x;
		ImGui::SetNextItemWidth(m_Size.x - room - 28.0f);
		UI::SliderFloat("##distance", &m_Distance, 0.0f, last * 1.25f, "Seen from %.1f m", ImGuiSliderFlags_Logarithmic);
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("On a screen of 1080 lines. It is kept large here to see what is lost");
		ImGui::SameLine(0, 8);
		ImGui::TextUnformatted(text);
	}

	void ModelPreview::HandleMouse(float distance) {
		(void)distance;
		ImGui::SetNextItemAllowOverlap();
		ImGui::InvisibleButton("##ModelPreview", m_Size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const ImGuiIO& io = ImGui::GetIO();
		const bool grabbed = Grab && Grab();
		if (ImGui::IsItemActivated()) m_Taken = grabbed;
		m_Clicked = ImGui::IsItemDeactivated() && !m_Taken && io.MouseDragMaxDistanceSqr[0] < 16.0f && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
		if (ImGui::IsItemActive() && !m_Taken) {
			const ImGuiMouseButton turns = m_LeftIsFree && !io.KeyAlt ? ImGuiMouseButton_Right : ImGuiMouseButton_Left;
			if (ImGui::IsMouseDragging(turns, 0.0f) && !io.KeyShift) {
				m_Yaw -= io.MouseDelta.x * 0.01f;
				m_Pitch = std::clamp(m_Pitch + io.MouseDelta.y * 0.01f, -1.55f, 1.55f);
			}
			else m_Pan += glm::vec2(io.MouseDelta.x, -io.MouseDelta.y) * (2.2f * m_Zoom / m_Size.y);
		}
		if (!ImGui::IsItemHovered()) return;
		if (io.MouseWheel != 0.0f) m_Zoom = std::clamp(m_Zoom * std::pow(0.88f, io.MouseWheel), 0.05f, 20.0f);
		if (!m_LeftIsFree && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) LookAgain();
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
