#pragma once

/**
 * @file ScatterPalette.h
 * @brief What the scatter brush paints with and how, as text: kept with the project (EditorScatter.txt), so that it is
 * there the next time.
 */

#include "Scene/EntityClipboardData.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace Lunex {

	struct ScatterSettings {
		float Radius = 2.0f;             // m
		float Spacing = 1.0f;            // m between two objects
		glm::vec2 Scale{ 0.85f, 1.15f }; // of the size the object has, from and to
		float Turn = 180.0f;             // degrees to each side, around its up
		float Tilt = 0.0f;               // degrees
		float Align = 1.0f;              // 0: upright, 1: as the surface
		float Sink = 0.0f;               // m into the surface
		float MaxSlope = 60.0f;          // degrees from the horizontal; steeper surfaces take none
		float Kinds = 4.0f;              // Nature: how many different ones of each plant (each is a mesh of its own)
		bool FromBase = true;            // the lowest point of the object on the surface, else its origin
		bool OneSurface = false;         // a stroke stays on the object it began on
		bool Single = false;             // one per click, exactly under the mouse
	};

	struct ScatterBrush {
		std::string Name;
		std::filesystem::path File, Picture;
		std::vector<ClipboardEntity> Copy;   // what every painted one is a copy of. Read back, one of a file has none yet
		float Base = 0.0f;                   // height of its lowest point over its origin
		float Width = 0.0f;                  // m, the widest of its two sides on the ground
		float Weight = 1.0f;
		bool Use = true;
	};

	struct ScatterPalette {
		ScatterSettings Settings;
		std::vector<ScatterBrush> Brushes;
		std::string Group = "Scatter";       // that takes what is painted

		// Files are written as they are from `root`, when they are in it
		std::string ToText(const std::filesystem::path& root) const;
		// What can be understood of it; the rest stays as it was
		static ScatterPalette FromText(const std::string& text, const std::filesystem::path& root);
	};

}
