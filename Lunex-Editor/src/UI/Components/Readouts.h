#pragma once

/**
 * @file Readouts.h
 * @brief How the panels show what they measure: numbers in tiles, lines along time, rows with a
 * bar of how much of the total they are, and short labels with a state. They take the colours of
 * the theme and the width there is.
 */

#include "../UICore.h"
#include "../Icons/Icons.h"

#include <initializer_list>
#include <span>
#include <string>

namespace Lunex::UI {

	struct Tile {
		const char* Label;
		std::string Value;
		Color Tint = Colors::TextPrimary();
		const char* Help = nullptr;
	};
	// In as many columns as fit
	void Tiles(std::initializer_list<Tile> tiles);

	struct PlotLine {
		const char* Name;
		std::span<const float> Values;   // the last one is now
		Color Tint;
	};
	// `room`: how many values the whole width is. `format`: one value ("%.1f KB/s"). `least`: the top never goes below it
	void Plot(const char* id, std::initializer_list<PlotLine> lines, size_t room, const char* format, float least, float height = 84.0f);

	// A line of a list with the bar of its part behind. True when clicked
	bool BarRow(const char* id, const std::string& name, const std::string& detail, const std::string& value, float part, const Color& tint);

	// A state in a rounded label, on the line of the text around it
	void Pill(const char* text, const Color& tint);
	// Several names one after another, going to the next line when they do not fit
	void Chips(std::span<const std::string> names);

	// A note that has to be seen, with its icon and a strip of its colour
	void Note(Icon icon, const Color& tint, const std::string& text);

}
