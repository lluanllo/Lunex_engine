#pragma once

/**
 * @file UIText.h
 * @brief Data of the interface: named variables set by the game, shown in texts as {player.health}
 * or {coins * 2:0} and read by bindings ("player.health < 20"), and the translations.
 */

#include <string>
#include <vector>

namespace Lunex {

	// Variables (global, kept while the game runs). A name not set here is looked for in the values
	// of the save game, so those can be shown too
	class UIData {
	public:
		static void Set(const std::string& name, double value);
		static void Set(const std::string& name, const std::string& value);
		static bool Has(const std::string& name);
		static double Number(const std::string& name, double fallback = 0.0);
		static std::string Text(const std::string& name);
		static void Clear();
		static std::vector<std::string> Names();

		// Value of an expression ("health / max_health", "coins >= 10 and not paused"). `ok` is false
		// when it does not parse or uses a name that has no value
		static double Evaluate(const std::string& expression, bool* ok = nullptr);

		// Replaces {expression} and {expression:format}; {{ is a brace. Formats: 0 (whole), 0.0, 000
		// (zeros), % (percent), mm:ss (time from seconds), + (with its sign). Unknown names stay as written
		static std::string Format(const std::string& text);

		// Where names not set here come from: returns false when it has none
		using FallbackFn = bool (*)(const std::string& name, double& number, std::string& text);
		static void SetFallback(FallbackFn fn);
	};

	// Translations from Assets/Localization/*.csv: the first row is "key,en,es,..." and each other
	// row a text. The first language is the one shown when another lacks a text
	class Localization {
	public:
		static void Load(const std::string& folder);   // reads every .csv (again when they changed)
		static bool Parse(const std::string& csv);     // adds a table
		static void Clear();

		static const std::vector<std::string>& Languages();
		static const std::string& Language();
		static bool SetLanguage(const std::string& code);

		static bool Has(const std::string& key);
		static std::string Get(const std::string& key);   // the key itself when it is missing
		static std::vector<std::string> Keys();

		// What an element shows: "#menu.play" translated, then {variables} replaced
		static std::string Show(const std::string& text);

		static std::vector<std::vector<std::string>> ParseCsv(const std::string& text);
		static std::string WriteCsv(const std::vector<std::vector<std::string>>& rows);
	};
}
