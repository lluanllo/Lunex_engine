#pragma once

/**
 * @file ScanMakerWindow.h
 * @brief "New From Texture": makes a scan of the project (Nature/ScanMaker.h) out of the pictures of the user, showing
 * the cuts it found over the sheet.
 */

#include "Core/Core.h"
#include "Nature/ScanMaker.h"
#include "Renderer/Texture.h"

#include <glm/glm.hpp>

#include <initializer_list>
#include <memory>
#include <string>

namespace Lunex {

	class ScanMakerWindow {
	public:
		void Open(bool skins);
		// Every frame. True: a scan was made, and `made` is its folder as recipes store it
		bool Draw(std::string& made);

	private:
		struct Task;   // what a worker does

		void Choose(const std::filesystem::path& color);
		void Read();
		void Create();
		bool FileRow(const char* label, std::filesystem::path& path, const char* help);
		void DrawSheet();
		void Show();   // the picture of the sheet

		bool m_Open = false, m_Skins = false;
		Nature::SheetSource m_Source;
		std::shared_ptr<Nature::Sheet> m_Sheet;
		Ref<Texture2D> m_Preview;
		std::shared_ptr<Task> m_Task;
		std::string m_Name, m_Error;
		float m_Alpha = 0.35f, m_Depth = 2.0f;   // m_Depth: centimeters
		int m_Gap = 3;
		glm::vec2 m_Meters{ 1.0f };
		bool m_Adding = false;
		glm::vec2 m_From{ 0.0f };                // where a new box starts
	};

}
