#pragma once

/**
 * @file CinematicComponents.h
 * @brief Cinematics: the sequence an entity plays.
 */

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace Lunex {

	// Plays a sequence (.lusequence) in Play mode (SequenceSystem)
	struct SequenceComponent {
		std::string Sequence;                        // relative to the assets when possible
		bool PlayOnStart = true;
		bool Loop = false;
		float Speed = 1.0f;
		bool RestoreAtEnd = false;                   // everything goes back to how it was before
		bool DestroyAtEnd = false;                   // the entity with this component
		std::string SkipKey;                         // empty: it cannot be skipped
		std::string SkipButton;                      // of the gamepad
		std::map<std::string, uint64_t> Bindings;    // other entities for the names of the sequence
		std::shared_ptr<void> Runtime;               // (not serialized, not copied)

		SequenceComponent() = default;
		SequenceComponent(const SequenceComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		SequenceComponent(SequenceComponent&&) = default;
		SequenceComponent& operator=(SequenceComponent&&) = default;
		SequenceComponent& operator=(const SequenceComponent& o) {
			Sequence = o.Sequence; PlayOnStart = o.PlayOnStart; Loop = o.Loop; Speed = o.Speed;
			RestoreAtEnd = o.RestoreAtEnd; DestroyAtEnd = o.DestroyAtEnd;
			SkipKey = o.SkipKey; SkipButton = o.SkipButton; Bindings = o.Bindings;
			Runtime.reset();
			return *this;
		}
	};
#define LNX_SEQUENCE_FIELDS(F) F(Sequence) F(PlayOnStart) F(Loop) F(Speed) F(RestoreAtEnd) F(DestroyAtEnd) F(SkipKey) F(SkipButton)

}
