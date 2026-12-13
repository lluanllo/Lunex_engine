#include "stpch.h"
#include "LightTree.h"

#include <algorithm>
#include <functional>

namespace Lunex::PathTrace {

	void NormalizeLightPower(EmissiveLights& e) {
		double sum = 0.0;
		for (float p : e.Power) sum += p;
		double acc = 0.0;
		for (size_t i = 0; i < e.Lights.size(); i++) {
			acc += e.Power[i];
			e.Lights[i].Prob = static_cast<float>(e.Power[i] / sum);
			e.Lights[i].Cdf = i + 1 == e.Lights.size() ? 1.0f : static_cast<float>(acc / sum);
		}
	}

	LightTree BuildLightTree(EmissiveLights& e, uint32_t emissiveCount) {
		LightTree tree;
		std::vector<GPULightNode>& lightTree = tree.Nodes;
		const auto& boxes = e.Boxes;
		const auto& power_ = e.Power;
		std::vector<uint32_t> order(emissiveCount);
		for (uint32_t i = 0; i < emissiveCount; i++) order[i] = i;
		lightTree.reserve(emissiveCount * 2);
		std::function<void(int, uint32_t, uint32_t, uint32_t, uint32_t)> grow = [&](int node, uint32_t first, uint32_t last, uint32_t trail, uint32_t depth) {
			glm::vec3 lo(1e30f), hi(-1e30f), clo(1e30f), chi(-1e30f);
			float power = 0.0f;
			for (uint32_t i = first; i < last; i++) {
				const auto& [c, h] = boxes[order[i]];
				lo = glm::min(lo, c - h); hi = glm::max(hi, c + h); clo = glm::min(clo, c); chi = glm::max(chi, c);
				power += power_[order[i]];
			}
			lightTree[node].Sphere = glm::vec4((lo + hi) * 0.5f, 0.25f * glm::dot(hi - lo, hi - lo));
			lightTree[node].Power = power;
			if (last - first == 1) { lightTree[node].Child = ~static_cast<int>(order[first]); e.Lights[order[first]].Trail = trail; return; }
			const glm::vec3 size = chi - clo;
			const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
			const uint32_t mid = (first + last) / 2;
			std::nth_element(order.begin() + first, order.begin() + mid, order.begin() + last, [&](uint32_t a, uint32_t b) { return boxes[a].first[axis] < boxes[b].first[axis]; });
			const int child = static_cast<int>(lightTree.size());
			lightTree[node].Child = child;
			lightTree.resize(lightTree.size() + 2);
			grow(child, first, mid, trail, depth + 1);
			grow(child + 1, mid, last, trail | (1u << depth), depth + 1);
		};
		// The biggest boxes are opened first, until there are 16 of them: a list of small trees
		struct Range { uint32_t First, Last; };
		std::vector<Range> cut = { { 0, emissiveCount } };
		auto extent = [&](const Range& g, int& axis) {
			glm::vec3 clo(1e30f), chi(-1e30f);
			float power = 0.0f;
			for (uint32_t i = g.First; i < g.Last; i++) { clo = glm::min(clo, boxes[order[i]].first); chi = glm::max(chi, boxes[order[i]].first); power += power_[order[i]]; }
			const glm::vec3 size = chi - clo;
			axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
			return glm::dot(size, size) * power;
		};
		while (cut.size() < 16) {
			int best = -1, axis = 0;
			float most = -1.0f;
			for (size_t i = 0; i < cut.size(); i++) {
				int a = 0;
				if (cut[i].Last - cut[i].First < 2) continue;
				if (const float x = extent(cut[i], a); x > most) { most = x; best = static_cast<int>(i); axis = a; }
			}
			if (best < 0) break;
			const Range g = cut[best];
			const uint32_t mid = (g.First + g.Last) / 2;
			std::nth_element(order.begin() + g.First, order.begin() + mid, order.begin() + g.Last, [&](uint32_t a, uint32_t b) { return boxes[a].first[axis] < boxes[b].first[axis]; });
			cut[best] = { g.First, mid };
			cut.push_back({ mid, g.Last });
		}
		lightTree.resize(cut.size());
		tree.Cut = static_cast<uint32_t>(cut.size());
		for (uint32_t i = 0; i < tree.Cut; i++) grow(static_cast<int>(i), cut[i].First, cut[i].Last, i, 6);
		return tree;
	}

}
