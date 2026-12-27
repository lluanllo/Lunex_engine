#pragma once

/**
 * @file UiTestHooks.h
 * @brief What an automated UI test needs from ImGui: every widget drawn in the last frame (label,
 * window and rectangle, through ImGui's test engine hooks) and a call right before ImGui reads the
 * input of a frame, where the test queues its own mouse and keyboard events.
 */

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Lunex::UiTest {

	struct Item {
		ImGuiID ID = 0;
		ImVec2 Min, Max;           // the widget
		ImVec2 ClipMin, ClipMax;   // the visible part of its window
		std::string Label;         // as given to ImGui ("Name##id")
		std::string Window;        // name of the window that drew it ("Parent/Child_..." for children)
		int Flags = 0;             // ImGuiItemStatusFlags
	};

	// Records the widgets of each frame (only while enabled: it costs nothing otherwise)
	void Enable(bool enabled);
	bool IsEnabled();
	// Widgets of the last complete frame
	const std::vector<Item>& Items();

	// Called by the ImGui layer once the platform backend has queued the real input, before ImGui::NewFrame
	void SetBeforeNewFrame(std::function<void()> callback);
	void BeforeNewFrame();

	// Picture of the frame that is being made, with the editor (.bmp): it is there when the frame ends
	void CaptureFrame(const std::filesystem::path& path);

}
