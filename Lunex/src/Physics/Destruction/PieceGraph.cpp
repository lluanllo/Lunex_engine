#include "stpch.h"
#include "PieceGraph.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <queue>

namespace Lunex {

	namespace {
		// Less than this part of what a link bears leaves no mark on it
		constexpr float kNoWear = 0.15f;
		using Entry = std::pair<float, int>;
		using Nearest = std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>>;
	}

	PieceGraph::PieceGraph(const Geo::FractureResult& fracture) {
		m_LinksOf.resize(fracture.Pieces.size());
		for (const auto& piece : fracture.Pieces) { m_Centers.push_back(piece.Center); m_Volumes.push_back(piece.Volume); }
		for (const auto& link : fracture.Links) {
			m_LinksOf[link.A].push_back(static_cast<int>(m_Links.size()));
			m_LinksOf[link.B].push_back(static_cast<int>(m_Links.size()));
			m_Links.push_back({ link.A, link.B, link.Area, link.Center, 1.0f });
			m_AverageArea += link.Area;
		}
		if (!m_Links.empty()) m_AverageArea /= static_cast<float>(m_Links.size());
	}

	// True when it is cut
	bool PieceGraph::Strike(Link& link, float load, float cost, bool wearsOut) {
		if (load >= cost * link.Health) { link.Health = 0.0f; return true; }
		if (wearsOut && load > cost * kNoWear) link.Health -= load / cost;
		return false;
	}

	PieceGraph::Outcome PieceGraph::Hit(int start, const glm::vec3& point, float impulse, float strength, bool wearsOut) {
		Outcome outcome;
		if (start < 0 || start >= PieceCount()) return outcome;
		Nearest pieces;
		std::vector<uint8_t> seen(m_Centers.size(), 0);
		pieces.emplace(0.0f, start);
		seen[start] = 1;
		std::vector<Entry> close;
		while (!pieces.empty()) {
			const int piece = pieces.top().second;
			pieces.pop();
			close.clear();
			for (int l : m_LinksOf[piece]) if (m_Links[l].Health > 0.0f) close.emplace_back(glm::distance(m_Links[l].Center, point), l);
			std::sort(close.begin(), close.end());
			for (const auto& [distance, l] : close) {
				Link& link = m_Links[l];
				const float cost = strength * link.Area, needed = cost * link.Health;
				if (!Strike(link, impulse - outcome.Used, cost, wearsOut)) { outcome.Used = impulse; return outcome; }
				outcome.Used += needed;
				outcome.Cut++;
				const int other = Other(l, piece);
				if (!seen[other]) { seen[other] = 1; pieces.emplace(glm::distance(m_Centers[other], point), other); }
			}
		}
		return outcome;
	}

	PieceGraph::Outcome PieceGraph::Blast(const glm::vec3& center, float radius, float impulse, float strength, bool wearsOut) {
		Outcome outcome;
		for (Link& link : m_Links) {
			if (link.Health <= 0.0f) continue;
			const float distance = glm::distance(link.Center, center);
			if (distance >= radius) continue;
			const float fall = 1.0f - distance / radius;
			if (Strike(link, impulse * fall * link.Area, strength * link.Area, wearsOut)) outcome.Cut++;
		}
		return outcome;
	}

	int PieceGraph::Cut(const std::vector<uint8_t>& links) {
		int cut = 0;
		for (size_t i = 0; i < m_Links.size() && i / 8 < links.size(); i++) {
			if (!((links[i / 8] >> (i % 8)) & 1u) || m_Links[i].Health <= 0.0f) continue;
			m_Links[i].Health = 0.0f;
			cut++;
		}
		return cut;
	}

	void PieceGraph::CutAll() { for (Link& link : m_Links) link.Health = 0.0f; }

	int PieceGraph::Groups(std::vector<int>& group) const {
		group.assign(m_Centers.size(), -1);
		int count = 0;
		std::vector<int> stack;
		for (int first = 0; first < PieceCount(); first++) {
			if (group[first] >= 0) continue;
			group[first] = count;
			stack.push_back(first);
			while (!stack.empty()) {
				const int piece = stack.back();
				stack.pop_back();
				for (int l : m_LinksOf[piece]) {
					if (m_Links[l].Health <= 0.0f) continue;
					const int other = Other(l, piece);
					if (group[other] < 0) { group[other] = count; stack.push_back(other); }
				}
			}
			count++;
		}
		return count;
	}

	int PieceGraph::CutOverloaded(const std::vector<uint8_t>& anchored, float weightPerVolume, float carries) {
		float most = 0.0f;
		return carries > 0.0f ? Weigh(anchored, weightPerVolume, carries, most) : 0;
	}

	float PieceGraph::MostCarried(const std::vector<uint8_t>& anchored, float weightPerVolume) {
		float most = 0.0f;
		Weigh(anchored, weightPerVolume, 0.0f, most);
		return most;
	}

	int PieceGraph::Weigh(const std::vector<uint8_t>& anchored, float weightPerVolume, float carries, float& most) {
		// How far each piece is from what holds it, along the links
		constexpr float kFar = std::numeric_limits<float>::max();
		std::vector<float> distance(m_Centers.size(), kFar);
		std::vector<int> order;
		Nearest next;
		for (int i = 0; i < PieceCount(); i++) if (anchored[i]) { distance[i] = 0.0f; next.emplace(0.0f, i); }
		while (!next.empty()) {
			const auto [d, piece] = next.top();
			next.pop();
			if (d > distance[piece]) continue;
			order.push_back(piece);
			for (int l : m_LinksOf[piece]) {
				if (m_Links[l].Health <= 0.0f) continue;
				const int other = Other(l, piece);
				const float through = d + glm::distance(m_Centers[piece], m_Centers[other]);
				if (through < distance[other]) { distance[other] = through; next.emplace(through, other); }
			}
		}
		// The farthest first: each one gives its weight and what it carries to the links that go nearer
		std::vector<float> weight(m_Centers.size());
		for (size_t i = 0; i < weight.size(); i++) weight[i] = m_Volumes[i] * weightPerVolume;
		std::vector<int> cut;
		for (size_t i = order.size(); i-- > 0;) {
			const int piece = order[i];
			if (anchored[piece]) continue;
			float area = 0.0f;
			for (int l : m_LinksOf[piece]) if (m_Links[l].Health > 0.0f && distance[Other(l, piece)] < distance[piece]) area += m_Links[l].Area;
			if (area <= 0.0f) continue;
			const float stress = weight[piece] / area;
			most = std::max(most, stress);
			for (int l : m_LinksOf[piece]) {
				const int other = Other(l, piece);
				if (m_Links[l].Health <= 0.0f || distance[other] >= distance[piece]) continue;
				if (carries > 0.0f && stress > carries * m_Links[l].Health) cut.push_back(l);
				weight[other] += weight[piece] * m_Links[l].Area / area;
			}
		}
		for (int l : cut) m_Links[l].Health = 0.0f;
		return static_cast<int>(cut.size());
	}

}
