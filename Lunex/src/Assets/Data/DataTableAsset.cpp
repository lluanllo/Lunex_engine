#include "stpch.h"
#include "DataTableAsset.h"

#include "Assets/Animation/FileCache.h"
#include "Log/Log.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>

namespace Lunex {

	namespace {
		FileCache<DataTableAsset> s_Cache;

		// The numbers at the start of a text (spaces or commas between them); how many
		int ReadNumbers(const std::string& text, float* out, int max) {
			const char* at = text.data();
			const char* end = at + text.size();
			int n = 0;
			while (n < max) {
				while (at < end && (*at == ' ' || *at == ',' || *at == '+')) at++;
				float value = 0.0f;
				const auto [next, error] = std::from_chars(at, end, value);
				if (error != std::errc() || !std::isfinite(value)) break;
				out[n++] = value;
				at = next;
			}
			return n;
		}

		std::string EmptyOf(const std::string& type) {
			switch (DataTableAsset::NumbersOf(type)) {
				case 1: return "0";
				case 3: return "0 0 0";
				case 4: return "1 1 1 1";
				default: return "";
			}
		}

		// A value as a column of this type keeps it; what is not a number becomes `fallback`
		std::string Fit(const std::string& type, const std::string& value, const std::string& fallback) {
			const int numbers = DataTableAsset::NumbersOf(type);
			if (numbers == 0) return value;
			if (type == "Bool") {
				if (value == "true" || value == "TRUE" || value == "yes") return "1";
				if (value == "false" || value == "FALSE" || value == "no") return "0";
			}
			float v[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
			if (ReadNumbers(value, v, numbers) == 0) return fallback;
			if (type == "Bool") return v[0] != 0.0f ? "1" : "0";
			std::string out;
			char b[32];
			for (int i = 0; i < numbers; i++) {
				snprintf(b, sizeof(b), type == "Int" ? "%.0f" : "%.7g", v[i]);
				if (i) out += ' ';
				out += b;
			}
			return out;
		}

		template<typename T>
		int IndexOf(const std::vector<T>& list, const std::string& name) {
			for (size_t i = 0; i < list.size(); i++) if (list[i].Name == name) return static_cast<int>(i);
			return -1;
		}

		template<typename T>
		std::string FreeName(const std::vector<T>& list, const std::string& wanted) {
			std::string name = wanted;
			for (int i = 2; IndexOf(list, name) >= 0; i++) name = wanted + " " + std::to_string(i);
			return name;
		}

		template<typename T>
		void Move(std::vector<T>& list, int from, int to) {
			T moved = std::move(list[static_cast<size_t>(from)]);
			list.erase(list.begin() + from);
			list.insert(list.begin() + to, std::move(moved));
		}

		std::vector<std::string> Split(const std::string& line) {
			std::vector<std::string> cells;
			size_t at = 0;
			for (;;) {
				const size_t tab = line.find('\t', at);
				cells.push_back(line.substr(at, tab == std::string::npos ? tab : tab - at));
				if (tab == std::string::npos) return cells;
				at = tab + 1;
			}
		}

		// Tabs and line ends are what separates cells
		std::string OneCell(std::string text) {
			for (char& c : text) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
			return text;
		}
	}

	const std::vector<std::string>& DataTableAsset::Types() {
		static const std::vector<std::string> types = { "Float", "Int", "Bool", "Text", "Vector", "Color", "Asset" };
		return types;
	}

	int DataTableAsset::NumbersOf(const std::string& type) {
		return type == "Float" || type == "Int" || type == "Bool" ? 1 : type == "Vector" ? 3 : type == "Color" ? 4 : 0;
	}

	// ------------------------------------------------------------------ reading

	int DataTableAsset::FindRow(const std::string& name) const { return IndexOf(m_Rows, name); }
	int DataTableAsset::FindColumn(const std::string& name) const { return IndexOf(m_Columns, name); }

	const std::string* DataTableAsset::Find(const std::string& row, const std::string& column) const {
		const int r = FindRow(row), c = FindColumn(column);
		return r < 0 || c < 0 ? nullptr : &m_Rows[static_cast<size_t>(r)].Cells[static_cast<size_t>(c)];
	}

	int DataTableAsset::Numbers(const std::string& row, const std::string& column, float* out4) const {
		std::fill_n(out4, 4, 0.0f);
		const std::string* cell = Find(row, column);
		if (!cell) return -1;
		const int numbers = NumbersOf(m_Columns[static_cast<size_t>(FindColumn(column))].Type);
		ReadNumbers(*cell, out4, numbers);
		return numbers;
	}

	// ------------------------------------------------------------------ changes

	std::string DataTableAsset::FreeRowName(const std::string& wanted) const { return FreeName(m_Rows, wanted); }
	std::string DataTableAsset::FreeColumnName(const std::string& wanted) const { return FreeName(m_Columns, wanted); }

