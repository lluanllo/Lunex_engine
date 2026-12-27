#pragma once

/**
 * @file DataTableAsset.h
 * @brief The game's own numbers as an asset (.ludata): rows by name (weapons, waves, prices), columns
 * with a type. Edited as a grid in the editor; read by scripts (data.Open) and blueprints. What the
 * editor changes is what a running game reads, without saving.
 *
 * A cell is kept as text ("25", "1", "0.2 0.4 1"): the same form as in the file.
 */

#include "Core/Core.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	inline constexpr const char* DataTableExtension = ".ludata";

	struct DataTableColumn {
		std::string Name;
		std::string Type = "Float";   // one of DataTableAsset::Types()
		std::string Default;          // what a new row gets
	};

	struct DataTableRow {
		std::string Name;
		std::vector<std::string> Cells;   // one per column
	};

	class DataTableAsset {
	public:
		std::filesystem::path Path;

		static const std::vector<std::string>& Types();   // Float, Int, Bool, Text, Vector, Color, Asset
		static int NumbersOf(const std::string& type);    // that a cell has; 0: text

		const std::vector<DataTableColumn>& Columns() const { return m_Columns; }
		const std::vector<DataTableRow>& Rows() const { return m_Rows; }
		int FindRow(const std::string& name) const;       // -1: none
		int FindColumn(const std::string& name) const;
		const std::string* Find(const std::string& row, const std::string& column) const;
		// Numbers of a cell (up to 4; the rest 0); how many its column has, 0 for text, -1 when there is no such cell
		int Numbers(const std::string& row, const std::string& column, float* out4) const;

		// ---- Changes: false when they cannot be (a name that is empty or taken, an index outside) ----
		bool AddRow(const std::string& name, int at = -1);
		bool DuplicateRow(int row);
		bool RenameRow(int row, const std::string& name);
		bool RemoveRow(int row);
		bool MoveRow(int from, int to);
		bool AddColumn(const DataTableColumn& column);
		bool RenameColumn(int column, const std::string& name);
		bool SetColumnType(int column, const std::string& type);   // cells that cannot be read as it become its default
		bool SetColumnDefault(int column, const std::string& value);
		bool RemoveColumn(int column);
		bool MoveColumn(int from, int to);
		bool SetCell(int row, int column, const std::string& value);
		// "Row", "Row 2", "Row 3"...: one that is free
		std::string FreeRowName(const std::string& wanted) const;
		std::string FreeColumnName(const std::string& wanted) const;

		// For a spreadsheet: a first line with the column names, then a line per row, separated by tabs
		std::string ToTabs() const;
		// Rows and columns that exist (by name) are changed, the others added. Lines read; 0: it has no table
		int FromTabs(const std::string& text);

		uint32_t GetVersion() const { return m_Version; }   // changes with every edit
		bool IsDirty() const { return m_Dirty; }

		std::string ToText() const;
		bool FromText(const std::string& text);             // an edit (undo)
		bool Save();
		static Ref<DataTableAsset> Load(const std::filesystem::path& path);
		static Ref<DataTableAsset> GetOrLoad(const std::filesystem::path& path);   // shared; reloads a file that changed on disk
		// The changes made here are thrown away: the next GetOrLoad reads the file
		void Forget();
		static Ref<DataTableAsset> CreateNew(const std::filesystem::path& path);

	private:
		bool Read(const std::string& text);
		bool Edited() { m_Version++; m_Dirty = true; return true; }
		bool HasRow(int i) const { return i >= 0 && i < static_cast<int>(m_Rows.size()); }
		bool HasColumn(int i) const { return i >= 0 && i < static_cast<int>(m_Columns.size()); }

		std::vector<DataTableColumn> m_Columns;
		std::vector<DataTableRow> m_Rows;
		uint32_t m_Version = 1;
		bool m_Dirty = false;
	};

}
