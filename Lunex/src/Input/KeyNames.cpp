#include "stpch.h"
#include "KeyNames.h"

#include "Core/Input.h"
#include "Core/KeyCodes.h"

namespace Lunex::KeyNames {

	namespace {
		// (Lunex key codes = GLFW)
		const std::vector<std::pair<std::string, int>>& Keys() {
			static const std::vector<std::pair<std::string, int>> keys = [] {
				std::vector<std::pair<std::string, int>> k = {
					{ "Space", 32 }, { "Enter", 257 }, { "Escape", 256 }, { "Tab", 258 }, { "Backspace", 259 }, { "Delete", 261 },
					{ "Left Shift", 340 }, { "Left Ctrl", 341 }, { "Left Alt", 342 }, { "Right Shift", 344 }, { "Right Ctrl", 345 },
					{ "Up", 265 }, { "Down", 264 }, { "Left", 263 }, { "Right", 262 }, { "Home", 268 }, { "End", 269 }, { "Page Up", 266 }, { "Page Down", 267 },
				};
				for (char c = 'A'; c <= 'Z'; c++) k.push_back({ std::string(1, c), static_cast<int>(c) });
				for (char c = '0'; c <= '9'; c++) k.push_back({ std::string(1, c), static_cast<int>(c) });
				for (int i = 1; i <= 12; i++) k.push_back({ "F" + std::to_string(i), 289 + i });
				return k;
			}();
			return keys;
		}
	}

	const std::vector<std::string>& All() {
		static const std::vector<std::string> names = [] { std::vector<std::string> n; for (const auto& k : Keys()) n.push_back(k.first); return n; }();
		return names;
	}

	int Find(const std::string& name) {
		for (const auto& k : Keys()) if (k.first == name) return k.second;
		return -1;
	}

	bool IsDown(const std::string& name) {
		const int code = Find(name);
		return code >= 0 && Input::IsKeyPressed(static_cast<KeyCode>(code));
	}

}