	bool DataTableAsset::AddRow(const std::string& name, int at) {
		if (name.empty() || FindRow(name) >= 0) return false;
		DataTableRow row{ name, {} };
		for (const DataTableColumn& c : m_Columns) row.Cells.push_back(c.Default);
		m_Rows.insert(HasRow(at) ? m_Rows.begin() + at : m_Rows.end(), std::move(row));
		return Edited();
	}

	bool DataTableAsset::DuplicateRow(int row) {
		if (!HasRow(row)) return false;
		DataTableRow copy = m_Rows[static_cast<size_t>(row)];
		copy.Name = FreeRowName(copy.Name);
		m_Rows.insert(m_Rows.begin() + row + 1, std::move(copy));
		return Edited();
	}

	bool DataTableAsset::RenameRow(int row, const std::string& name) {
		if (!HasRow(row) || name.empty() || FindRow(name) >= 0) return false;
		m_Rows[static_cast<size_t>(row)].Name = name;
		return Edited();
	}

	bool DataTableAsset::RemoveRow(int row) {
		if (!HasRow(row)) return false;
		m_Rows.erase(m_Rows.begin() + row);
		return Edited();
	}

	bool DataTableAsset::MoveRow(int from, int to) {
		if (!HasRow(from) || !HasRow(to) || from == to) return false;
		Move(m_Rows, from, to);
		return Edited();
	}

	bool DataTableAsset::AddColumn(const DataTableColumn& column) {
		const auto& types = Types();
		if (column.Name.empty() || FindColumn(column.Name) >= 0 || std::find(types.begin(), types.end(), column.Type) == types.end()) return false;
		DataTableColumn c = column;
		c.Default = Fit(c.Type, c.Default, EmptyOf(c.Type));
		for (DataTableRow& row : m_Rows) row.Cells.push_back(c.Default);
		m_Columns.push_back(std::move(c));
		return Edited();
	}

	bool DataTableAsset::RenameColumn(int column, const std::string& name) {
		if (!HasColumn(column) || name.empty() || FindColumn(name) >= 0) return false;
		m_Columns[static_cast<size_t>(column)].Name = name;
		return Edited();
	}

	bool DataTableAsset::SetColumnType(int column, const std::string& type) {
		const auto& types = Types();
		if (!HasColumn(column) || std::find(types.begin(), types.end(), type) == types.end()) return false;
		DataTableColumn& c = m_Columns[static_cast<size_t>(column)];
		if (c.Type == type) return false;
		c.Type = type;
		c.Default = Fit(type, c.Default, EmptyOf(type));
		for (DataTableRow& row : m_Rows) { std::string& cell = row.Cells[static_cast<size_t>(column)]; cell = Fit(type, cell, c.Default); }
		return Edited();
	}

	bool DataTableAsset::SetColumnDefault(int column, const std::string& value) {
		if (!HasColumn(column)) return false;
		DataTableColumn& c = m_Columns[static_cast<size_t>(column)];
		c.Default = Fit(c.Type, value, EmptyOf(c.Type));
		return Edited();
	}

	bool DataTableAsset::RemoveColumn(int column) {
		if (!HasColumn(column)) return false;
		m_Columns.erase(m_Columns.begin() + column);
		for (DataTableRow& row : m_Rows) row.Cells.erase(row.Cells.begin() + column);
		return Edited();
	}

	bool DataTableAsset::MoveColumn(int from, int to) {
		if (!HasColumn(from) || !HasColumn(to) || from == to) return false;
		Move(m_Columns, from, to);
		for (DataTableRow& row : m_Rows) Move(row.Cells, from, to);
		return Edited();
	}

	bool DataTableAsset::SetCell(int row, int column, const std::string& value) {
		if (!HasRow(row) || !HasColumn(column)) return false;
		const DataTableColumn& c = m_Columns[static_cast<size_t>(column)];
		std::string& cell = m_Rows[static_cast<size_t>(row)].Cells[static_cast<size_t>(column)];
		cell = Fit(c.Type, value, cell);
		return Edited();
	}

	// ------------------------------------------------------------------ spreadsheets

	std::string DataTableAsset::ToTabs() const {
		std::string out = "Name";
		for (const DataTableColumn& c : m_Columns) out += '\t' + OneCell(c.Name);
		for (const DataTableRow& row : m_Rows) {
			out += '\n' + OneCell(row.Name);
			for (const std::string& cell : row.Cells) out += '\t' + OneCell(cell);
		}
		return out + '\n';
	}

