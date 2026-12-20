#include "stpch.h"
#include "UIText.h"

#include "Animation/Curves/Expression.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {

	namespace {
		struct Variable { bool IsText = false; double Number = 0.0; std::string Text; };
		std::unordered_map<std::string, Variable> s_Variables;
		UIData::FallbackFn s_Fallback = nullptr;

		bool Find(const std::string& name, Variable& out) {
			if (auto it = s_Variables.find(name); it != s_Variables.end()) { out = it->second; return true; }
			double number = 0.0;
			std::string text;
			if (!s_Fallback || !s_Fallback(name, number, text)) return false;
			out.IsText = !text.empty();
			out.Number = number;
			out.Text = text;
			return true;
		}

		bool IsLetter(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
		bool IsWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

		// An expression ready to run: the engine's expressions know plain names, so player.health is
		// compiled as v0, v1... with the real names aside
		struct Compiled { Anim::Expression Expr; std::vector<std::string> Names; bool Valid = false; };

		const Compiled& Compile(const std::string& source) {
			static std::unordered_map<std::string, Compiled> cache;
			if (auto it = cache.find(source); it != cache.end()) return it->second;
			if (cache.size() > 4096) cache.clear();
			static const std::unordered_set<std::string> words = { "and", "or", "not", "if", "else", "True", "False", "pi" };
			Compiled& c = cache[source];
			std::string text;
			for (size_t i = 0; i < source.size();) {
				if (IsLetter(source[i])) {
					size_t end = i;
					while (end < source.size() && (IsWord(source[end]) || (source[end] == '.' && end + 1 < source.size() && IsLetter(source[end + 1])))) end++;
					const std::string name = source.substr(i, end - i);
					i = end;
					const size_t next = source.find_first_not_of(' ', end);
					const bool function = next != std::string::npos && source[next] == '(';   // max(a, b), but max alone is a variable
					if (words.count(name) || function) { text += name; continue; }
					auto at = std::find(c.Names.begin(), c.Names.end(), name);
					if (at == c.Names.end()) at = c.Names.insert(c.Names.end(), name);
					text += "v" + std::to_string(at - c.Names.begin());
				}
				else if (std::isdigit(static_cast<unsigned char>(source[i])))   // whole: the e of 1e5 is not a name
					while (i < source.size() && (IsWord(source[i]) || source[i] == '.')) text += source[i++];
				else text += source[i++];
			}
			std::vector<std::string> names;
			for (size_t i = 0; i < c.Names.size(); i++) names.push_back("v" + std::to_string(i));
			c.Valid = c.Expr.Compile(text, names);
			return c;
		}

		std::string FormatNumber(double v, const std::string& format) {
			char buffer[400];
			std::string f = format, prefix;
			if (!f.empty() && f[0] == '+') { if (v >= 0.0) prefix = "+"; f.erase(0, 1); }
			if (f == "mm:ss" || f == "m:ss") {
				const long long total = static_cast<long long>(std::max(v, 0.0));
				std::snprintf(buffer, sizeof(buffer), f.size() == 5 ? "%02lld:%02lld" : "%lld:%02lld", total / 60, total % 60);
				return prefix + buffer;
			}
			const bool percent = !f.empty() && f.back() == '%';
			if (percent) { f.pop_back(); v *= 100.0; if (f.empty()) f = "0"; }
			if (f.empty()) {
				// As a person writes it: whole numbers without decimals, else up to three
				if (std::abs(v - std::round(v)) < 1e-9) std::snprintf(buffer, sizeof(buffer), "%.0f", v);
				else {
					std::snprintf(buffer, sizeof(buffer), "%.3f", v);
					size_t n = std::strlen(buffer);
					while (n && buffer[n - 1] == '0') buffer[--n] = 0;
					if (n && buffer[n - 1] == '.') buffer[--n] = 0;
				}
			}
			else {
				const size_t dot = f.find('.');
				const int decimals = dot == std::string::npos ? 0 : static_cast<int>(std::min<size_t>(f.size() - dot - 1, 9));
				const int whole = static_cast<int>(std::min<size_t>(dot == std::string::npos ? f.size() : dot, 20));
				const int width = std::max(whole, 1) + (decimals ? decimals + 1 : 0) + (v < 0.0 ? 1 : 0);
				std::snprintf(buffer, sizeof(buffer), "%0*.*f", width, decimals, v);
			}
			std::string out = buffer;
			if (out[0] == '-' && out.find_first_not_of("-0.") == std::string::npos) out.erase(0, 1);   // no "-0"
			return prefix + out + (percent ? "%" : "");
		}

		std::string Trim(const std::string& s) {
			const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
			return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
		}
	}

	// ============================================================================
	// VARIABLES
	// ============================================================================

	void UIData::Set(const std::string& name, double value) { s_Variables[name] = { false, value, {} }; }
	void UIData::Set(const std::string& name, const std::string& value) { s_Variables[name] = { true, value.empty() ? 0.0 : 1.0, value }; }
	bool UIData::Has(const std::string& name) { Variable v; return Find(name, v); }
	double UIData::Number(const std::string& name, double fallback) { Variable v; return Find(name, v) && !v.IsText ? v.Number : fallback; }
	std::string UIData::Text(const std::string& name) { Variable v; return Find(name, v) ? (v.IsText ? v.Text : FormatNumber(v.Number, {})) : std::string(); }
	void UIData::Clear() { s_Variables.clear(); }
	void UIData::SetFallback(FallbackFn fn) { s_Fallback = fn; }

	std::vector<std::string> UIData::Names() {
		std::vector<std::string> names;
		for (const auto& [name, value] : s_Variables) names.push_back(name);
		std::sort(names.begin(), names.end());
		return names;
	}

	double UIData::Evaluate(const std::string& expression, bool* ok) {
		if (ok) *ok = false;
		const Compiled& c = Compile(expression);
		if (!c.Valid) return 0.0;
		std::vector<double> values(c.Names.size());
		for (size_t i = 0; i < values.size(); i++) {
			Variable v;
			if (!Find(c.Names[i], v)) return 0.0;
			values[i] = v.IsText ? (v.Text.empty() ? 0.0 : 1.0) : v.Number;   // a text is true when not empty
		}
		bool fine = true;
		const double result = c.Expr.Evaluate(values.data(), values.size(), &fine);
		if (ok) *ok = fine;
		return fine ? result : 0.0;
	}

	std::string UIData::Format(const std::string& text) {
		if (text.find_first_of("{}") == std::string::npos) return text;
		std::string out;
		for (size_t i = 0; i < text.size(); i++) {
			const bool twice = i + 1 < text.size() && text[i + 1] == text[i];
			if ((text[i] == '{' || text[i] == '}') && twice) { out += text[i++]; continue; }
			const size_t end = text[i] == '{' ? text.find('}', i) : std::string::npos;
			if (end == std::string::npos) { out += text[i]; continue; }
			const std::string inside = text.substr(i + 1, end - i - 1);
			const size_t colon = inside.find(':');
			const std::string expression = Trim(inside.substr(0, colon)), format = colon == std::string::npos ? std::string() : Trim(inside.substr(colon + 1));
			Variable v;
			bool ok = false;
			double value = 0.0;
			if (Find(expression, v)) out += v.IsText ? v.Text : FormatNumber(v.Number, format);
			else if (value = Evaluate(expression, &ok); ok) out += FormatNumber(value, format);
			else out += text.substr(i, end - i + 1);
			i = end;
		}
		return out;
	}

	// ============================================================================
	// LOCALIZATION
	// ============================================================================

	namespace {
		std::vector<std::string> s_Languages;
		std::string s_Language;
		std::unordered_map<std::string, std::unordered_map<std::string, std::string>> s_Texts;   // key -> language -> text
		std::string s_Folder;
		std::filesystem::file_time_type s_Newest{};
		size_t s_Files = 0;
	}

	std::vector<std::vector<std::string>> Localization::ParseCsv(const std::string& source) {
		std::vector<std::vector<std::string>> rows;
		size_t i = source.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
		// Spreadsheets write ; instead of , in some countries: the header tells
		const std::string header = source.substr(i, source.find('\n', i) - i);
		const char separator = header.find(',') == std::string::npos && header.find(';') != std::string::npos ? ';' : ',';
		std::vector<std::string> row;
		std::string cell;
		bool quoted = false;
		auto endRow = [&] {
			row.push_back(cell);
			cell.clear();
			if (row.size() > 1 || !row[0].empty()) rows.push_back(row);
			row.clear();
		};
		for (; i < source.size(); i++) {
			const char c = source[i];
			if (c == '\r') continue;
			if (quoted) {
				if (c != '"') cell += c;
				else if (i + 1 < source.size() && source[i + 1] == '"') { cell += '"'; i++; }
				else quoted = false;
			}
			else if (c == '"' && cell.empty()) quoted = true;
			else if (c == separator) { row.push_back(cell); cell.clear(); }
			else if (c == '\n') endRow();
			else cell += c;
		}
		if (!cell.empty() || !row.empty()) endRow();
		return rows;
	}

	std::string Localization::WriteCsv(const std::vector<std::vector<std::string>>& rows) {
		std::string out;
		for (const auto& row : rows) {
			for (size_t i = 0; i < row.size(); i++) {
				if (i) out += ',';
				if (row[i].find_first_of(",;\"\n") == std::string::npos) { out += row[i]; continue; }
				out += '"';
				for (char c : row[i]) { if (c == '"') out += '"'; out += c; }
				out += '"';
			}
			out += '\n';
		}
		return out;
	}

	bool Localization::Parse(const std::string& csv) {
		const auto rows = ParseCsv(csv);
		if (rows.empty() || rows[0].size() < 2) return false;
		std::vector<std::string> codes;
		for (size_t c = 1; c < rows[0].size(); c++) {
			codes.push_back(Trim(rows[0][c]));
			if (!codes.back().empty() && std::find(s_Languages.begin(), s_Languages.end(), codes.back()) == s_Languages.end()) s_Languages.push_back(codes.back());
		}
		for (size_t r = 1; r < rows.size(); r++) {
			if (Trim(rows[r][0]).empty()) continue;
			auto& texts = s_Texts[Trim(rows[r][0])];
			for (size_t c = 1; c < rows[r].size() && c <= codes.size(); c++)
				if (!rows[r][c].empty() && !codes[c - 1].empty()) texts[codes[c - 1]] = rows[r][c];
		}
		if (s_Language.empty() && !s_Languages.empty()) s_Language = s_Languages[0];
		return true;
	}

	void Localization::Load(const std::string& folder) {
		std::error_code ec;
		std::vector<std::filesystem::path> files;
		std::filesystem::file_time_type newest{};
		for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
			if (entry.path().extension() != ".csv") continue;
			files.push_back(entry.path());
			newest = files.size() == 1 ? entry.last_write_time(ec) : std::max(newest, entry.last_write_time(ec));
		}
		if (folder == s_Folder && newest == s_Newest && files.size() == s_Files) return;
		const std::string language = s_Language;   // the player's choice stays
		Clear();
		s_Folder = folder;
		s_Newest = newest;
		s_Files = files.size();
		std::sort(files.begin(), files.end());
		for (const auto& file : files) {
			std::ifstream in(file, std::ios::binary);
			std::stringstream text;
			text << in.rdbuf();
			Parse(text.str());
		}
		if (!language.empty()) SetLanguage(language);
	}

	void Localization::Clear() { s_Languages.clear(); s_Language.clear(); s_Texts.clear(); s_Folder.clear(); s_Files = 0; }
	const std::vector<std::string>& Localization::Languages() { return s_Languages; }
	const std::string& Localization::Language() { return s_Language; }

	bool Localization::SetLanguage(const std::string& code) {
		if (std::find(s_Languages.begin(), s_Languages.end(), code) == s_Languages.end()) return false;
		s_Language = code;
		return true;
	}

	bool Localization::Has(const std::string& key) { return s_Texts.count(key) != 0; }

	std::string Localization::Get(const std::string& key) {
		const auto it = s_Texts.find(key);
		if (it == s_Texts.end()) return key;
		if (auto t = it->second.find(s_Language); t != it->second.end()) return t->second;
		for (const auto& language : s_Languages) if (auto t = it->second.find(language); t != it->second.end()) return t->second;
		return key;
	}

	std::vector<std::string> Localization::Keys() {
		std::vector<std::string> keys;
		for (const auto& [key, texts] : s_Texts) keys.push_back(key);
		std::sort(keys.begin(), keys.end());
		return keys;
	}

	std::string Localization::Show(const std::string& text) {
		if (text.size() > 1 && text[0] == '#' && Has(text.substr(1))) return UIData::Format(Get(text.substr(1)));
		return UIData::Format(text);
	}
}
