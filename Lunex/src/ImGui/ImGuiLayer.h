#pragma once

#include "Core/Layer.h"

#include "Events/ApplicationEvent.h"
#include "Events/MouseEvent.h"
#include "Events/KeyEvent.h"

#include <vector>

struct ImFont;

namespace Lunex {
	// Editor typefaces: Inter for the interface, JetBrains Mono for code and logs
	struct InterfaceFonts {
		ImFont* Regular = nullptr;
		ImFont* Medium = nullptr;
		ImFont* SemiBold = nullptr;
		ImFont* Mono = nullptr;
	};

	class ImGuiLayer : public Layer {
		public:
			ImGuiLayer();
			~ImGuiLayer();
			
			virtual void OnDetach() override;
			virtual void OnAttach() override;
			virtual void OnEvent(Event& e) override;
			
			void Begin();
			void End();
			
			void BlockEvents(bool block) { m_BlockEvents = block; }
			
			void SetDarkThemeColor();

			static const InterfaceFonts& Fonts();
			
		private:
			void DrawOtherWindows();   // Vulkan: ShowOtherWindows presents them a frame later
			void ShowOtherWindows();

			std::vector<unsigned int> m_DrawnWindows;
			bool m_BlockEvents = true;
			float m_Time = 0.0f;
	};
}