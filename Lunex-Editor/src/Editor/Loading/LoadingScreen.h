#pragma once

/**
 * @file LoadingScreen.h
 * @brief What is seen while a project or a scene opens: what is being done, how far it is and, for a
 * project, its picture over the whole window. It only draws: EditorLoading says what to show.
 */

#include "Core/Core.h"
#include "Renderer/Texture.h"

#include <filesystem>
#include <string>

struct ImDrawList;
struct ImVec2;

namespace Lunex {

	class LoadingScreen {
	public:
		// `picture`: covers the window (a project). Empty path and `cover` false: a card over the editor (a scene)
		void Start(const std::string& title, const std::string& subtitle, bool cover, const std::filesystem::path& picture = {});
		// `progress` 0..1; it never goes back
		void Show(const std::string& stage, const std::string& detail, float progress);
		void Finish() { m_Done = true; }
		bool IsActive() const { return m_Active && !m_Done; }
		bool Covers() const { return IsActive() && m_Cover; }

		void OnImGuiRender();

	private:
		void DrawCover(ImDrawList* dl, const ImVec2& origin, const ImVec2& size, float alpha);
		void DrawCard(ImDrawList* dl, const ImVec2& origin, const ImVec2& size, float alpha);
		void DrawBar(ImDrawList* dl, const ImVec2& min, const ImVec2& max, float alpha) const;

		bool m_Active = false, m_Done = false, m_Cover = false;
		std::string m_Title, m_Subtitle, m_Stage, m_Detail;
		float m_Progress = 0.0f, m_Shown = 0.0f, m_Alpha = 0.0f, m_Time = 0.0f;
		int m_Tip = 0;
		Ref<Texture2D> m_Picture, m_Logo;
	};

}
