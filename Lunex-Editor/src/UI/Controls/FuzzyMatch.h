#pragma once

/**
 * @file FuzzyMatch.h
 * @brief How well a name answers what was typed in a search box: "ptl" finds "Point Light", and what
 * starts with the text goes before what only contains it.
 */

#include <cctype>
#include <string_view>

namespace Lunex::UI {

	namespace FuzzyDetail {
		inline char Lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
		inline bool StartsWord(std::string_view text, size_t at) {
			return at == 0 || !std::isalnum(static_cast<unsigned char>(text[at - 1]));
		}

		// 0: not there. Whole words and beginnings first; the letters in order, last
		inline int Word(std::string_view text, std::string_view word, bool scattered) {
			int best = 0;
			for (size_t at = 0; at + word.size() <= text.size(); at++) {
				size_t n = 0;
				while (n < word.size() && Lower(text[at + n]) == Lower(word[n])) n++;
				if (n < word.size()) continue;
				const int score = at == 0 ? (word.size() == text.size() ? 100 : 90) : StartsWord(text, at) ? 75 : 50;
				if (score > best) best = score;
			}
			if (best > 0 || !scattered || word.empty()) return best;
			// Every letter in order, the first one starting a word
			size_t from = 0;
			while (from < text.size() && !(StartsWord(text, from) && Lower(text[from]) == Lower(word[0]))) from++;
			size_t n = 0;
			for (size_t i = from; i < text.size() && n < word.size(); i++)
				if (Lower(text[i]) == Lower(word[n])) n++;
			return n == word.size() ? 25 : 0;
		}
	}

	// 0: it does not match. Every word typed has to be in the name, or in `also` (category, help), which counts less
	inline int FuzzyMatch(std::string_view typed, std::string_view name, std::string_view also = {}) {
		int total = 0, words = 0;
		for (size_t at = 0; at < typed.size();) {
			while (at < typed.size() && typed[at] == ' ') at++;
			size_t end = at;
			while (end < typed.size() && typed[end] != ' ') end++;
			if (end == at) break;
			const std::string_view word = typed.substr(at, end - at);
			int score = FuzzyDetail::Word(name, word, true);
			// (one letter is in every help text)
			if (score < 50 && word.size() > 1) {
				const int other = FuzzyDetail::Word(also, word, false) / 3;
				if (other > score) score = other;
			}
			if (score == 0) return 0;
			total += score;
			words++;
			at = end;
		}
		return words == 0 ? 1 : total / words;
	}

}
