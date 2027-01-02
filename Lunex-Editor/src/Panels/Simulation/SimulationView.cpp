#include "stpch.h"
#include "SimulationPanel.h"

#include "RHI/RHI.h"
#include "Renderer/Texture.h"
#include "Simulation/SimAsset.h"
#include "Simulation/SimGraph.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Input/Shortcuts.h"
#include "UI/LunexUI.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

// The view of the simulation and what is drawn over it

namespace Lunex {

	using namespace Graph;

	namespace {
		const ImU32 kBoxColor = IM_COL32(150, 160, 180, 110), kShapeColor = IM_COL32(255, 170, 60, 220);
		const ImU32 kAxisColors[3] = { IM_COL32(235, 80, 80, 255), IM_COL32(110, 210, 90, 255), IM_COL32(80, 140, 240, 255) };

		struct Wire {
			const ViewportProjection& Projection;
			ImDrawList* List;
			glm::mat4 World{ 1.0f };
			ImU32 Color = kShapeColor;

			void Line(const glm::vec3& a, const glm::vec3& b) const {
				const auto p = Projection.WorldToScreen(glm::vec3(World * glm::vec4(a, 1.0f)));
				const auto q = Projection.WorldToScreen(glm::vec3(World * glm::vec4(b, 1.0f)));
				if (p && q) List->AddLine(ToImVec2(*p), ToImVec2(*q), Color, 1.5f);
			}
			// An ellipse on the plane of axes a and b
			void Round(const glm::vec3& middle, const glm::vec3& a, const glm::vec3& b) const {
				constexpr int kParts = 32;
				glm::vec3 last = middle + a;
				for (int i = 1; i <= kParts; i++) {
					const float t = glm::two_pi<float>() * i / kParts;
					const glm::vec3 next = middle + a * std::cos(t) + b * std::sin(t);
					Line(last, next);
					last = next;
				}
			}
			void Box(const glm::vec3& low, const glm::vec3& high) const {
				for (int i = 0; i < 4; i++) {
					const float x = i & 1 ? high.x : low.x, y = i & 2 ? high.y : low.y;
					Line({ x, y, low.z }, { x, y, high.z });
					const float u = i & 1 ? high.y : low.y, v = i & 2 ? high.z : low.z;
					Line({ low.x, u, v }, { high.x, u, v });
					const float s = i & 1 ? high.x : low.x, w = i & 2 ? high.z : low.z;
					Line({ s, low.y, w }, { s, high.y, w });
				}
			}
			void Shape(const Sim::ShapeOp& op) {
				const glm::mat4 was = World;
				World = was * glm::inverse(op.ToShape);
				const glm::vec3 h(op.Size);
				const glm::vec3 x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
				const auto sides = [&](float radius, float top, float bottom) {
					for (const glm::vec3& side : { x, -x, z, -z }) Line(side * radius + y * top, side * radius + y * bottom);
				};
				switch (static_cast<int>(op.Size.w)) {
					case Sim::ShapeOp::Sphere: Round({}, x * h.x, y * h.y); Round({}, x * h.x, z * h.z); Round({}, y * h.y, z * h.z); break;
					case Sim::ShapeOp::Box: Box(-h, h); break;
					case Sim::ShapeOp::Cylinder:
						Round(y * h.y, x * h.x, z * h.z); Round(-y * h.y, x * h.x, z * h.z);
						for (const glm::vec3& side : { x * h.x, -x * h.x, z * h.z, -z * h.z }) Line(side + y * h.y, side - y * h.y);
						break;
					case Sim::ShapeOp::Capsule: {
						const float l = std::max(h.y - h.x, 0.0f);
						Round(y * l, x * h.x, z * h.x); Round(-y * l, x * h.x, z * h.x);
						Round(y * l, x * h.x, y * h.x); Round(-y * l, z * h.x, y * h.x);
						sides(h.x, l, -l);
						break;
					}
					case Sim::ShapeOp::Cone:
						Round(-y * h.y, x * h.x, z * h.x);
						for (const glm::vec3& side : { x, -x, z, -z }) Line(side * h.x - y * h.y, y * h.y);
						break;
					case Sim::ShapeOp::Torus:
						Round({}, x * (h.x + h.y), z * (h.x + h.y)); Round({}, x * std::max(h.x - h.y, 0.0f), z * std::max(h.x - h.y, 0.0f));
						for (const glm::vec3& side : { x, -x, z, -z }) Round(side * h.x, side * h.y, y * h.y);
						break;
					default: break;
				}
				World = was;
			}
		};
	}

