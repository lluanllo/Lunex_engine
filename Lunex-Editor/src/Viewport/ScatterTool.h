#pragma once

/**
 * @file ScatterTool.h
 * @brief Scatter mode of the viewport: paints objects on the surfaces under the mouse (stones,
 * plants, rubble, furniture). What it paints is a palette of meshes and prefabs dropped from the
 * Content Browser, and of entities of the scene taken as they are, with their materials and
 * components.
 *
 * Every object goes on the triangles it is painted over, no nearer than Spacing to the others of
 * its group. They are ordinary entities under a group. Ctrl erases, and only what is in that group.
 * [ and ] change the radius, Shift+[ / ] the spacing. A stroke is one undo step.
 */

#include "SurfacePick.h"
#include "ViewportProjection.h"

#include "Core/Core.h"
#include "Core/UUID.h"
#include "Scene/Entity.h"
#include "Scene/EntityClipboardData.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <functional>
#include <random>
#include <string>
#include <unordered_set>
#include <vector>

namespace Lunex {

	class EntityOperations;
	class EntitySelection;
	class Scene;
	class Texture2D;

	class ScatterTool {
	public:
		struct Settings {
			float Radius = 2.0f;             // m
			float Spacing = 1.0f;            // m between two objects
			glm::vec2 Scale{ 0.85f, 1.15f }; // of the size the object has, from and to
			float Turn = 180.0f;             // degrees to each side, around its up
			float Tilt = 0.0f;               // degrees
			float Align = 1.0f;              // 0: upright, 1: as the surface
			float Sink = 0.0f;               // m into the surface
			float MaxSlope = 60.0f;          // degrees from the horizontal; steeper surfaces take none
			bool FromBase = true;            // the lowest point of the object on the surface, else its origin
			bool OneSurface = false;         // a stroke stays on the object it began on
			bool Single = false;             // one per click, exactly under the mouse
		};

		ScatterTool(EntityOperations& operations, EntitySelection& selection) : m_Operations(operations), m_Selection(selection) {}

		// Once a frame in Scatter mode. `canStart`: the mouse is over the image and nothing else takes the click
		void Update(Scene& scene, const ViewportProjection& projection, bool canStart);
		bool IsStroking() const { return m_Stroking; }
		void Cancel() { m_Stroking = false; }

		void AddFile(const std::filesystem::path& path);   // .lumesh, .luprefab, or a model with its .lumesh next to it
		void AddSelection();
		void Clear() { m_Brushes.clear(); m_Group = 0; m_GroupName = "Scatter"; m_Stroking = false; }   // another project

		void DrawSettings();   // in the header of the viewport
		void DrawPalette(Scene& scene, const ViewportRect& viewport, bool enabled);
		bool IsOver() const { return m_Over; }

		// Picture of a file (the one of the Content Browser). Null while there is none
		std::function<Ref<Texture2D>(const std::filesystem::path&)> Thumbnail;

	private:
		struct Brush {
			std::string Name;
			std::filesystem::path File, Picture;
			std::vector<ClipboardEntity> Copy;   // what every painted one is a copy of
			float Base = 0.0f;                   // height of its lowest point over its origin
			float Width = 0.0f;                  // m, the widest of its two sides on the ground
			float Weight = 1.0f;
			bool Use = true;
		};

		void Dab(Scene& scene, const SurfacePick::Hit& at, bool first);
		void Erase(Scene& scene, const SurfacePick::Hit& at);
		bool Place(Scene& scene, const SurfacePick::Hit& at);
		// The copy it makes the others of. False: the file can't be used
		bool Prepare(Scene& scene, Brush& brush);
		void Measure(Scene& scene, Entity entity, Brush& brush) const;
		void Add(Brush brush);
		Brush* Choose();
		Entity Group(Scene& scene, bool create);
		float Random(float from, float to) { return std::uniform_real_distribution<float>(from, to)(m_Random); }
		void HandleKeys();
		void DrawCursor(const ViewportProjection& projection, const SurfacePick::Hit& at, bool erase) const;

		EntityOperations& m_Operations;
		EntitySelection& m_Selection;
		Settings m_Settings;
		std::vector<Brush> m_Brushes;
		uint64_t m_Group = 0;
		std::string m_GroupName = "Scatter";
		std::mt19937 m_Random{ 1u };

		bool m_Stroking = false, m_Over = false;
		glm::vec3 m_LastDab{ 0.0f };
		uint32_t m_Surface = 0;                          // what the stroke began on
		std::vector<glm::vec3> m_Taken;                  // where the objects of the group near the dab are
		std::unordered_set<uint32_t> m_Skip;             // the group with all it holds: nothing is painted on it
		size_t m_SkipCount = 0;
	};

}
