#pragma once

/**
 * @file DataTablePanel.h
 * @brief Editor of data tables (.ludata): a grid with a row per thing and a column per value. A right
 * click on a header or on the name of a row has what can be done with it. A game that is playing in
 * the editor reads the values as they change.
 */

#include "Assets/Data/DataTableAsset.h"
#include "Core/Core.h"
#include "Editor/Scene/OpenDocument.h"

#include <filesystem>
#include <string>

namespace Lunex {

	class DataTablePanel {
	public:
		DataTablePanel() { s_Instance = this; }
		~DataTablePanel() { if (s_Instance == this) s_Instance = nullptr; }

		static void Open(const std::filesystem::path& path);
		static std::filesystem::path CreateIn(const std::filesystem::path& folder, const std::string& name = "Table");

		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);

	private:
		void Save();
		void DrawToolbar();
		void DrawGrid();
		void DrawHeader(int column);
		void DrawRowName(int row);
		void DrawCell(int row, int column);
		void Paste();

		Ref<DataTableAsset> m_Table;
		std::string m_Search;
		bool m_Open = false, m_ToNewRow = false;
		int m_Focus = 0;

		static inline DataTablePanel* s_Instance = nullptr;
	};

}