	void SimulationPanel::DrawView(const ImVec2& size) {
		const ImVec2 origin = ImGui::GetCursorScreenPos(), end(origin.x + size.x, origin.y + size.y);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		m_ViewSize = size;
		dl->AddRectFilled(origin, end, IM_COL32(24, 25, 29, 255));
		if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) {
			dl->AddText(ImVec2(origin.x + 14.0f, origin.y + 14.0f), UI::Colors::Warning().ToImU32(), "Simulations run on Vulkan only");
			ImGui::Dummy(size);
			return;
		}
		if (const Ref<Texture2D>& picture = m_Stage->Picture())
			dl->AddImage((ImTextureID)(intptr_t)picture->GetRendererID(), origin, end, ImVec2(0, 1), ImVec2(1, 0));

		ImGui::SetNextItemAllowOverlap();
		ImGui::InvisibleButton("##view", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool active = ImGui::IsItemActive(), hovered = ImGui::IsItemHovered();
		const ImGuiIO& io = ImGui::GetIO();

		const ViewportProjection projection = m_Stage->Projection({ ToVec2(origin), ToVec2(end) });
		dl->PushClipRect(origin, end, true);
		DrawOverlays(projection, dl);
		dl->PopClipRect();

		if (m_Axis < 0 && active) {
			if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) m_Stage->Pan(-io.MouseDelta.x / size.y, io.MouseDelta.y / size.y);
			else m_Stage->Orbit(-io.MouseDelta.x * 0.008f, io.MouseDelta.y * 0.008f);
		}
		if (hovered && io.MouseWheel != 0.0f) m_Stage->Zoom(io.MouseWheel);
		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Middle)) m_Stage->ResetView();
		if ((hovered || ImGui::IsWindowFocused()) && !io.WantTextInput) {
			Shortcuts::Activate(ShortcutScope::Simulation);
			if (Shortcuts::Pressed("Simulation.Play")) m_Stage->IsPlaying() ? m_Stage->Pause() : m_Stage->Play();
			if (Shortcuts::Pressed("Simulation.Restart")) { m_Stage->Restart(); m_Stage->Play(); }
		}

		const ImVec2 after = ImGui::GetCursorScreenPos();
		DrawViewBar(origin, size);
		ImGui::SetCursorScreenPos(after);
		ImGui::Dummy(ImVec2(0, 0));
	}

	void SimulationPanel::DrawViewBar(const ImVec2& origin, const ImVec2& size) {
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float height = ImGui::GetFrameHeight();
		const ImVec2 at(origin.x + 10.0f, origin.y + 8.0f);
		dl->AddRectFilled(ImVec2(at.x - 4.0f, at.y - 4.0f), ImVec2(at.x + std::min(size.x - 16.0f, 380.0f), at.y + height + 4.0f), UI::Colors::BgDark().WithAlpha(0.72f).ToImU32(), 8.0f);
		ImGui::SetCursorScreenPos(ImVec2(at.x + 4.0f, at.y));
		UI::Checkbox("Box", &m_ShowBox);
		ImGui::SameLine(0, 10);
		UI::Checkbox("Shapes", &m_ShowShapes);
		ImGui::SameLine(0, 10);
		UI::Checkbox("Sky", &m_Stage->Sky);
		ImGui::SameLine(0, 10);
		UI::Checkbox("Obstacle", &m_Stage->Block.On);
		ImGui::SetItemTooltip("Something in the way of the gas. Drag its arrows to move it");
		ImGui::SameLine(0, 10);
		ImGui::SetNextItemWidth(70.0f);
		UI::SliderFloat("##sun", &m_Stage->SunAngle, -3.14f, 3.14f, "Sun");
		ImGui::SetItemTooltip("Where the sun comes from");

		if (m_Stage->Block.On) {
			ImGui::SetCursorScreenPos(ImVec2(at.x + 4.0f, at.y + height + 10.0f));
			if (ImGui::Button(m_Stage->Block.Box ? "Box##obstacle" : "Ball##obstacle")) m_Stage->Block.Box = !m_Stage->Block.Box;
			ImGui::SameLine(0, 6);
			ImGui::SetNextItemWidth(100.0f);
			UI::SliderFloat("##obstaclesize", &m_Stage->Block.Size, 0.1f, 3.0f, "Size %.2f");
		}

		const glm::ivec2 voxels = m_Stage->Voxels();
		char text[96];
		std::snprintf(text, sizeof(text), "%.2f of %.1f million %s, %.0f ms a frame", voxels.x * 1e-6, voxels.y * 1e-6, m_Asset->Graph->FindNodeByType("Sim.Liquid") ? "drops" : "voxels", ImGui::GetIO().DeltaTime * 1000.0f);
		dl->AddText(ImVec2(origin.x + 10.0f, origin.y + size.y - ImGui::GetTextLineHeight() - 6.0f), UI::Colors::TextMuted().ToImU32(), text);
	}

	void SimulationPanel::DrawOverlays(const ViewportProjection& projection, ImDrawList* dl) {
		Wire wire{ projection, dl };
		if (m_ShowBox) {
			const glm::vec3 size = m_Stage->BoxSize();
			wire.Color = kBoxColor;
			wire.Box({ -size.x * 0.5f, 0.0f, -size.z * 0.5f }, { size.x * 0.5f, size.y, size.z * 0.5f });
			wire.Color = kShapeColor;
		}

		NodeGraph& graph = Shown();
		const ID selected = m_Workspace->Editor().GetSelectedNode();
		if (m_ShowShapes && selected)
			if (const auto shape = Sim::ShapeOf(graph, selected, { m_Stage->Time(), {} }))
				for (const Sim::ShapeOp& op : shape->Ops)
					if (static_cast<int>(op.Size.w) <= Sim::ShapeOp::Torus) wire.Shape(op);

		// The handle: of the selected node when it has a place of its own, else of the obstacle
		Node* node = graph.FindNode(selected);
		Pin* position = node ? node->FindInput("Position") : nullptr;
		if (position && position->Type == PinType::Vec3 && !graph.GetLinkInto(position->PinID)) {
			glm::vec3 at(position->DefaultValue);
			const glm::vec3 was = at;
			DrawHandle(projection, dl, at);
			if (at != was) {
				position->DefaultValue = glm::vec4(at, position->DefaultValue.w);
				graph.Touch();
				if (&graph != m_Asset->Graph.get()) { m_Asset->Graph->SyncGroupsDeep(); m_Asset->Graph->Touch(); }
			}
		}
		else if (m_Stage->Block.On) DrawHandle(projection, dl, m_Stage->Block.Position);
		else m_Axis = -1;
	}

	bool SimulationPanel::DrawHandle(const ViewportProjection& projection, ImDrawList* dl, glm::vec3& position) {
		const auto from = projection.WorldToScreen(position);
		if (!from) return false;
		const float length = glm::length(m_Stage->BoxSize()) * 0.08f;
		const glm::vec2 mouse = ToVec2(ImGui::GetMousePos());
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Axis = -1;
		bool over = false;
		for (int i = 0; i < 3; i++) {
			glm::vec3 axis(0.0f);
			axis[i] = 1.0f;
			const auto to = projection.WorldToScreen(position + axis * length);
			if (!to) continue;
			const glm::vec2 along = *to - *from;
			const float square = glm::dot(along, along);
			if (square < 16.0f) continue;   // (seen from its end)
			const float t = std::clamp(glm::dot(mouse - *from, along) / square, 0.25f, 1.0f);
			const bool close = glm::length(mouse - (*from + along * t)) < 8.0f;
			if (close && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsItemHovered()) m_Axis = i;
			if (m_Axis == i) position[i] += glm::dot(ToVec2(ImGui::GetIO().MouseDelta), along) / square * length;
			const ImU32 color = m_Axis == i || (m_Axis < 0 && close) ? IM_COL32(255, 230, 90, 255) : kAxisColors[i];
			dl->AddLine(ToImVec2(*from), ToImVec2(*to), color, 3.0f);
			dl->AddCircleFilled(ToImVec2(*to), 5.0f, color);
			over = over || close;
		}
		return over;
	}

}
