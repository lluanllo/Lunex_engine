#pragma once

/**
 * @file TextUtils.h
 * @brief Small text helpers: comparing without upper / lower case, lists separated by commas.
 */

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace Lunex::TextUtils {

	inline std::string Trim(const std::string& text) {
		size_t a = 0, b = text.size();
		while (a < b && std::isspace(static_cast<unsigned char>(text[a]))) a++;
		while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) b--;
		return text.substr(a, b - a);
	}

	inline bool SameNoCase(const std::string& a, const std::string& b) {
		if (a.size() != b.size()) return false;
		for (size_t i = 0; i < a.size(); i++)
			if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
		return true;
	}

	// "Enemy, Player" -> { "Enemy", "Player" }; empty entries are dropped
	inline std::vector<std::string> SplitList(const std::string& text, char separator = ',') {
		std::vector<std::string> list;
		for (size_t start = 0; start <= text.size();) {
			const size_t end = std::min(text.find(separator, start), text.size());
			if (std::string entry = Trim(text.substr(start, end - start)); !entry.empty()) list.push_back(std::move(entry));
			start = end + 1;
		}
		return list;
	}

}