	int DataTableAsset::FromTabs(const std::string& text) {
		std::istringstream in(text);
		std::string line;
		auto next = [&] {
			if (!std::getline(in, line)) return false;
			if (!line.empty() && line.back() == '\r') line.pop_back();
			return true;
		};
		if (!next()) return 0;
		const std::vector<std::string> header = Split(line);
		if (header.size() < 2) return 0;
		std::vector<int> columns(header.size(), -1);
		for (size_t i = 1; i < header.size(); i++) {
			if (header[i].empty()) continue;
			if (FindColumn(header[i]) < 0) AddColumn({ header[i], "Text", "" });
			columns[i] = FindColumn(header[i]);
		}
		int lines = 0;
		while (next()) {
			const std::vector<std::string> cells = Split(line);
			if (cells[0].empty()) continue;
			if (FindRow(cells[0]) < 0) AddRow(cells[0]);
			const int row = FindRow(cells[0]);
			for (size_t i = 1; i < cells.size() && i < columns.size(); i++) if (columns[i] >= 0) SetCell(row, columns[i], cells[i]);
			lines++;
		}
		return lines;
	}

	// ------------------------------------------------------------------ file

	std::string DataTableAsset::ToText() const {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "DataTable" << YAML::Value << 1;
		out << YAML::Key << "Columns" << YAML::Value << YAML::BeginSeq;
		for (const DataTableColumn& c : m_Columns) {
			out << YAML::Flow << YAML::BeginMap << YAML::Key << "Name" << YAML::Value << c.Name << YAML::Key << "Type" << YAML::Value << c.Type
				<< YAML::Key << "Default" << YAML::Value << YAML::DoubleQuoted << c.Default << YAML::EndMap;
		}
		out << YAML::EndSeq;
		// One value per line: two people changing two cells do not collide in git
		out << YAML::Key << "Rows" << YAML::Value << YAML::BeginSeq;
		for (const DataTableRow& row : m_Rows) {
			out << YAML::BeginMap << YAML::Key << "Row" << YAML::Value << row.Name << YAML::Key << "Values" << YAML::Value << YAML::BeginMap;
			for (size_t i = 0; i < m_Columns.size(); i++) out << YAML::Key << m_Columns[i].Name << YAML::Value << row.Cells[i];
			out << YAML::EndMap << YAML::EndMap;
		}
		out << YAML::EndSeq << YAML::EndMap;
		return std::string(out.c_str()) + "\n";
	}

	bool DataTableAsset::Read(const std::string& text) {
		DataTableAsset read;
		try {
			const YAML::Node data = YAML::Load(text);
			if (!data.IsMap() || !data["DataTable"]) { LNX_LOG_ERROR("Data table: this is not one"); return false; }
			for (const auto& c : data["Columns"])
				if (!read.AddColumn({ c["Name"].as<std::string>(""), c["Type"].as<std::string>("Float"), c["Default"].as<std::string>("") }))
					LNX_LOG_WARN("Data table: column '{0}' left out (repeated, without a name or of an unknown type)", c["Name"].as<std::string>(""));
			for (const auto& r : data["Rows"]) {
				const std::string name = r["Row"].as<std::string>("");
				if (!read.AddRow(name)) { LNX_LOG_WARN("Data table: row '{0}' left out (repeated or without a name)", name); continue; }
				const int row = static_cast<int>(read.m_Rows.size()) - 1;
				for (const auto& value : r["Values"]) {
					const int column = read.FindColumn(value.first.as<std::string>());
					if (column >= 0) read.SetCell(row, column, value.second.as<std::string>(""));
				}
			}
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Data table: {0}", e.what()); return false; }
		m_Columns = std::move(read.m_Columns);
		m_Rows = std::move(read.m_Rows);
		return true;
	}

	bool DataTableAsset::FromText(const std::string& text) { return Read(text) && Edited(); }

	bool DataTableAsset::Save() {
		std::error_code ec;
		std::filesystem::create_directories(Path.parent_path(), ec);
		std::ofstream file(Path, std::ios::binary);
		if (!file) return false;
		file << ToText();
		file.close();
		if (!file) return false;
		m_Dirty = false;
		s_Cache.SavedInPlace(Path, this);
		return true;
	}

	Ref<DataTableAsset> DataTableAsset::Load(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file) return nullptr;
		std::stringstream text;
		text << file.rdbuf();
		auto table = CreateRef<DataTableAsset>();
		table->Path = path;
		if (!table->Read(text.str())) { LNX_LOG_ERROR("Data table: cannot read {0}", path.string()); return nullptr; }
		static std::atomic<uint32_t> s_Loads{ 0 };
		table->m_Version = ++s_Loads << 16;   // (one that is read again is another version)
		return table;
	}

	Ref<DataTableAsset> DataTableAsset::GetOrLoad(const std::filesystem::path& path) {
		if (path.empty()) return nullptr;
		return s_Cache.Get(path, [](const std::filesystem::path& p) { return Load(p); }, [](const DataTableAsset& t) { return t.IsDirty(); });
	}

	void DataTableAsset::Forget() {
		m_Dirty = false;
		s_Cache.Forget(Path);
	}

	Ref<DataTableAsset> DataTableAsset::CreateNew(const std::filesystem::path& path) {
		auto table = CreateRef<DataTableAsset>();
		table->Path = path;
		table->AddColumn({ "Value", "Float", "0" });
		table->AddRow("Row");
		return table->Save() ? table : nullptr;
	}

}
