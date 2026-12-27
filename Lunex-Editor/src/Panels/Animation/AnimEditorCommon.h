#pragma once

/**
 * @file AnimEditorCommon.h
 * @brief Names, colours and small widgets shared by the Animation Editor's views: channel labels
 * the way Blender writes them ("X Location", "W Quaternion Rotation"), axis colours, the names of
 * interpolations / handles / key types, and the F-curve modifier editor of the sidebar.
 */

#include "UI/UICore.h"
#include "UI/Controls/ValueSlider.h"
#include "Animation/Curves/Action.h"
#include "Animation/Curves/FCurve.h"

#include <imgui.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace Lunex::AnimEditor {

	inline std::string ChannelLabel(const Anim::PropertyPath& path, int index) {
		using P = Anim::AnimProperty;
		static const char* xyz[] = { "X", "Y", "Z" };
		static const char* wxyz[] = { "W", "X", "Y", "Z" };
		auto axis = [&](const char** names, int count) { return (index >= 0 && index < count) ? std::string(names[index]) + " " : std::string(); };
		switch (path.Prop) {
		case P::Location: return axis(xyz, 3) + "Location";
		case P::RotationQuaternion: return axis(wxyz, 4) + "Quaternion Rotation";
		case P::RotationEuler: return axis(xyz, 3) + "Euler Rotation";
		case P::RotationAxisAngle: return (index == 0 ? std::string("W ") : axis(wxyz, 4)) + "Axis-Angle Rotation";
		case P::Scale: return axis(xyz, 3) + "Scale";
		case P::Custom: return "[\"" + path.CustomName + "\"]";
		case P::Invalid: return "(invalid path)";
		default: return "B-Bone " + std::to_string(int(path.Prop)) + (index >= 0 ? " [" + std::to_string(index) + "]" : "");
		}
	}

	// Blender's axis colours: X red, Y green, Z blue, W yellow
	inline ImU32 ChannelColor(const Anim::PropertyPath& path, int index) {
		const bool hasW = path.Prop == Anim::AnimProperty::RotationQuaternion || path.Prop == Anim::AnimProperty::RotationAxisAngle;
		const int axis = hasW ? index - 1 : index;
		switch (axis) {
		case -1: return IM_COL32(220, 200, 90, 255);
		case 0: return IM_COL32(230, 85, 85, 255);
		case 1: return IM_COL32(120, 210, 90, 255);
		case 2: return IM_COL32(90, 150, 240, 255);
		default: return IM_COL32(200, 160, 230, 255);
		}
	}

	inline const std::vector<const char*>& InterpolationNames() {
		static const std::vector<const char*> names = { "Constant", "Linear", "Bezier", "Sinusoidal", "Quadratic", "Cubic",
			"Quartic", "Quintic", "Exponential", "Circular", "Back", "Bounce", "Elastic" };
		return names;
	}
	inline const char* InterpolationName(Anim::Interpolation i) { return InterpolationNames()[size_t(i)]; }
	inline std::vector<Anim::Interpolation> AllInterpolations() {
		std::vector<Anim::Interpolation> all;
		for (int i = 0; i <= int(Anim::Interpolation::Elastic); i++) all.push_back(Anim::Interpolation(i));
		return all;
	}
	inline const char* EasingName(Anim::Easing e) {
		static const char* names[] = { "Automatic Easing", "Ease In", "Ease Out", "Ease In and Out" };
		return names[int(e)];
	}
	inline const char* HandleTypeName(Anim::HandleType h) {
		static const char* names[] = { "Free", "Aligned", "Vector", "Automatic", "Auto Clamped" };
		return names[int(h)];
	}
	inline const char* KeyTypeName(Anim::KeyType k) {
		static const char* names[] = { "Keyframe", "Breakdown", "Moving Hold", "Extreme", "Jitter", "Generated" };
		return names[int(k)];
	}

	// Key colours of the Dope Sheet per type (unselected, selected)
	inline ImU32 KeyFill(Anim::KeyType type, bool selected) {
		switch (type) {
		case Anim::KeyType::Breakdown: return selected ? IM_COL32(150, 200, 255, 255) : IM_COL32(110, 150, 200, 255);
		case Anim::KeyType::MovingHold: return selected ? IM_COL32(200, 200, 200, 255) : IM_COL32(95, 95, 95, 255);
		case Anim::KeyType::Extreme: return selected ? IM_COL32(255, 150, 170, 255) : IM_COL32(200, 90, 110, 255);
		case Anim::KeyType::Jitter: return selected ? IM_COL32(150, 240, 150, 255) : IM_COL32(90, 170, 90, 255);
		case Anim::KeyType::Generated: return selected ? IM_COL32(190, 190, 240, 255) : IM_COL32(130, 130, 170, 255);
		default: return selected ? UI::Colors::PrimaryHover().ToImU32() : UI::Colors::TextPrimary().ToImU32();
		}
	}
	inline float KeySize(Anim::KeyType type) {
		switch (type) {
		case Anim::KeyType::Breakdown: case Anim::KeyType::Jitter: case Anim::KeyType::Generated: return 4.0f;
		case Anim::KeyType::MovingHold: return 4.5f;
		default: return 5.5f;
		}
	}

	// One modifier of the sidebar; returns true when it changed. `remove` gets `index` when its X is pressed.
	inline bool DrawModifier(Anim::FModifier& m, int& remove, int index) {
		using namespace Anim;
		static const char* names[] = { "Generator", "Built-In Function", "Envelope", "Cycles", "Noise", "Limits", "Stepped Interpolation" };
		bool changed = false;
		ImGui::Separator();
		bool on = !m.Muted;
		if (UI::Checkbox("##on", &on)) { m.Muted = !on; changed = true; }
		ImGui::SameLine();
		const bool open = ImGui::TreeNodeEx(names[int(m.Type)], ImGuiTreeNodeFlags_DefaultOpen);
		ImGui::SameLine(ImGui::GetContentRegionMax().x - 20.0f);
		if (ImGui::SmallButton("x")) remove = index;
		if (!open) return changed;
		switch (m.Type) {
		case FModifierType::Generator: {
			changed |= UI::Checkbox("Additive", &m.Additive);
			changed |= UI::Checkbox("Factorised", &m.Factorised);
			if (UI::SliderInt("Order", &m.PolyOrder, 1, 6)) {
				m.Coefficients.resize(m.Factorised ? size_t(m.PolyOrder) * 2 : size_t(m.PolyOrder) + 1, 0.0f);
				changed = true;
			}
			const size_t need = m.Factorised ? size_t(m.PolyOrder) * 2 : size_t(m.PolyOrder) + 1;
			if (m.Coefficients.size() != need) m.Coefficients.resize(need, 0.0f);
			for (size_t i = 0; i < m.Coefficients.size(); i++) {
				ImGui::PushID(int(i));
				char label[24];
				if (m.Factorised) std::snprintf(label, sizeof(label), i % 2 ? "b%zu" : "a%zu", i / 2);
				else std::snprintf(label, sizeof(label), "x^%zu", i);
				changed |= ImGui::DragFloat(label, &m.Coefficients[i], 0.01f);
				ImGui::PopID();
			}
			break;
		}
		case FModifierType::Function: {
			int f = int(m.Function);
			if (ImGui::Combo("Type", &f, "Sine\0Cosine\0Tangent\0Square Root\0Natural Logarithm\0Normalized Sine\0")) { m.Function = FunctionType(f); changed = true; }
			changed |= UI::Checkbox("Additive", &m.Additive);
			changed |= ImGui::DragFloat("Amplitude", &m.Amplitude, 0.01f);
			changed |= ImGui::DragFloat("Phase Multiplier", &m.PhaseMultiplier, 0.01f);
			changed |= ImGui::DragFloat("Phase Offset", &m.PhaseOffset, 0.01f);
			changed |= ImGui::DragFloat("Value Offset", &m.ValueOffset, 0.01f);
			break;
		}
		case FModifierType::Envelope: {
			changed |= ImGui::DragFloat("Reference", &m.Reference, 0.01f);
			changed |= ImGui::DragFloat("Min", &m.DefaultMin, 0.01f);
			changed |= ImGui::DragFloat("Max", &m.DefaultMax, 0.01f);
			int erase = -1;
			for (size_t i = 0; i < m.Envelope.size(); i++) {
				ImGui::PushID(int(i));
				changed |= ImGui::DragFloat3("##pt", &m.Envelope[i].Frame, 0.05f);
				ImGui::SameLine(); if (ImGui::SmallButton("-")) erase = int(i);
				ImGui::PopID();
			}
			if (erase >= 0) { m.Envelope.erase(m.Envelope.begin() + erase); changed = true; }
			if (ImGui::SmallButton("Add Control Point (frame, min, max)")) {
				EnvelopePoint p; p.Frame = m.Envelope.empty() ? 0.0f : m.Envelope.back().Frame + 10.0f;
				m.Envelope.push_back(p); changed = true;
			}
			break;
		}
		case FModifierType::Cycles: {
			const char* modes = "No Cycles\0Repeat Motion\0Repeat with Offset\0Repeat Mirrored\0";
			int before = int(m.Before), after = int(m.After);
			if (ImGui::Combo("Before", &before, modes)) { m.Before = CycleMode(before); changed = true; }
			changed |= ImGui::DragInt("Count Before", &m.CyclesBefore, 0.1f, 0, 1000);
			if (ImGui::Combo("After", &after, modes)) { m.After = CycleMode(after); changed = true; }
			changed |= ImGui::DragInt("Count After", &m.CyclesAfter, 0.1f, 0, 1000);
			break;
		}
		case FModifierType::Noise: {
			int blend = int(m.Blend);
			if (ImGui::Combo("Blend", &blend, "Replace\0Add\0Subtract\0Multiply\0")) { m.Blend = NoiseBlend(blend); changed = true; }
			changed |= ImGui::DragFloat("Scale", &m.Scale, 0.01f, 0.0f, 1000.0f);
			changed |= ImGui::DragFloat("Strength", &m.Strength, 0.01f);
			changed |= ImGui::DragFloat("Phase", &m.Phase, 0.01f);
			changed |= ImGui::DragFloat("Offset", &m.Offset, 0.01f);
			changed |= UI::SliderInt("Depth", &m.Depth, 0, 32);
			changed |= ImGui::DragFloat("Lacunarity", &m.Lacunarity, 0.01f, 0.0f, 100.0f);
			changed |= ImGui::DragFloat("Roughness", &m.Roughness, 0.01f, 0.0f, 1.0f);
			break;
		}
		case FModifierType::Limits: {
			changed |= UI::Checkbox("Min X", &m.UseMinX); ImGui::SameLine(); changed |= ImGui::DragFloat("##minx", &m.MinX, 0.1f);
			changed |= UI::Checkbox("Max X", &m.UseMaxX); ImGui::SameLine(); changed |= ImGui::DragFloat("##maxx", &m.MaxX, 0.1f);
			changed |= UI::Checkbox("Min Y", &m.UseMinY); ImGui::SameLine(); changed |= ImGui::DragFloat("##miny", &m.MinY, 0.01f);
			changed |= UI::Checkbox("Max Y", &m.UseMaxY); ImGui::SameLine(); changed |= ImGui::DragFloat("##maxy", &m.MaxY, 0.01f);
			break;
		}
		case FModifierType::Stepped: {
			changed |= ImGui::DragFloat("Step Size", &m.StepSize, 0.1f, 0.01f, 1000.0f);
			changed |= ImGui::DragFloat("Offset", &m.StepOffset, 0.1f);
			changed |= UI::Checkbox("Use Start Frame", &m.UseStepStart); if (m.UseStepStart) changed |= ImGui::DragFloat("Start", &m.StepStart, 0.1f);
			changed |= UI::Checkbox("Use End Frame", &m.UseStepEnd); if (m.UseStepEnd) changed |= ImGui::DragFloat("End", &m.StepEnd, 0.1f);
			break;
		}
		}
		// Range and influence (every modifier)
		changed |= UI::Checkbox("Restrict Frame Range", &m.UseRange);
		if (m.UseRange) {
			changed |= ImGui::DragFloat2("Start / End", &m.FrameStart, 0.1f);
			changed |= ImGui::DragFloat2("Blend In / Out", &m.BlendIn, 0.1f, 0.0f, 1000.0f);
		}
		changed |= UI::Checkbox("Influence", &m.UseInfluence);
		if (m.UseInfluence) { ImGui::SameLine(); changed |= UI::SliderFloat("##infl", &m.Influence, 0.0f, 1.0f); }
		ImGui::TreePop();
		return changed;
	}

	// "mixamorig:Hips_$AssimpFbx$_Translation" -> "mixamorig:Hips  [Translation]" (assimp's
	// helper nodes of FBX pivots)
	inline std::string PrettyGroupName(const std::string& name) {
		const size_t p = name.find("_$AssimpFbx$_");
		if (p == std::string::npos) return name;
		return name.substr(0, p) + "  [" + name.substr(p + 13) + "]";
	}

	// Small drawn icons of the channel list (Blender's disclosure arrow, eye and mute checkbox)
	inline void DrawDisclosure(ImDrawList* dl, ImVec2 c, bool open, ImU32 col) {
		if (open) dl->AddTriangleFilled(ImVec2(c.x - 4, c.y - 2), ImVec2(c.x + 4, c.y - 2), ImVec2(c.x, c.y + 3), col);
		else dl->AddTriangleFilled(ImVec2(c.x - 2, c.y - 4), ImVec2(c.x - 2, c.y + 4), ImVec2(c.x + 3, c.y), col);
	}
	inline void DrawEye(ImDrawList* dl, ImVec2 c, bool visible) {
		const ImU32 col = visible ? UI::Colors::TextPrimary().ToImU32() : UI::Colors::TextDisabled().ToImU32();
		// An almond outline with a pupil; closed: a single lid line
		if (visible) {
			dl->AddBezierQuadratic(ImVec2(c.x - 6, c.y), ImVec2(c.x, c.y - 6), ImVec2(c.x + 6, c.y), col, 1.2f);
			dl->AddBezierQuadratic(ImVec2(c.x - 6, c.y), ImVec2(c.x, c.y + 6), ImVec2(c.x + 6, c.y), col, 1.2f);
			dl->AddCircleFilled(c, 2.0f, col);
		}
		else dl->AddBezierQuadratic(ImVec2(c.x - 6, c.y), ImVec2(c.x, c.y + 5), ImVec2(c.x + 6, c.y), col, 1.2f);
	}
	inline void DrawMuteBox(ImDrawList* dl, ImVec2 c, bool enabled) {
		const ImVec2 a(c.x - 5, c.y - 5), b(c.x + 5, c.y + 5);
		dl->AddRect(a, b, UI::Colors::TextSecondary().ToImU32(), 2.0f);
		if (enabled) {
			dl->AddRectFilled(a, b, UI::Colors::Info().Darker(0.2f).ToImU32(), 2.0f);
			dl->AddPolyline(std::array<ImVec2, 3>{ ImVec2(c.x - 3, c.y), ImVec2(c.x - 1, c.y + 3), ImVec2(c.x + 3, c.y - 3) }.data(), 3, IM_COL32(255, 255, 255, 255), 0, 1.5f);
		}
	}

	// NLA track toggles: padlock (Locked) and star (Solo)
	inline void DrawLock(ImDrawList* dl, ImVec2 c, bool locked) {
		const ImU32 col = locked ? IM_COL32(230, 200, 90, 255) : UI::Colors::TextMuted().ToImU32();
		dl->AddRectFilled(ImVec2(c.x - 5, c.y - 1), ImVec2(c.x + 5, c.y + 6), col, 1.5f);
		// Shackle: closed, or swung open to the right
		const float shift = locked ? 0.0f : 3.0f;
		dl->PathArcTo(ImVec2(c.x + shift, c.y - 2), 3.5f, 3.14159265f, 2.0f * 3.14159265f);
		dl->PathStroke(col, 0, 1.6f);
		dl->AddLine(ImVec2(c.x - 3.5f + shift, c.y - 2), ImVec2(c.x - 3.5f + shift, c.y - 1), col, 1.6f);
		if (locked) dl->AddLine(ImVec2(c.x + 3.5f, c.y - 2), ImVec2(c.x + 3.5f, c.y - 1), col, 1.6f);
	}
	inline void DrawStar(ImDrawList* dl, ImVec2 c, bool on) {
		ImVec2 pts[10];
		for (int i = 0; i < 10; i++) {
			const float a = -3.14159265f * 0.5f + float(i) * 3.14159265f / 5.0f;
			const float r = (i % 2) ? 2.6f : 6.0f;
			pts[i] = ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
		}
		if (on) dl->AddConcavePolyFilled(pts, 10, IM_COL32(255, 210, 80, 255));
		else dl->AddPolyline(pts, 10, UI::Colors::TextMuted().ToImU32(), ImDrawFlags_Closed, 1.2f);
	}
}
