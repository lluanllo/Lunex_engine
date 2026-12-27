#include "stpch.h"
#include "NodeWidgets.h"
#include "UI/Controls/UIText.h"
#include "UI/Icons/Icons.h"
#include "UI/Controls/ValueSlider.h"

#include "Assets/Materials/MaterialGraph.h"

#include <imgui.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstdlib>

namespace Lunex::UI {

	using namespace Graph;

	namespace {
		// Drawing a node must not write in it (node.Properties[key] would): the undo history would see a change
		std::string Read(const Node& node, const std::string& key) {
			const auto it = node.Properties.find(key);
			return it != node.Properties.end() ? it->second : std::string();
		}
	}

	bool CurveWidget(Node& node, const std::vector<std::string>& channels, float lo, float hi) {
		bool changed = false;
		const float width = ImGui::CalcItemWidth();
		std::string channel = Read(node, "Channel");
		if (std::find(channels.begin(), channels.end(), channel) == channels.end()) channel = channels[0];
		if (channels.size() > 1) {
			for (size_t i = 0; i < channels.size(); i++) {
				if (i) ImGui::SameLine(0.0f, 2.0f);
				const bool active = channel == channels[i];
				if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.28f, 0.45f, 0.70f, 1.0f));
				if (ImGui::Button(channels[i].c_str(), ImVec2(28.0f, 0.0f))) node.Properties["Channel"] = channel = channels[i];
				if (active) ImGui::PopStyleColor();
			}
		}

		const std::string key = "Curve " + channel;
		auto points = MaterialGraph::ParseCurve(Read(node, key));
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		const ImVec2 size(width, width * 0.8f);
		const ImVec2 p1(p0.x + size.x, p0.y + size.y);
		auto toScreen = [&](float x, float y) { return ImVec2(p0.x + (x - lo) / (hi - lo) * size.x, p1.y - (y - lo) / (hi - lo) * size.y); };
		auto toCurve = [&](ImVec2 s) {
			return glm::vec2(std::clamp(lo + (s.x - p0.x) / size.x * (hi - lo), lo, hi), std::clamp(lo + (p1.y - s.y) / size.y * (hi - lo), lo, hi));
		};

		ImGui::InvisibleButton("##curve", size);
		const bool hovered = ImGui::IsItemHovered();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p0, p1, IM_COL32(32, 32, 32, 255), 3.0f);
		for (int i = 1; i < 4; i++) {
			const float fx = p0.x + size.x * i / 4.0f, fy = p0.y + size.y * i / 4.0f;
			dl->AddLine(ImVec2(fx, p0.y), ImVec2(fx, p1.y), IM_COL32(60, 60, 60, 255));
			dl->AddLine(ImVec2(p0.x, fy), ImVec2(p1.x, fy), IM_COL32(60, 60, 60, 255));
		}
		const ImU32 col = channel == "R" || channel == "X" ? IM_COL32(230, 80, 80, 255) : channel == "G" || channel == "Y" ? IM_COL32(110, 210, 90, 255)
			: channel == "B" || channel == "Z" ? IM_COL32(90, 140, 240, 255) : IM_COL32(220, 220, 220, 255);
		ImVec2 prev;
		for (int i = 0; i <= 64; i++) {
			const float x = lo + (hi - lo) * i / 64.0f;
			const ImVec2 sp = toScreen(x, std::clamp(MaterialGraph::EvaluateCurve(points, x), lo, hi));
			if (i) dl->AddLine(prev, sp, col, 2.0f);
			prev = sp;
		}

		// Interaction (state per node: which point is being dragged)
		static Graph::ID s_DragNode = 0;
		static int s_DragPoint = -1;
		const ImVec2 mouse = ImGui::GetMousePos();
		int hot = -1;
		for (int i = 0; i < static_cast<int>(points.size()); i++) {
			const ImVec2 sp = toScreen(points[i].X, points[i].Y);
			if ((mouse.x - sp.x) * (mouse.x - sp.x) + (mouse.y - sp.y) * (mouse.y - sp.y) < 49.0f) hot = i;
		}
		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hot >= 0 && points.size() > 2) {
			points.erase(points.begin() + hot);
			changed = true;
			s_DragPoint = -1;
		}
		else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (hot < 0) {
				const glm::vec2 c = toCurve(mouse);
				points.push_back({ c.x, c.y });
				std::sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.X < b.X; });
				for (int i = 0; i < static_cast<int>(points.size()); i++) if (points[i].X == c.x && points[i].Y == c.y) hot = i;
				changed = true;
			}
			s_DragNode = node.NodeID;
			s_DragPoint = hot;
		}
		if (s_DragNode == node.NodeID && s_DragPoint >= 0 && s_DragPoint < static_cast<int>(points.size())) {
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				const glm::vec2 c = toCurve(mouse);
				const float minX = s_DragPoint > 0 ? points[s_DragPoint - 1].X + 0.001f : lo;
				const float maxX = s_DragPoint + 1 < static_cast<int>(points.size()) ? points[s_DragPoint + 1].X - 0.001f : hi;
				const float nx = std::clamp(c.x, minX, maxX);
				if (nx != points[s_DragPoint].X || c.y != points[s_DragPoint].Y) { points[s_DragPoint] = { nx, c.y }; changed = true; }
			}
			else s_DragPoint = -1;
		}
		for (int i = 0; i < static_cast<int>(points.size()); i++) {
			const ImVec2 sp = toScreen(points[i].X, points[i].Y);
			const bool sel = s_DragNode == node.NodeID && s_DragPoint == i;
			dl->AddCircleFilled(sp, sel || i == hot ? 5.0f : 4.0f, sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(20, 20, 20, 255));
			dl->AddCircle(sp, sel || i == hot ? 5.0f : 4.0f, IM_COL32(230, 230, 230, 255), 0, 1.5f);
		}
		if (changed) node.Properties[key] = MaterialGraph::WriteCurve(points);
		return changed;
	}

	bool RampWidget(Node& node, NodeGraphEditor& editor) {
		bool changed = false;
		auto stops = MaterialGraph::ParseRamp(Read(node, "Stops"));
		int selected = std::clamp(std::atoi(Read(node, "Selected").c_str()), 0, static_cast<int>(stops.size()) - 1);
		const bool constant = Read(node, "Interpolation") == "Constant";
		const float width = ImGui::CalcItemWidth();
		const float barH = 20.0f, markerH = 9.0f;

		// Buttons: add / remove stop
		if (ImGui::Button("+")) {
			const float pos = selected + 1 < static_cast<int>(stops.size()) ? (stops[selected].Position + stops[selected + 1].Position) * 0.5f
				: std::min(1.0f, stops[selected].Position + 0.1f);
			stops.push_back({ pos, stops[selected].Color });
			selected = static_cast<int>(stops.size()) - 1;
			changed = true;
		}
		ImGui::SameLine();
		if (ImGui::Button("-") && stops.size() > 2) {
			stops.erase(stops.begin() + selected);
			selected = std::max(0, selected - 1);
			changed = true;
		}

		// Gradient bar
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		auto col = [](const glm::vec4& c) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, 1.0f)); };
		std::vector<MaterialGraph::RampStop> sorted = stops;
		std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.Position < b.Position; });
		float x0 = p.x;
		glm::vec4 c0 = sorted.front().Color;
		for (const auto& s : sorted) {
			const float x1 = p.x + std::clamp(s.Position, 0.0f, 1.0f) * width;
			if (x1 > x0) {
				if (constant) dl->AddRectFilled(ImVec2(x0, p.y), ImVec2(x1, p.y + barH), col(c0));
				else dl->AddRectFilledMultiColor(ImVec2(x0, p.y), ImVec2(x1, p.y + barH), col(c0), col(s.Color), col(s.Color), col(c0));
			}
			x0 = x1; c0 = s.Color;
		}
		if (x0 < p.x + width) dl->AddRectFilled(ImVec2(x0, p.y), ImVec2(p.x + width, p.y + barH), col(c0));
		dl->AddRect(p, ImVec2(p.x + width, p.y + barH), IM_COL32(20, 20, 20, 255));

		// Stop markers (drag to move, click on the bar to select the closest)
		ImGui::InvisibleButton("##ramp", ImVec2(width, barH + markerH));
		const bool active = ImGui::IsItemActive();
		if (ImGui::IsItemActivated()) {
			float best = 1e9f;
			const float mx = ImGui::GetMousePos().x;
			for (int i = 0; i < static_cast<int>(stops.size()); i++) {
				const float d = std::abs(p.x + stops[i].Position * width - mx);
				if (d < best) { best = d; selected = i; }
			}
			changed = true;
		}
		if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
			stops[selected].Position = std::clamp((ImGui::GetMousePos().x - p.x) / width, 0.0f, 1.0f);
			changed = true;
		}
		for (int i = 0; i < static_cast<int>(stops.size()); i++) {
			const float x = p.x + stops[i].Position * width;
			const float y = p.y + barH;
			const ImU32 outline = i == selected ? IM_COL32(255, 255, 255, 255) : IM_COL32(20, 20, 20, 255);
			dl->AddTriangleFilled(ImVec2(x, y), ImVec2(x - 5, y + markerH), ImVec2(x + 5, y + markerH), col(stops[i].Color));
			dl->AddTriangle(ImVec2(x, y), ImVec2(x - 5, y + markerH), ImVec2(x + 5, y + markerH), outline, 1.5f);
		}

		// Selected stop: position + color
		float pos = stops[selected].Position;
		if (ValueSlider("##pos", "Pos", &pos, 0.0f, 1.0f, width * 0.55f)) { stops[selected].Position = pos; changed = true; }
		ImGui::SameLine();
		const ID nodeID = node.NodeID;
		const int stopIndex = selected;
		if (ImGui::ColorButton("##stopcolor", ImVec4(stops[selected].Color.r, stops[selected].Color.g, stops[selected].Color.b, stops[selected].Color.a),
			ImGuiColorEditFlags_NoTooltip, ImVec2(width * 0.45f - 4.0f, ImGui::GetFrameHeight()))) {
			editor.RequestPopup([nodeID, stopIndex](NodeGraph& g) {
				Node* n = g.FindNode(nodeID);
				if (!n) return false;
				auto s = MaterialGraph::ParseRamp(n->Properties["Stops"]);
				if (stopIndex >= static_cast<int>(s.size())) return false;
				// ParseRamp sorts by position: the popup edits the stop at the same sorted index
				if (ImGui::ColorPicker4("##stop", glm::value_ptr(s[stopIndex].Color), ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview)) {
					n->Properties["Stops"] = MaterialGraph::WriteRamp(s);
					return true;
				}
				return false;
			});
		}

		if (changed) {
			// Keep the selection on the same stop after sorting
			const MaterialGraph::RampStop sel = stops[selected];
			std::stable_sort(stops.begin(), stops.end(), [](auto& a, auto& b) { return a.Position < b.Position; });
			for (int i = 0; i < static_cast<int>(stops.size()); i++)
				if (stops[i].Position == sel.Position && stops[i].Color == sel.Color) { selected = i; break; }
			node.Properties["Stops"] = MaterialGraph::WriteRamp(stops);
			node.Properties["Selected"] = std::to_string(selected);
		}
		return changed;
	}

	bool GroupInterface(NodeGraph& graph, const std::vector<std::pair<const char*, PinType>>& types) {
		bool ifaceChanged = false;
		auto socketList = [&](bool inputs) {
			auto& sockets = inputs ? graph.GetInterfaceInputs() : graph.GetInterfaceOutputs();
			ImGui::TextDisabled(inputs ? "Inputs" : "Outputs");
			int remove = -1;
			for (size_t i = 0; i < sockets.size(); i++) {
				InterfaceSocket& sock = sockets[i];
				ImGui::PushID(static_cast<int>(i) + (inputs ? 0 : 1000));
				char buf[64];
				strncpy_s(buf, sock.Name.c_str(), sizeof(buf) - 1);
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				if (ImGui::InputText("##name", buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue) && buf[0]) {
					// Rename keeps the links: rename the pins of the Group Input / Output node too
					if (Node* io = graph.FindNodeByType(inputs ? GroupInputType : GroupOutputType))
						if (Pin* pin = inputs ? io->FindOutput(sock.Name) : io->FindInput(sock.Name)) pin->Name = buf;
					sock.Name = buf;
					ifaceChanged = true;
				}
				ImGui::SameLine();
				int type = 0;
				for (int t = 0; t < static_cast<int>(types.size()); t++) if (types[t].second == sock.Type) type = t;
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 26.0f);
				if (ImGui::BeginCombo("##type", types[type].first)) {
					for (const auto& [label, value] : types) if (ImGui::Selectable(label, value == sock.Type)) { sock.Type = value; ifaceChanged = true; }
					ImGui::EndCombo();
				}
				ImGui::SameLine();
				if (UI::RemoveButton()) remove = static_cast<int>(i);
				if (inputs && sock.Type == PinType::Float)
					ifaceChanged |= ValueSlider("##def", "Default", &sock.Default.x, sock.Range.x, sock.Range.y, ImGui::GetContentRegionAvail().x);
				else if (inputs && sock.Type == PinType::Color)
					ifaceChanged |= ImGui::ColorEdit4("Default", glm::value_ptr(sock.Default), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoInputs);
				ImGui::PopID();
			}
			if (remove >= 0) { graph.RemoveInterfaceSocket(inputs, static_cast<size_t>(remove)); ifaceChanged = true; }
			if (ImGui::SmallButton(inputs ? "+ Input" : "+ Output")) { graph.AddInterfaceSocket(inputs, inputs ? "Input" : "Output", PinType::Float); ifaceChanged = true; }
		};
		socketList(true);
		ImGui::Spacing();
		socketList(false);
		UI::TextWrapped("Tip: drag a link onto the empty socket of Group Input/Output.", UI::TextVariant::Muted);
		return ifaceChanged;
	}

	bool VariableField(const char* id, const std::string& type, std::string& text) {
		float v[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		sscanf_s(text.c_str(), "%f %f %f %f", &v[0], &v[1], &v[2], &v[3]);
		char b[160];
		if (type == "Float") { if (!ImGui::DragFloat(id, v, 0.02f)) return false; snprintf(b, sizeof(b), "%g", v[0]); }
		else if (type == "Int") { int i = static_cast<int>(v[0]); if (!ImGui::DragInt(id, &i)) return false; snprintf(b, sizeof(b), "%d", i); }
		else if (type == "Bool") { bool on = text == "1"; if (!UI::Checkbox(id, &on)) return false; snprintf(b, sizeof(b), "%d", on ? 1 : 0); }
		else if (type == "Vector") { if (!ImGui::DragFloat3(id, v, 0.02f)) return false; snprintf(b, sizeof(b), "%g %g %g", v[0], v[1], v[2]); }
		else if (type == "Color") { if (!ImGui::ColorEdit4(id, v, ImGuiColorEditFlags_AlphaBar)) return false; snprintf(b, sizeof(b), "%g %g %g %g", v[0], v[1], v[2], v[3]); }
		else {
			char buffer[256];
			strncpy_s(buffer, text.c_str(), sizeof(buffer) - 1);
			if (!ImGui::InputTextWithHint(id, type == "Entity" ? "entity ID" : "text", buffer, sizeof(buffer))) return false;
			text = buffer;
			return true;
		}
		text = b;
		return true;
	}

}
