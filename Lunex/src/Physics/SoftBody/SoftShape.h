#pragma once

/**
 * @file SoftShape.h
 * @brief A model ready to be a soft body: the lattice that moves in its place, where each of its vertices is inside
 * it, and a simple skin for rays and characters. Objects with the same model, scale and detail share one; it is made
 * on a worker.
 */

#include "Core/Core.h"
#include "Physics/SoftBody/SoftLattice.h"
#include "Resources/Mesh/Mesh.h"

#include <memory>
#include <vector>

namespace Lunex {

	class Model;
	class SoftBody;
	class JobCounter;

	class SoftShape {
	public:
		struct Key {
			Ref<Model> Source;
			glm::vec3 Scale{ 1.0f };
			int Detail = 7;
			bool operator==(const Key& o) const { return Source == o.Source && Scale == o.Scale && Detail == o.Detail; }
		};

		explicit SoftShape(Key key);   // starts making it. Main thread
		const Key& GetKey() const { return m_Key; }
		bool Ready() const;

		// ---- Only when ready. In the entity's space with its scale: metres ----
		std::shared_ptr<const SoftLattice> Lattice() const;   // empty: a mesh it cannot be made of
		double Milliseconds() const;
		size_t VertexCount() const;
		// The simple skin: its points and its triangles
		const std::vector<SoftBinding>& Hull() const;
		const std::vector<uint32_t>& HullTriangles() const;

		// A model of its own for one that is going to move. Main thread
		Ref<Model> MakeModel() const;
		// Its vertices for the places its points have (`positions`, in the world), in the space of `world`: a list for
		// each mesh of MakeModel. Any thread
		void Deform(const std::vector<glm::vec3>& positions, const glm::mat4& world, std::vector<std::vector<Vertex>>& out) const;

	private:
		struct Making;
		Key m_Key;
		std::shared_ptr<Making> m_Making;
	};

}
