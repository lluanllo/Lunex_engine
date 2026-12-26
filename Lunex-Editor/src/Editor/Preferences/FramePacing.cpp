#include "stpch.h"
#include "FramePacing.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		constexpr int kBackgroundRate = 10;
	}

	bool FramePacing::HasFocus() {
		const ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
		if (!platform.Platform_GetWindowFocus) return true;
		for (ImGuiViewport* viewport : platform.Viewports)
			if (viewport->PlatformHandle && platform.Platform_GetWindowFocus(viewport)) return true;
		return false;
	}

	void FramePacing::Wait(bool fullSpeed) {
		if (fullSpeed) { m_Limiter.Wait(0); return; }
		m_Limiter.Wait(m_Preferences.SlowInBackground && !HasFocus() ? kBackgroundRate : m_Preferences.FrameRateLimit);
	}

}
