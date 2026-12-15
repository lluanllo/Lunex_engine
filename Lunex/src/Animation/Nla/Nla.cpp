#include "stpch.h"
#include "Nla.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex::Anim {

	// ============================================================================
	// STRIPS
	// ============================================================================

	float NlaStrip::Length() const {
		const float clip = std::max(ClipEnd - ClipStart, 0.0f);
		return clip * std::max(Scale, 1e-4f) * std::max(Repeat, 1e-4f);
	}

	float NlaStrip::ClipTimeAt(float time) const {
		const float scale = std::max(Scale, 1e-4f);
		const float clip = std::max(ClipEnd - ClipStart, 0.0f);
		const float length = Length();
		float local = std::clamp(time - Start, 0.0f, length);
		if (Reversed) local = length - local;
		if (clip <= 0.0f) return ClipStart;
		const float cycle = clip * scale;
		// Like Blender: the end of the last repeat shows the clip's end, not its start again
		if (local >= length - 1e-6f) return ClipEnd;
		const float inCycle = std::fmod(local, cycle);
		return ClipStart + inCycle / scale;
	}

	float NlaStrip::InfluenceAt(float time) const {
		if (UseInfluence) return std::clamp(Influence, 0.0f, 1.0f);
		const float length = Length();
		const float local = time - Start;
		float w = 1.0f;
		if (BlendIn > 0.0f && local < BlendIn) w = std::min(w, std::max(local, 0.0f) / BlendIn);
		if (BlendOut > 0.0f && local > length - BlendOut) w = std::min(w, std::max(length - local, 0.0f) / BlendOut);
		return std::clamp(w, 0.0f, 1.0f);
	}

	// ============================================================================
	// TRACKS
	// ============================================================================

	void NlaTrack::SortStrips() {
		std::stable_sort(Strips.begin(), Strips.end(), [](const NlaStrip& a, const NlaStrip& b) { return a.Start < b.Start; });
	}

	int NlaTrack::ActiveStrip(float time, bool& held) const {
		held = false;
		int before = -1, after = -1;
		for (int i = 0; i < int(Strips.size()); i++) {
			const NlaStrip& s = Strips[i];
			if (s.Muted) continue;
			if (time >= s.Start && time <= s.End()) return i;
			if (s.End() < time) before = i;          // the last one that ended before
			else if (after < 0 && s.Start > time) after = i;   // the first one that starts after
		}
		// Between strips or past them: the previous one holds forward (Hold and Hold Forward)
		if (before >= 0 && Strips[before].Extend != NlaExtend::Nothing) { held = true; return before; }
		// Before the first strip: only Hold holds backwards
		if (before < 0 && after >= 0 && Strips[after].Extend == NlaExtend::Hold) { held = true; return after; }
		return -1;
	}

	// ============================================================================
	// BLENDING
	// ============================================================================

	namespace {
		glm::quat Pow(const glm::quat& q, float t) { return glm::slerp(glm::quat(1, 0, 0, 0), q, t); }
		glm::vec3 SafeDiv(const glm::vec3& a, const glm::vec3& b) {
			return { std::abs(b.x) > 1e-8f ? a.x / b.x : 1.0f, std::abs(b.y) > 1e-8f ? a.y / b.y : 1.0f, std::abs(b.z) > 1e-8f ? a.z / b.z : 1.0f };
		}
		glm::vec3 PowV(const glm::vec3& v, float t) {
			auto p = [t](float x) { return x > 0.0f ? std::pow(x, t) : 1.0f + (x - 1.0f) * t; };
			return { p(v.x), p(v.y), p(v.z) };
		}
	}

	void BlendNla(NlaBlend mode, float influence, const std::vector<NodeTRS>& bind,
		const std::vector<NodeTRS>& layer, std::vector<NodeTRS>& pose)
	{
		if (influence <= 0.0f) return;
		const size_t n = std::min(pose.size(), layer.size());
		for (size_t i = 0; i < n; i++) {
			NodeTRS& o = pose[i];
			const NodeTRS& l = layer[i];
			const NodeTRS rest = i < bind.size() ? bind[i] : NodeTRS{};
			// The layer as a change from the rest pose (what Blender's channels hold)
			const glm::vec3 dT = l.Translation - rest.Translation;
			const glm::quat dR = glm::normalize(glm::inverse(rest.Rotation) * l.Rotation);
			const glm::vec3 dS = SafeDiv(l.Scale, rest.Scale);
			switch (mode) {
			case NlaBlend::Replace: {
				o.Translation = glm::mix(o.Translation, l.Translation, influence);
				glm::quat r = l.Rotation;
				if (glm::dot(o.Rotation, r) < 0.0f) r = -r;
				o.Rotation = glm::normalize(glm::slerp(o.Rotation, r, influence));
				o.Scale = glm::mix(o.Scale, l.Scale, influence);
				break;
			}
			case NlaBlend::Combine:
			case NlaBlend::Add:
				o.Translation += dT * influence;
				o.Rotation = glm::normalize(o.Rotation * Pow(dR, influence));
				o.Scale = mode == NlaBlend::Combine ? o.Scale * PowV(dS, influence) : o.Scale + (l.Scale - rest.Scale) * influence;
				break;
			case NlaBlend::Subtract:
				o.Translation -= dT * influence;
				o.Rotation = glm::normalize(o.Rotation * Pow(glm::inverse(dR), influence));
				o.Scale = o.Scale - (l.Scale - rest.Scale) * influence;
				break;
			case NlaBlend::Multiply:
				o.Translation = o.Translation * glm::mix(glm::vec3(1.0f), SafeDiv(l.Translation, rest.Translation), influence);
				o.Rotation = glm::normalize(o.Rotation * Pow(dR, influence));
				o.Scale = o.Scale * PowV(dS, influence);
				break;
			}
		}
	}

	void EvaluateNla(const std::vector<NlaTrack>& tracks, float time, const std::vector<NodeTRS>& bind,
		const NlaSampler& sample, std::vector<NodeTRS>& pose)
	{
		const bool solo = std::any_of(tracks.begin(), tracks.end(), [](const NlaTrack& t) { return t.Solo; });
		std::vector<NodeTRS> layer;
		for (const NlaTrack& track : tracks) {
			if (track.Muted || (solo && !track.Solo)) continue;
			bool held = false;
			const int index = track.ActiveStrip(time, held);
			if (index < 0) continue;
			const NlaStrip& strip = track.Strips[index];
			// Held strips keep their pose at the nearest end, at full blend-free influence
			const float at = std::clamp(time, strip.Start, strip.End());
			const float influence = held ? (strip.UseInfluence ? std::clamp(strip.Influence, 0.0f, 1.0f) : 1.0f) : strip.InfluenceAt(at);
			if (influence <= 0.0f) continue;
			layer = bind;
			sample(strip.Clip, strip.ClipTimeAt(at), layer);
			if (layer.size() != pose.size()) layer.resize(pose.size());
			BlendNla(strip.Blend, influence, bind, layer, pose);
		}
	}

	const char* NlaBlendName(NlaBlend blend) {
		switch (blend) {
		case NlaBlend::Replace: return "Replace";
		case NlaBlend::Combine: return "Combine";
		case NlaBlend::Add: return "Add";
		case NlaBlend::Subtract: return "Subtract";
		case NlaBlend::Multiply: return "Multiply";
		}
		return "Replace";
	}

	const char* NlaExtendName(NlaExtend extend) {
		switch (extend) {
		case NlaExtend::Nothing: return "Nothing";
		case NlaExtend::Hold: return "Hold";
		case NlaExtend::HoldForward: return "Hold Forward";
		}
		return "Hold Forward";
	}
}
