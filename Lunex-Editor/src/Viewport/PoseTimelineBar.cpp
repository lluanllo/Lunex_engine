#include "stpch.h"
#include "PoseTimelineBar.h"

#include "Editor/Pose/PoseSession.h"
#include "UI/UICore.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace Lunex {

	namespace {
		constexpr float kHeight = 58.0f;
		ImU32 kBack() { return UI::Colors::BgMedium().WithAlpha(225.0f / 255.0f).ToImU32(); }
		ImU32 kBorder() { return UI::Colors::BorderLight().WithAlpha(170.0f / 255.0f).ToImU32(); }
		ImU32 kRuler() { return UI::Colors::BgHover().ToImU32(); }
		ImU32 kTick() { return UI::Colors::TextDisabled().Lighter(0.07f).ToImU32(); }
		constexpr ImU32 kKey = IM_COL32(230, 190, 60, 255);
		ImU32 kCursor() { return UI::Colors::Info().ToImU32(); }

		void Tip(const char* text) { if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text); }

		void Diamond(ImDrawList* dl, ImVec2 c, float r, ImU32 color) {
			dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), color);
			dl->AddQuad(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), IM_COL32(0, 0, 0, 200));
		}
	}

	void PoseTimelineBar::Draw(PoseSession& session, const ViewportRect& viewport, bool enabled) {
		m_Over = false;
		if (!session.IsActive() || viewport.Size().x < 420.0f) return;

		const float margin = 10.0f;
		const ImVec2 min(viewport.Min.x + margin, viewport.Max.y - margin - kHeight);
		const ImVec2 max(viewport.Max.x - margin, viewport.Max.y - margin);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(min, max, kBack(), 6.0f);
		dl->AddRect(min, max, kBorder(), 6.0f);

		const float fps = session.GetFrameRate();
		const float duration = std::max(session.GetDuration(), 1.0f / fps);
		const int lastFrame = std::max(1, int(std::round(duration * fps)));
		const float time = session.GetTime();
		const int frame = int(std::round(std::fmod(std::max(time, 0.0f), duration + 1e-4f) * fps));

		ImGui::PushID("##PoseTimeline");
		ImGui::BeginDisabled(!enabled);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 3.0f));
		ImGui::SetCursorScreenPos(ImVec2(min.x + 8.0f, min.y + 6.0f));

		// Row 1: transport, clip, keys
		auto step = [&](int to) { session.SetPlaying(false); session.SetTime(std::clamp(to, 0, lastFrame) / fps); };
		if (ImGui::Button("|<")) step(0);
		Tip("First frame (Shift+Left)");
		ImGui::SameLine(0.0f, 2.0f);
		if (ImGui::Button("<")) step(frame - 1);
		Tip("Previous frame (Left)");
		ImGui::SameLine(0.0f, 2.0f);
		const bool playing = session.IsPlaying();
		if (ImGui::Button(playing ? " || " : "  >  ")) session.SetPlaying(!playing);
		Tip("Play / pause the clip in the viewport (Space)");
		ImGui::SameLine(0.0f, 2.0f);
		if (ImGui::Button(">")) step(frame + 1);
		Tip("Next frame (Right)");
		ImGui::SameLine(0.0f, 2.0f);
		if (ImGui::Button(">|")) step(lastFrame);
		Tip("Last frame (Shift+Right)");

		ImGui::SameLine(0.0f, 12.0f);
		ImGui::AlignTextToFramePadding();
		ImGui::Text("Frame %d / %d", frame, lastFrame);
		ImGui::SameLine(0.0f, 12.0f);
		ImGui::TextDisabled("%s", session.GetClipName().c_str());

		// Right side: keying
		const float right = max.x - 8.0f;
		const float keyWidth = 330.0f;
		ImGui::SameLine(std::max(ImGui::GetCursorScreenPos().x - min.x + 12.0f, right - keyWidth - min.x));
		if (ImGui::Button("Insert Key")) session.InsertKeys(KeyChannel::All);
		Tip("Key location, rotation and scale of the selected bones at this frame (I).\nAn imported clip becomes an action (.luaction) first");
		ImGui::SameLine(0.0f, 2.0f);
		if (ImGui::Button("v##Channels")) ImGui::OpenPopup("KeyChannels");
		Tip("Key only some channels");
		if (ImGui::BeginPopup("KeyChannels")) {
			m_Over = true;
			if (ImGui::MenuItem("Location")) session.InsertKeys(KeyChannel::Location);
			if (ImGui::MenuItem("Rotation")) session.InsertKeys(KeyChannel::Rotation);
			if (ImGui::MenuItem("Scale")) session.InsertKeys(KeyChannel::Scale);
			if (ImGui::MenuItem("Location, Rotation & Scale", "I")) session.InsertKeys(KeyChannel::All);
			ImGui::EndPopup();
		}
		ImGui::SameLine(0.0f, 6.0f);
		if (ImGui::Button("Delete Key")) session.DeleteKeys();
		Tip("Remove the keys of the selected bones at this frame (Alt+I)");
		ImGui::SameLine(0.0f, 6.0f);
		const bool autoKey = session.AutoKey;
		if (autoKey) ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Danger().Darker(0.25f).ToImU32());
		if (ImGui::Button(" o Auto ")) session.AutoKey = !session.AutoKey;
		if (autoKey) ImGui::PopStyleColor();
		Tip("Auto Keying: every pose change is keyed at the current frame");
		ImGui::SameLine(0.0f, 6.0f);
		ImGui::BeginDisabled(!session.HasManualPose());
		if (ImGui::Button("Reset")) session.ResetPose();
		ImGui::EndDisabled();
		Tip("Drop the changes not keyed yet: the clip's pose again");

		// Row 2: frame ruler with the keys of the selection
		const ImVec2 rulerMin(min.x + 8.0f, min.y + 34.0f), rulerMax(max.x - 8.0f, max.y - 6.0f);
		dl->AddRectFilled(rulerMin, rulerMax, kRuler(), 3.0f);
		const float width = rulerMax.x - rulerMin.x;
		auto xOf = [&](float f) { return rulerMin.x + width * (f / lastFrame); };
		const int tickStep = std::max(1, int(std::ceil(lastFrame / (width / 40.0f))));
		char text[16];
		for (int f = 0; f <= lastFrame; f += tickStep) {
			const float x = xOf(float(f));
			dl->AddLine(ImVec2(x, rulerMin.y), ImVec2(x, rulerMin.y + 4.0f), kTick());
			snprintf(text, sizeof(text), "%d", f);
			dl->AddText(ImVec2(x + 2.0f, rulerMin.y), kTick(), text);
		}
		const float keyY = (rulerMin.y + rulerMax.y) * 0.5f + 3.0f;
		for (float t : session.GetKeyTimes()) Diamond(dl, ImVec2(xOf(t * fps), keyY), 4.0f, kKey);
		const float cursor = xOf(float(frame));
		dl->AddLine(ImVec2(cursor, rulerMin.y), ImVec2(cursor, rulerMax.y), kCursor(), 2.0f);

		ImGui::SetCursorScreenPos(rulerMin);
		ImGui::InvisibleButton("##Ruler", ImVec2(width, rulerMax.y - rulerMin.y));
		if (enabled && ImGui::IsItemActive()) {
			const float f = std::clamp((ImGui::GetIO().MousePos.x - rulerMin.x) / width, 0.0f, 1.0f) * lastFrame;
			step(int(std::round(f)));
		}
		Tip("Drag to change the frame");

		ImGui::PopStyleVar();
		ImGui::EndDisabled();
		ImGui::PopID();

		// Arrow keys and Space while the mouse is over the viewport
		if (enabled && ImGui::IsWindowHovered() && !ImGui::GetIO().WantTextInput) {
			const bool shift = ImGui::GetIO().KeyShift;
			if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step(shift ? 0 : frame - 1);
			if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step(shift ? lastFrame : frame + 1);
			if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) session.SetPlaying(!session.IsPlaying());
		}
		m_Over = m_Over || ImGui::IsMouseHoveringRect(min, max);
	}

}
