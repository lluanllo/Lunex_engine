#include "stpch.h"
#include "ScriptBindings.h"

#include "Assets/Data/DataTableAsset.h"
#include "Log/Log.h"
#include "Project/Project.h"

#include <algorithm>
#include <unordered_set>

// "Lunex.Data": data tables (.ludata). A script holds a number, the place of the file in s_Files: the table
// itself is asked for each time, so an edit in the editor or on disk is seen at once

namespace Lunex::ScriptBindings {

	namespace {
		std::vector<std::filesystem::path>& Files() { static std::vector<std::filesystem::path> files; return files; }

		Ref<DataTableAsset> TableOf(int table) {
			const auto& files = Files();
			return table >= 0 && table < static_cast<int>(files.size()) ? DataTableAsset::GetOrLoad(files[static_cast<size_t>(table)]) : nullptr;
		}

		// A name that is not in the table is a typing mistake: said once
		void WarnMissing(const DataTableAsset& t, const char* row, const char* column) {
			static std::unordered_set<std::string> said;
			const std::string what = t.Path.filename().string() + ": " + (t.FindRow(row) < 0 ? std::string("no row '") + row : std::string("no column '") + column) + "'";
			if (said.size() < 256 && said.insert(what).second) LNX_LOG_WARN("[Script] data table {0}", what);
		}
	}

	void BindDataService() {
		static DataService t{};
		t.Size = sizeof(DataService);
		t.Open = [](const char* path) {
			if (!path || !*path) return -1;
			const std::filesystem::path file = Project::ResolveAssetPath(path);
			if (!DataTableAsset::GetOrLoad(file)) { LNX_LOG_WARN("[Script] data.Open: cannot read the table {0}", file.string()); return -1; }
			auto& files = Files();
			const auto it = std::find(files.begin(), files.end(), file);
			if (it != files.end()) return static_cast<int>(it - files.begin());
			files.push_back(file);
			return static_cast<int>(files.size()) - 1;
		};
		t.GetVersion = [](int table) { const auto d = TableOf(table); return d ? d->GetVersion() : 0u; };
		t.RowCount = [](int table) { const auto d = TableOf(table); return d ? static_cast<int>(d->Rows().size()) : 0; };
		t.ColumnCount = [](int table) { const auto d = TableOf(table); return d ? static_cast<int>(d->Columns().size()) : 0; };
		t.GetRowName = [](int table, int row, char* out, int size) {
			const auto d = TableOf(table);
			return CopyText(d && row >= 0 && row < static_cast<int>(d->Rows().size()) ? d->Rows()[static_cast<size_t>(row)].Name : std::string(), out, size);
		};
		t.GetColumnName = [](int table, int column, char* out, int size) {
			const auto d = TableOf(table);
			return CopyText(d && column >= 0 && column < static_cast<int>(d->Columns().size()) ? d->Columns()[static_cast<size_t>(column)].Name : std::string(), out, size);
		};
		t.Has = [](int table, const char* row, const char* column) {
			const auto d = TableOf(table);
			return d && row && d->FindRow(row) >= 0 && (!column || !*column || d->FindColumn(column) >= 0);
		};
		t.Get = [](int table, const char* row, const char* column, float* out4) {
			const auto d = TableOf(table);
			if (!d || !row || !column || !out4) return -1;
			const int numbers = d->Numbers(row, column, out4);
			if (numbers < 0) WarnMissing(*d, row, column);
			return numbers;
		};
		t.GetText = [](int table, const char* row, const char* column, char* out, int size) {
			const auto d = TableOf(table);
			const std::string* cell = d && row && column ? d->Find(row, column) : nullptr;
			if (d && row && column && !cell) WarnMissing(*d, row, column);
			return cell ? CopyText(*cell, out, size) : -1;
		};
		RegisterService("Lunex.Data", &t);
	}

}
