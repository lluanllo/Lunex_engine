#pragma once

/**
 * @file Grown.h
 * @brief A recipe as the renderers want it: a model and a material per part. It is built on a worker (Growing) and gets its
 * GPU buffers on the graphics thread (Finish). All the entities with the same file and variation share one (Garden), so a
 * forest is drawn as copies of a few trees.
 */

#include "Builder.h"
#include "Core/Core.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace Lunex { class Model; class MaterialAsset; }

namespace Lunex::Nature {

	struct HairGrowth;

	struct Grown {
		Ref<Model> Shown;                               // null: it has nothing to draw
		std::vector<Ref<MaterialAsset>> Materials;      // of each submesh
		std::vector<std::pair<uint32_t, Skin>> Parts;   // whose each submesh is
		std::vector<Segment> Trunks;
		std::vector<Grip> Grips;
		std::vector<std::pair<uint32_t, uint32_t>> Pieces;
		glm::vec3 Min{ 0.0f }, Max{ 0.0f };
		size_t Triangles = 0;
		bool Sways = false;                             // the wind moves some of it
		std::string Warning;
		std::vector<glm::vec3> SolidPoints;             // see SolidOf
		std::vector<uint32_t> SolidIndices;
	};
	// Opens the photographs and models that a recipe uses, for Build to find them. Main thread
	void OpenAll(const Recipe& recipe);
	// `before`: its materials are used again for the same parts, with the new values
	// What stops things that move: tubes for the trunks, and the rocks as they are. Empty: nothing does (grass, flowers)
	void SolidOf(const Recipe& recipe, const Shape& shape, std::vector<glm::vec3>& points, std::vector<uint32_t>& indices);
	Ref<Grown> Finish(const Recipe& recipe, Shape&& shape, const Grown* before = nullptr);
	// Hair, with the bones and strands each vertex goes with
	Ref<Grown> Finish(HairGrowth&& growth, const Grown* before = nullptr);

	class Growing {
	public:
		static std::shared_ptr<Growing> Start(Recipe recipe);
		bool IsDone() const { return m_Done.load(std::memory_order_acquire); }
		void Wait() const { m_Done.wait(false, std::memory_order_acquire); }
		void Stop() { m_Stop = true; }                  // nobody wants it any more: it ends soon, with Shape::Stopped
		const Recipe& Of() const { return m_Recipe; }
		Shape& Result() { return m_Shape; }             // once it is done

	private:
		explicit Growing(Recipe recipe) : m_Recipe(std::move(recipe)) {}
		void Run();
		Recipe m_Recipe;
		Shape m_Shape;
		std::atomic<bool> m_Done{ false }, m_Stop{ false };
	};

	// What the entities of any scene show, by file and variation. Graphics thread
	class Garden {
	public:
		static Garden& Get();

		// Null while it grows (`failed`: there is no such file). `wait`: now, however long it takes
		Ref<Grown> Find(const std::string& path, uint32_t variation, bool wait, bool& failed);
		// Something is still growing
		bool IsBusy() const { return !m_Growing.empty(); }
		void Clear();

	private:
		struct Plant {
			std::weak_ptr<Grown> Shown;
			std::filesystem::file_time_type Time{};
			float Checked = -1.0f;                      // when its file was looked at
		};
		std::unordered_map<std::string, Plant> m_Plants;
		std::unordered_map<std::string, std::shared_ptr<Growing>> m_Growing;
	};

}
