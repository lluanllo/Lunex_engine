#pragma once

/**
 * @file ModelDetail.h
 * @brief A model as the renderer draws it from a distance: each mesh with the triangles it has there.
 * The levels are made on a worker, as the renderer makes its own.
 */

#include "Core/Core.h"
#include "Renderer/Lod/MeshLods.h"

#include <atomic>
#include <vector>

namespace Lunex {

	class Model;

	class ModelDetail {
	public:
		// Starts making the levels of the model
		void Start(const Ref<Model>& model);
		void Clear() { *this = {}; }
		bool HasModel() const { return m_Model != nullptr; }
		bool IsReady() const { return m_Work && m_Work->Done; }

		// The model as seen from `distance` meters (to its surface) on a screen of 1080 lines. `scale`: of the import
		Ref<Model> At(float distance, float scale);
		size_t GetTriangles() const { return m_Triangles; }          // of the last one
		size_t GetFullTriangles() const { return m_FullTriangles; }
		// Farther than this nothing changes (0: the model has no levels)
		float LastChange(float scale) const;

	private:
		struct Work {
			std::vector<LodSource> Sources;
			std::vector<MeshLods> Levels;
			std::atomic<bool> Done{ false };
		};

		Ref<Model> m_Model;
		Ref<Work> m_Work;
		std::vector<int> m_Choice;   // the level of each mesh in m_Shown (-1: all its triangles)
		Ref<Model> m_Shown;
		size_t m_Triangles = 0, m_FullTriangles = 0;
	};

}
