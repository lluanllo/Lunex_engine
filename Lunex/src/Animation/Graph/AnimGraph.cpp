#include "stpch.h"
#include "AnimGraph.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace Lunex::Anim {

	int AnimGraph::FindParameter(const std::string& name) const {
		for (size_t i = 0; i < Parameters.size(); i++) if (Parameters[i].Name == name) return int(i);
		return -1;
	}

	// ------------------------------------------------------------------ blend spaces

	void BlendSpaceWeights(const Motion& m, glm::vec2 p, std::vector<float>& w) {
		const size_t n = m.Samples.size();
		w.assign(n, 0.0f);
		if (n == 0) return;
		if (n == 1) { w[0] = 1.0f; return; }
		if (m.Type == MotionType::BlendSpace1D) {
			// The two samples around x (clamped at the ends)
			std::vector<size_t> order(n);
			for (size_t i = 0; i < n; i++) order[i] = i;
			std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return m.Samples[a].Position.x < m.Samples[b].Position.x; });
			const float x = p.x;
			if (x <= m.Samples[order.front()].Position.x) { w[order.front()] = 1.0f; return; }
			if (x >= m.Samples[order.back()].Position.x) { w[order.back()] = 1.0f; return; }
			for (size_t k = 0; k + 1 < n; k++) {
				const float a = m.Samples[order[k]].Position.x, b = m.Samples[order[k + 1]].Position.x;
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
			const glm::vec2 pi = m.Samples[i].Position;
			float wi = 1.0f;
			for (size_t j = 0; j < n; j++) {
				if (j == i) continue;
				const glm::vec2 d = m.Samples[j].Position - pi;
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
				if (glm::length(p - m.Samples[i].Position) < glm::length(p - m.Samples[best].Position)) best = i;
			w[best] = 1.0f;
		}
	}

	float ApplyBlendCurve(const Transition& t, float x) {
		x = std::clamp(x, 0.0f, 1.0f);
		switch (t.Curve) {
			case BlendCurve::Linear: return x;
			case BlendCurve::SmoothStep: return x * x * (3.0f - 2.0f * x);
			case BlendCurve::EaseIn: return x * x;
			case BlendCurve::EaseOut: return 1.0f - (1.0f - x) * (1.0f - x);
			case BlendCurve::EaseInOut: return x < 0.5f ? 4.0f * x * x * x : 1.0f - std::pow(-2.0f * x + 2.0f, 3.0f) * 0.5f;
			case BlendCurve::Custom: return t.CustomCurve.Keys.empty() ? x : std::clamp(t.CustomCurve.Evaluate(x), 0.0f, 1.0f);
		}
		return x;
	}

	// ------------------------------------------------------------------ binding

	namespace {
		bool MentionsName(const std::string& source, const std::string& name) {
			if (name.empty()) return false;
			for (size_t at = source.find(name); at != std::string::npos; at = source.find(name, at + 1)) {
				auto ident = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
				const bool before = at == 0 || !ident(source[at - 1]);
				const bool after = at + name.size() >= source.size() || !ident(source[at + name.size()]);
				if (before && after) return true;
			}
			return false;
		}
		bool Blank(const std::string& s) {
			return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isspace(c); });
		}
	}

	void AnimGraphInstance::Bind(std::shared_ptr<const AnimGraph> graph) {
		m_Graph = std::move(graph);
		m_ClipNames.clear(); m_Errors.clear(); m_Motions.clear(); m_Transitions.clear();
		m_StateSpeed.clear(); m_LayerWeight.clear(); m_Masks.clear(); m_MaskSkeleton = nullptr;
		if (!m_Graph) { m_Layers.clear(); m_Values.clear(); return; }
		const AnimGraph& g = *m_Graph;

		// Keep values the game already set for parameters that still exist
		std::vector<float> values(g.Parameters.size());
		for (size_t i = 0; i < g.Parameters.size(); i++) values[i] = g.Parameters[i].Type == ParamType::Trigger ? 0.0f : g.Parameters[i].Default;
		m_Values = std::move(values);

		auto slot = [this](const std::string& name) {
			for (size_t i = 0; i < m_ClipNames.size(); i++) if (m_ClipNames[i] == name) return int(i);
			m_ClipNames.push_back(name);
			return int(m_ClipNames.size()) - 1;
		};
		std::vector<std::string> vars;
		for (const auto& p : g.Parameters) vars.push_back(p.Name);
		vars.push_back("state_time"); vars.push_back("normalized_time"); vars.push_back("remaining");
		m_ExprValues.assign(vars.size(), 0.0);

		for (size_t l = 0; l < g.Layers.size(); l++) {
			const GraphLayer& layer = g.Layers[l];
			auto& motions = m_Motions.emplace_back();
			auto& speeds = m_StateSpeed.emplace_back();
			for (const GraphState& s : layer.States) {
				CompiledMotion cm;
				if (s.M.Type == MotionType::Clip) cm.Slots.push_back(s.M.Clip.empty() ? -1 : slot(s.M.Clip));
				else if (s.M.Type != MotionType::BindPose) {
					for (const auto& sample : s.M.Samples) cm.Slots.push_back(sample.Clip.empty() ? -1 : slot(sample.Clip));
					cm.X = g.FindParameter(s.M.ParamX);
					cm.Y = g.FindParameter(s.M.ParamY);
					if (cm.X < 0) m_Errors.push_back(layer.Name + "/" + s.Name + ": no parameter '" + s.M.ParamX + "' for the blend space");
				}
				motions.push_back(std::move(cm));
				speeds.push_back(s.SpeedParam.empty() ? -1 : g.FindParameter(s.SpeedParam));
			}
			m_LayerWeight.push_back(layer.WeightParam.empty() ? -1 : g.FindParameter(layer.WeightParam));
			auto& compiled = m_Transitions.emplace_back();
			for (size_t t = 0; t < layer.Transitions.size(); t++) {
				const Transition& tr = layer.Transitions[t];
				CompiledTransition ct;
				if (tr.To < 0 || tr.To >= int(layer.States.size()) || tr.From >= int(layer.States.size()))
					m_Errors.push_back(layer.Name + ": transition " + std::to_string(t) + " points to no state");
				ct.Always = Blank(tr.Condition);
				if (!ct.Always && !ct.Condition.Compile(tr.Condition, vars))
					m_Errors.push_back(layer.Name + ": '" + tr.Condition + "': " + ct.Condition.Error());
				for (size_t p = 0; p < g.Parameters.size(); p++)
					if (g.Parameters[p].Type == ParamType::Trigger && MentionsName(tr.Condition, g.Parameters[p].Name)) ct.Triggers.push_back(int(p));
				compiled.push_back(std::move(ct));
			}
		}
		Reset();
	}

	void AnimGraphInstance::Reset() {
		m_Layers.assign(m_Graph ? m_Graph->Layers.size() : 0, {});
		for (size_t l = 0; l < m_Layers.size(); l++) {
			const auto& layer = m_Graph->Layers[l];
			m_Layers[l].Current = layer.States.empty() ? -1 : std::clamp(layer.Entry, 0, int(layer.States.size()) - 1);
		}
		m_Events.clear();
	}

	bool AnimGraphInstance::SetFloat(const std::string& name, float value) {
		if (!m_Graph) return false;
		const int i = m_Graph->FindParameter(name);
		if (i < 0) return false;
		if (m_Graph->Parameters[i].Type == ParamType::Int) value = std::round(value);
		if (m_Graph->Parameters[i].Type == ParamType::Bool || m_Graph->Parameters[i].Type == ParamType::Trigger) value = value != 0.0f ? 1.0f : 0.0f;
		m_Values[i] = value;
		return true;
	}

	float AnimGraphInstance::Get(const std::string& name) const {
		const int i = m_Graph ? m_Graph->FindParameter(name) : -1;
		return i >= 0 ? m_Values[i] : 0.0f;
	}

	const std::string& AnimGraphInstance::CurrentStateName(int layer) const {
		static const std::string none;
		if (!m_Graph || layer < 0 || layer >= int(m_Layers.size())) return none;
		const int s = m_Layers[layer].Current;
		return s >= 0 ? m_Graph->Layers[layer].States[s].Name : none;
	}

	// ------------------------------------------------------------------ running

	float AnimGraphInstance::MotionDuration(int l, int s, const MotionSource& source) const {
		const GraphState& st = m_Graph->Layers[l].States[s];
		const CompiledMotion& cm = m_Motions[l][s];
		if (st.M.Type == MotionType::BindPose) return 1.0f;
		if (st.M.Type == MotionType::Clip) return cm.Slots[0] >= 0 ? source.Duration(cm.Slots[0]) : 0.0f;
		// Blend spaces play their samples in step: the length is the weighted one
		std::vector<float> w;
		const glm::vec2 p(cm.X >= 0 ? m_Values[cm.X] : 0.0f, cm.Y >= 0 ? m_Values[cm.Y] : 0.0f);
		BlendSpaceWeights(st.M, p, w);
		float d = 0.0f;
		for (size_t i = 0; i < w.size(); i++)
			if (w[i] > 0.0f && cm.Slots[i] >= 0) d += w[i] * source.Duration(cm.Slots[i]) / std::max(std::abs(st.M.Samples[i].Speed), 1e-3f);
		return d;
	}

	bool AnimGraphInstance::TransitionReady(int l, const Transition& t, int index, float) const {
		const LayerRuntime& rt = m_Layers[l];
		const GraphState& st = m_Graph->Layers[l].States[rt.Current];
		if (t.HasExitTime) {
			const bool loop = st.M.Loop && st.M.Type != MotionType::BindPose;
			const bool reached = (!loop || t.ExitTime >= 1.0f) ? rt.Phase >= t.ExitTime : rt.Phase - std::floor(rt.Phase) >= t.ExitTime;
			if (!reached) return false;
		}
		const CompiledTransition& ct = m_Transitions[l][index];
		if (ct.Always) return true;
		if (!ct.Condition.IsValid()) return false;
		return ct.Condition.Evaluate(m_ExprValues.data(), m_ExprValues.size()) != 0.0;
	}

	void AnimGraphInstance::Start(int l, int index) {
		LayerRuntime& rt = m_Layers[l];
		const Transition& t = m_Graph->Layers[l].Transitions[index];
		for (int p : m_Transitions[l][index].Triggers) m_Values[p] = 0.0f;   // used up
		if (t.Duration > 0.0f) {
			if (rt.Transition >= 0 && !rt.Last.empty()) { rt.Previous = -2; rt.Frozen = rt.Last; }   // cut short: fade from what showed
			else { rt.Previous = rt.Current; rt.PreviousPhase = rt.Phase; }
			rt.Transition = index;
			rt.Elapsed = 0.0f;
		}
		else { rt.Previous = -1; rt.Transition = -1; rt.Frozen.clear(); }
		rt.Current = t.To;
		rt.Phase = 0.0f;
		rt.Seconds = 0.0f;
	}

	void AnimGraphInstance::Update(float dt, const MotionSource& source) {
		m_Events.clear();
		if (!m_Graph) return;
		const AnimGraph& g = *m_Graph;
		for (int l = 0; l < int(m_Layers.size()); l++) {
			LayerRuntime& rt = m_Layers[l];
			const GraphLayer& layer = g.Layers[l];
			if (rt.Current < 0) continue;

			auto advance = [&](int state, float& phase) {
				const GraphState& st = layer.States[state];
				const float duration = MotionDuration(l, state, source);
				float speed = st.Speed * (m_StateSpeed[l][state] >= 0 ? m_Values[m_StateSpeed[l][state]] : 1.0f);
				const float before = phase;
				if (duration > 0.0f) phase += dt * speed / duration;
				const bool loop = st.M.Loop && st.M.Type != MotionType::BindPose;
				if (!loop) phase = std::clamp(phase, 0.0f, 1.0f);
				return std::pair<float, float>(before, phase);
			};

			// Times, then the notifies the current state passed
			const auto [before, after] = advance(rt.Current, rt.Phase);
			rt.Seconds += dt;
			for (const Notify& n : layer.States[rt.Current].Notifies) {
				const float k = std::floor(after - n.Time);
				if (after > before && k >= 0.0f && before < k + n.Time) m_Events.push_back(n.Name);
			}
			if (rt.Transition >= 0) {
				if (rt.Previous >= 0) advance(rt.Previous, rt.PreviousPhase);
				rt.Elapsed += dt;
				if (rt.Elapsed >= layer.Transitions[rt.Transition].Duration) { rt.Transition = -1; rt.Previous = -1; rt.Frozen.clear(); }
			}

			// Values the conditions see
			for (size_t i = 0; i < m_Values.size(); i++) m_ExprValues[i] = m_Values[i];
			const float duration = MotionDuration(l, rt.Current, source);
			const GraphState& st = layer.States[rt.Current];
			const float speed = std::max(std::abs(st.Speed * (m_StateSpeed[l][rt.Current] >= 0 ? m_Values[m_StateSpeed[l][rt.Current]] : 1.0f)), 1e-6f);
			const bool loop = st.M.Loop && st.M.Type != MotionType::BindPose;
			const float left = loop ? 1.0f - (rt.Phase - std::floor(rt.Phase)) : std::max(0.0f, 1.0f - rt.Phase);
			m_ExprValues[m_Values.size()] = rt.Seconds;
			m_ExprValues[m_Values.size() + 1] = rt.Phase;
			m_ExprValues[m_Values.size() + 2] = left * duration / speed;

			if (rt.Transition >= 0 && !layer.Transitions[rt.Transition].CanInterrupt) continue;
			// Any-state transitions first, then the current state's, in order
			int chosen = -1;
			for (int pass = 0; pass < 2 && chosen < 0; pass++) {
				for (int t = 0; t < int(layer.Transitions.size()); t++) {
					const Transition& tr = layer.Transitions[t];
					if (tr.To < 0 || tr.To >= int(layer.States.size())) continue;
					if (pass == 0 ? tr.From != -1 : tr.From != rt.Current) continue;
					if (pass == 0 && tr.To == rt.Current && !tr.ToSelf) continue;
					if (rt.Transition == t) continue;   // already running it
					if (TransitionReady(l, tr, t, before)) { chosen = t; break; }
				}
			}
			if (chosen >= 0) Start(l, chosen);
		}
	}

	void AnimGraphInstance::SampleState(int l, int s, float phase, const MotionSource& source, std::vector<NodeTRS>& out) {
		const GraphState& st = m_Graph->Layers[l].States[s];
		const CompiledMotion& cm = m_Motions[l][s];
		const bool loop = st.M.Loop;
		if (st.M.Type == MotionType::BindPose || (st.M.Type == MotionType::Clip && cm.Slots[0] < 0)) { out = m_Bind; return; }
		if (st.M.Type == MotionType::Clip) {
			const float d = source.Duration(cm.Slots[0]);
			source.Sample(cm.Slots[0], (loop ? phase : std::min(phase, 1.0f)) * d, loop, out);
			return;
		}
		const glm::vec2 p(cm.X >= 0 ? m_Values[cm.X] : 0.0f, cm.Y >= 0 ? m_Values[cm.Y] : 0.0f);
		BlendSpaceWeights(st.M, p, m_Weights);
		float total = 0.0f;
		for (size_t i = 0; i < m_Weights.size(); i++) {
			if (m_Weights[i] <= 1e-6f || cm.Slots[i] < 0) continue;
			const float d = source.Duration(cm.Slots[i]);
			source.Sample(cm.Slots[i], (loop ? phase : std::min(phase, 1.0f)) * d, loop, total == 0.0f ? out : m_Scratch2);
			total += m_Weights[i];
			if (total != m_Weights[i]) AnimationSampler::BlendPoses(out, m_Scratch2, m_Weights[i] / total, out);
		}
		if (total == 0.0f) out = m_Bind;
	}

	void AnimGraphInstance::Evaluate(const Skeleton& skeleton, const MotionSource& source, std::vector<NodeTRS>& out) {
		source.BindPose(m_Bind);
		out = m_Bind;
		if (!m_Graph) return;
		const AnimGraph& g = *m_Graph;

		// Bone masks: the named node and everything under it
		if (m_MaskSkeleton != &skeleton || m_Masks.size() != g.Layers.size()) {
			m_Masks.assign(g.Layers.size(), {});
			for (size_t l = 0; l < g.Layers.size(); l++) {
				if (g.Layers[l].MaskBone.empty()) continue;
				auto& mask = m_Masks[l];
				mask.assign(skeleton.Nodes.size(), false);
				auto it = skeleton.NodeIndexByName.find(g.Layers[l].MaskBone);
				if (it == skeleton.NodeIndexByName.end()) continue;
				for (size_t n = 0; n < skeleton.Nodes.size(); n++) {
					const int parent = skeleton.Nodes[n].Parent;
					mask[n] = int(n) == it->second || (parent >= 0 && mask[parent]);
				}
			}
			m_MaskSkeleton = &skeleton;
		}

		for (int l = 0; l < int(m_Layers.size()); l++) {
			LayerRuntime& rt = m_Layers[l];
			const GraphLayer& layer = g.Layers[l];
			if (rt.Current < 0) continue;
			SampleState(l, rt.Current, rt.Phase, source, m_LayerPose);
			if (rt.Transition >= 0) {
				const float w = ApplyBlendCurve(layer.Transitions[rt.Transition], rt.Elapsed / std::max(layer.Transitions[rt.Transition].Duration, 1e-6f));
				if (rt.Previous >= 0) SampleState(l, rt.Previous, rt.PreviousPhase, source, m_Scratch);
				else m_Scratch = rt.Frozen;
				if (m_Scratch.size() == m_LayerPose.size()) AnimationSampler::BlendPoses(m_Scratch, m_LayerPose, w, m_LayerPose);
			}
			rt.Last = m_LayerPose;

			const float weight = std::clamp(layer.Weight * (m_LayerWeight[l] >= 0 ? m_Values[m_LayerWeight[l]] : 1.0f), 0.0f, 1.0f);
			if (weight <= 0.0f || m_LayerPose.size() != out.size()) continue;
			const std::vector<bool>* mask = layer.MaskBone.empty() ? nullptr : &m_Masks[l];
			for (size_t n = 0; n < out.size(); n++) {
				if (mask && !(*mask)[n]) continue;
				const NodeTRS& p = m_LayerPose[n];
				NodeTRS& o = out[n];
				if (layer.Additive && l > 0) {
					// Its difference from the bind pose, on top of what's below
					const NodeTRS& b = m_Bind[n];
					o.Translation += (p.Translation - b.Translation) * weight;
					o.Rotation = glm::normalize(o.Rotation * glm::slerp(glm::quat(1, 0, 0, 0), glm::inverse(b.Rotation) * p.Rotation, weight));
					o.Scale *= glm::mix(glm::vec3(1.0f), p.Scale / glm::max(b.Scale, glm::vec3(1e-6f)), weight);
				}
				else {
					o.Translation = glm::mix(o.Translation, p.Translation, weight);
					o.Rotation = glm::slerp(o.Rotation, p.Rotation, weight);
					o.Scale = glm::mix(o.Scale, p.Scale, weight);
				}
			}
		}
	}
}
