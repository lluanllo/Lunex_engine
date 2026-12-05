#pragma once

#include "../UI/LunexUI.h"
#include <string>
#include <functional>
#include <glm/glm.hpp>

namespace Lunex {
	class SettingsPanel {
	public:
		SettingsPanel() = default;
		~SettingsPanel() = default;

		void OnImGuiRender();

		bool GetShowPhysicsColliders() const { return m_ShowPhysicsColliders; }
		void SetShowPhysicsColliders(bool show) { m_ShowPhysicsColliders = show; }

		bool GetShowPhysics3DColliders() const { return m_ShowPhysics3DColliders; }
		void SetShowPhysics3DColliders(bool show) { m_ShowPhysics3DColliders = show; }

		// Graphics API picked in the Render panel (true = Vulkan): the editor switches right away
		void SetOnGraphicsAPISwitch(const std::function<void(bool)>& callback) { m_OnGraphicsAPISwitch = callback; }

	private:
		// Tab drawing helpers
		void DrawRenderTab();
		void DrawEnvironmentTab();
		void DrawShadowsTab();
		void DrawPhysicsTab();
		
		// Section drawing helpers
		void DrawRenderSection();
		void DrawPostProcessSection();
		void DrawEnvironmentSection();
		void DrawShadowsSection();
		void DrawPhysics2DSection();
		void DrawPhysics3DSection();
		void DrawPhysicsGeneralSection();
		void DrawViewportSection();

		// Blender-style collapsible panel (call EndSettingsPanel only when Begin returned true)
		static bool BeginSettingsPanel(const char* title, bool defaultOpen = true);
		static void EndSettingsPanel();
		
	private:
		bool m_ShowPhysicsColliders = false;
		bool m_ShowPhysics3DColliders = false;
		int m_ActiveTab = 0;
		
		// Skybox settings cache for UI
		std::string m_HDRIPath;

		std::function<void(bool)> m_OnGraphicsAPISwitch;
	};
}