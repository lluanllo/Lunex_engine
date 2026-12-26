#pragma once

/**
 * @file FracturePattern.h
 * @brief A model broken into pieces, ready to use: the pieces and their links, the collision shape of each and the
 * mesh that draws them all, where every piece follows a matrix of its own (like the bones of a skinned mesh).
 *
 * Objects with the same model, scale and settings share one. It is made on a worker; its mesh on the main thread.
 */

#include "Core/Core.h"
#include "Geometry/Operations/MeshFracture.h"

#include <glm/glm.hpp>

#include <memory>
#include <vector>

class btConvexHullShape;

namespace Lunex {

	class Model;

	class FracturePattern {
	public:
		static constexpr int kMostPieces = 500;   // (Animation.h: MAX_BONES)

		struct Key {
			Ref<Model> Source;
			glm::vec3 Scale{ 1.0f };
			Geo::FractureSettings Settings;
			bool operator==(const Key& o) const;
		};

		explicit FracturePattern(Key key);   // starts making it. Main thread
		~FracturePattern();
		FracturePattern(const FracturePattern&) = delete;
		FracturePattern& operator=(const FracturePattern&) = delete;

		const Key& GetKey() const { return m_Key; }
		bool Ready() const;
		void Wait() const;

		// Only when ready. In the entity's space without its scale: metres. (The parts of the pieces are not kept)
		const Geo::FractureResult& Fracture() const;
		float Volume() const;
		double Milliseconds() const;
		const std::vector<std::shared_ptr<btConvexHullShape>>& Shapes() const;   // around the center of each piece
		// The lines of the cuts that show on the surface, in pairs: what the editor draws
		const std::vector<glm::vec3>& Cracks() const;
		// One submesh for each of the source, and the cut faces last. In the space of the source. Main thread
		const Ref<Model>& PiecesModel();
		bool HasModel() const { return m_Model != nullptr; }

	private:
		struct Making;
		Key m_Key;
		std::shared_ptr<Making> m_Making;
		Ref<Model> m_Model;
	};

}
