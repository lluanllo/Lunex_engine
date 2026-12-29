/**
 * @file NavigationBar.h
 * @brief Top bar of the content browser: back, forward, up, refresh, the path as a breadcrumb,
 * search and the grid / list switch. Every symbol is a vector icon.
 */

#pragma once

#include "../UICore.h"
#include "Breadcrumb.h"
#include "FileGrid.h"

#include <filesystem>
#include <functional>
#include <string>

namespace Lunex::UI {

	struct NavigationBarStyle {
		float height = 36.0f;
		float buttonSize = 24.0f;
		float searchWidth = 220.0f;
		Color backgroundColor = Color(0.090f, 0.090f, 0.090f, 1.0f);
		Color pathBgColor = Color(0.125f, 0.125f, 0.125f, 1.0f);
		Color searchBgColor = Color(0.125f, 0.125f, 0.125f, 1.0f);
		Color searchHoverColor = Color(0.150f, 0.150f, 0.150f, 1.0f);
		Color iconColor = Color(0.80f, 0.81f, 0.83f, 1.0f);
		Color mutedColor = Colors::TextMuted();
	};

	struct NavigationBarState {
		std::filesystem::path root;      // shown as rootLabel
		std::filesystem::path current;
		std::string rootLabel = "Assets";
		bool canGoBack = false;
		bool canGoForward = false;
		char* searchBuffer = nullptr;
		size_t searchBufferSize = 0;
		FileGridView* view = nullptr;    // the switch edits it
	};

	struct NavigationBarCallbacks {
		std::function<void()> onCreate;   // null: no button
		std::function<void()> onImport;
		std::function<void()> onBack;
		std::function<void()> onForward;
		std::function<void()> onUp;
		std::function<void()> onRefresh;
		std::function<void(const std::filesystem::path&)> onNavigate;   // a breadcrumb segment
	};

	class NavigationBar {
	public:
		void Render(const NavigationBarState& state, const NavigationBarCallbacks& callbacks);

		NavigationBarStyle& GetStyle() { return m_Style; }

	private:
		void RenderButtons(const NavigationBarState& state, const NavigationBarCallbacks& callbacks, bool narrow);
		void RenderPath(const NavigationBarState& state, const NavigationBarCallbacks& callbacks, float width);
		void RenderSearch(const NavigationBarState& state, float width);
		void RenderViewSwitch(const NavigationBarState& state);

		NavigationBarStyle m_Style;
		Breadcrumb m_Breadcrumb;
	};

} // namespace Lunex::UI
