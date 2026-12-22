#include "stpch.h"
#include "AnimGraph.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Anim {

	const char* ParamTypeName(ParamType type) {
		switch (type) {
			case ParamType::Float: return "Float";
			case ParamType::Int: return "Int";
			case ParamType::Bool: return "Bool";
			case ParamType::Trigger: return "Trigger";
			case ParamType::Vector: return "Vector";
		}
		return "Float";
	}

	int AnimGraph::FindParameter(const std::string& name) const {
		for (size_t i = 0; i < Parameters.size(); i++) if (Parameters[i].Name == name) return int(i);
		return -1;
	}

	// ------------------------------------------------------------------ blend spaces

	void BlendSpaceWeights(const Motion& m, glm::vec2 p, std::vector<float>& w) {
		BlendSpaceWeights(m.Samples, m.Type == MotionType::BlendSpace2D, p, w);
	}

	void BlendSpaceWeights(const std::vector<MotionSample>& samples, bool twoD, glm::vec2 p, std::vector<float>& w) {
		const size_t n = samples.size();
		w.assign(n, 0.0f);
		if (n == 0) return;
		if (n == 1) { w[0] = 1.0f; return; }
		if (!twoD) {
			// The two samples around x (clamped at the ends)
			std::vector<size_t> order(n);
			for (size_t i = 0; i < n; i++) order[i] = i;
			std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return samples[a].Position.x < samples[b].Position.x; });
			const float x = p.x;
			if (x <= samples[order.front()].Position.x) { w[order.front()] = 1.0f; return; }
			if (x >= samples[order.back()].Position.x) { w[order.back()] = 1.0f; return; }
			for (size_t k = 0; k + 1 < n; k++) {
				const float a = samples[order[k]].Position.x, b = samples[order[k + 1]].Position.x;
				if (x >= a && x <= b) {
					const float t = b > a ? (x - a) / (b - a) : 0.0f;
					w[order[k]] = 1.0f - t;
					w[order[k + 1]] = t;
					return;
				}
			}
			return;
		}
		// 2D: gradient band interpolation (freeform cartesian): exact at the samples, smooth between
		float total = 0.0f;
		for (size_t i = 0; i < n; i++) {
			const glm::vec2 pi = samples[i].Position;
			float wi = 1.0f;
			for (size_t j = 0; j < n; j++) {
				if (j == i) continue;
				const glm::vec2 d = samples[j].Position - pi;
				const float len2 = glm::dot(d, d);
				if (len2 <= 1e-12f) continue;
				wi = std::min(wi, 1.0f - glm::dot(p - pi, d) / len2);
			}
			w[i] = std::max(wi, 0.0f);
			total += w[i];
		}
		if (total > 0.0f) for (float& x : w) x /= total;
		else {
			// Outside every band: the nearest sample
			size_t best = 0;
			for (size_t i = 1; i < n; i++)
				if (glm::length(p - samples[i].Position) < glm::length(p - samples[best].Position)) best = i;
			w[best] = 1.0f;
		}
	}

	float ApplyBlendCurve(const Transition& t, float x) {
		return ApplyBlendCurve(t.Curve, &t.CustomCurve, x);
	}

	float ApplyBlendCurve(BlendCurve curve, const FCurve* custom, float x) {
		x = std::clamp(x, 0.0f, 1.0f);
		switch (curve) {
			case BlendCurve::Linear: return x;
			case BlendCurve::SmoothStep: return x * x * (3.0f - 2.0f * x);
			case BlendCurve::EaseIn: return x * x;
			case BlendCurve::EaseOut: return 1.0f - (1.0f - x) * (1.0f - x);
			case BlendCurve::EaseInOut: return x < 0.5f ? 4.0f * x * x * x : 1.0f - std::pow(-2.0f * x + 2.0f, 3.0f) * 0.5f;
			case BlendCurve::Custom: return (!custom || custom->Keys.empty()) ? x : std::clamp(custom->Evaluate(x), 0.0f, 1.0f);
		}
		return x;
	}
}
