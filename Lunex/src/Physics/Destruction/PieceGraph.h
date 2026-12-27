#pragma once

/**
 * @file PieceGraph.h
 * @brief What holds the pieces of a broken object together: links with an area that a hit cuts, that wear out, and
 * that give way under the weight they carry. No physics world and no engine state.
 */

#include "Geometry/Operations/MeshFracture.h"

#include <glm/glm.hpp>

#include <vector>

namespace Lunex {

	class PieceGraph {
	public:
		struct Link {
			int A = 0, B = 0;
			float Area = 0.0f;
			glm::vec3 Center{ 0.0f };
			float Health = 1.0f;      // 0: cut
		};

		PieceGraph() = default;
		explicit PieceGraph(const Geo::FractureResult& fracture);

		int PieceCount() const { return static_cast<int>(m_Centers.size()); }
		const std::vector<Link>& Links() const { return m_Links; }
		float AverageArea() const { return m_AverageArea; }

		struct Outcome {
			float Used = 0.0f;        // of the impulse, by what it cut
			int Cut = 0;              // links
		};
		// A hit of `impulse` (N s) at `point`, that first meets the piece `start`: it cuts the links around it, near ones
		// first, and each one takes strength x area from it. What does not reach to cut one wears it out (if asked)
		Outcome Hit(int start, const glm::vec3& point, float impulse, float strength, bool wearsOut);
		// Cuts every link where `impulse` per square metre, less with the distance, is more than it bears
		Outcome Blast(const glm::vec3& center, float radius, float impulse, float strength, bool wearsOut);
		void CutAll();
		int Cut(const std::vector<uint8_t>& links);   // those with their bit set; how many were not cut yet

		// The number of the group of each piece: those that are still joined
		int Groups(std::vector<int>& group) const;

		// The weight of what stands (the groups with an anchored piece) goes down to the anchors through the links. Cuts
		// those that carry more than `carries` (Pa); one round: what was above them weighs on others in the next
		int CutOverloaded(const std::vector<uint8_t>& anchored, float weightPerVolume, float carries);
		// The most that any link carries now (Pa)
		float MostCarried(const std::vector<uint8_t>& anchored, float weightPerVolume);

	private:
		std::vector<Link> m_Links;
		std::vector<std::vector<int>> m_LinksOf;
		std::vector<glm::vec3> m_Centers;
		std::vector<float> m_Volumes;
		float m_AverageArea = 0.0f;

		int Other(int link, int piece) const { return m_Links[link].A == piece ? m_Links[link].B : m_Links[link].A; }
		// Cuts nothing without `carries`; the most a link carries goes to `most`
		int Weigh(const std::vector<uint8_t>& anchored, float weightPerVolume, float carries, float& most);
		bool Strike(Link& link, float load, float cost, bool wearsOut);
	};

}
