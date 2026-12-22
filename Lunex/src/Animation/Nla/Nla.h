#pragma once

/**
 * @file Nla.h
 * @brief Blender's Nonlinear Animation: tracks of strips, each strip a clip (an action or an
 * imported clip) placed in time, trimmed, scaled, repeated and blended over the tracks below.
 *
 * Times are in seconds of the Animator; the editor shows them as frames. A strip plays the
 * part [ClipStart, ClipEnd] of its clip, Repeat times, at 1/Scale speed, from Start. The tracks
 * are evaluated from the first (bottom) to the last (top), like Blender's: each active strip
 * is blended over the result below with its mode and influence. Then the Animator's own clip
 * (the "active action") can play on top.
 */

#include "Resources/Animation/Animation.h"

#include <functional>
#include <string>
#include <vector>

namespace Lunex::Anim {

	enum class NlaBlend : uint8_t { Replace, Combine, Add, Subtract, Multiply };
	// Outside the strip: nothing, hold its first/last pose on both sides, or after it only
	enum class NlaExtend : uint8_t { Nothing, Hold, HoldForward };

	struct NlaStrip {
		std::string Name;
		std::string Clip;            // as the Animator resolves it by name (model clip, .luaction, .luanim)
		float Start = 0.0f;          // seconds on the Animator's time
		float ClipStart = 0.0f;      // the part of the clip played (clip seconds)
		float ClipEnd = 1.0f;
		float Scale = 1.0f;          // > 1 plays slower
		float Repeat = 1.0f;
		float BlendIn = 0.0f, BlendOut = 0.0f;   // seconds of fade at each end
		NlaBlend Blend = NlaBlend::Replace;
		NlaExtend Extend = NlaExtend::HoldForward;
		bool UseInfluence = false;   // a fixed influence instead of the blend in/out ramps
		float Influence = 1.0f;
		bool Reversed = false;
		bool Muted = false;
		bool Selected = false;       // editor only, not saved

		float Length() const;        // seconds on the Animator's time
		float End() const { return Start + Length(); }
		// The clip time played at an Animator time (the strip's range is not checked)
		float ClipTimeAt(float time) const;
		// Influence at an Animator time inside the strip
		float InfluenceAt(float time) const;
	};

	struct NlaTrack {
		std::string Name = "NlaTrack";
		std::vector<NlaStrip> Strips;   // sorted by Start, not overlapping
		bool Muted = false;
		bool Solo = false;
		bool Locked = false;

		void SortStrips();
		// The strip that plays at a time (with its extend), or -1; `held` when outside its range
		int ActiveStrip(float time, bool& held) const;
	};

	// The pose of a clip at a clip time (bind pose when it can't be found)
	using NlaSampler = std::function<void(const std::string& clip, float seconds, std::vector<NodeTRS>& out)>;

	// Evaluates the tracks at `time` over `pose` (sized to the skeleton; usually the bind pose).
	// `bind` is the rest pose that Combine / Add / Subtract / Multiply are relative to.
	void EvaluateNla(const std::vector<NlaTrack>& tracks, float time, const std::vector<NodeTRS>& bind,
		const NlaSampler& sample, std::vector<NodeTRS>& pose);

	// Blends `layer` over `pose` per node with a mode and influence
	void BlendNla(NlaBlend mode, float influence, const std::vector<NodeTRS>& bind,
		const std::vector<NodeTRS>& layer, std::vector<NodeTRS>& pose);

	const char* NlaBlendName(NlaBlend blend);
	const char* NlaExtendName(NlaExtend extend);
}
