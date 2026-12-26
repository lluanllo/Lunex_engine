#pragma once

/**
 * @file SoftBodyComponents.h
 * @brief Soft Body: a mesh with an inside that gives way and comes back. A simpler solid moves in its place
 * (SoftBodySystem), and it pushes and is pushed by the rigid bodies.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace Lunex {

	struct SoftBodyRuntime;

	struct SoftBodyComponent {
		enum class Hold {
			Nothing = 0,
			Bottom,      // its lowest points
			Top,
			Around       // what is within a distance of a point
		};

		// ---- Material ----
		float Stiffness = 20.0f;           // kPa (Young's modulus): jelly 5, a cushion 15, a tyre 1000
		float KeepsVolume = 0.9f;          // 0: like foam, it hardly bulges; 1: like water, what sinks on one side comes out on the others
		float Damping = 1.5f;              // of its wobble, 1/s
		float Dents = 0.0f;                // strain from which it does not come back; 0: it always does
		float Density = 400.0f;            // kg per cubic metre
		float Friction = 0.8f;
		float Inflation = 1.0f;            // of its volume: scripts blow it up and let it down
		float GravityScale = 1.0f;
		// ---- Simulation ----
		int Detail = 7;                    // cells along its longest side
		int Substeps = 8;
		glm::vec3 StartVelocity{ 0.0f };   // m/s, when it appears
		int Layer = 0;                     // collision layer
		bool Solid = true;                 // rays find it and characters walk on it
		// ---- Attached ----
		Hold Attached = Hold::Nothing;
		glm::vec3 AttachPoint{ 0.0f };     // Around: in the space of the entity
		float AttachRadius = 0.25f;        // and metres
		uint64_t AttachTo = 0;             // an entity, with its rigid body if it has one. 0: its own place
		std::string AttachBone;            // of that entity's skeleton

		// ---- Not saved ----
		bool Inspected = false;            // the editor wants to see its cells this frame
		std::shared_ptr<SoftBodyRuntime> Runtime;   // not copied

		SoftBodyComponent() = default;
		SoftBodyComponent(const SoftBodyComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		SoftBodyComponent(SoftBodyComponent&&) = default;
		SoftBodyComponent& operator=(SoftBodyComponent&&) = default;
		SoftBodyComponent& operator=(const SoftBodyComponent& o);
	};
#define LNX_SOFT_BODY_FIELDS(F) F(Stiffness) F(KeepsVolume) F(Damping) F(Dents) F(Density) F(Friction) F(Inflation) F(GravityScale) F(Detail) F(Substeps) F(StartVelocity) F(Layer) F(Solid) \
	F(AttachPoint) F(AttachRadius) F(AttachTo) F(AttachBone)

	// Whether a point of it at rest (`point`, in the space of the entity with its scale) is attached. `low` and `high`:
	// its lowest and its highest points; `cell`: how high its cells are
	bool IsAttached(const SoftBodyComponent& component, const glm::vec3& point, const glm::vec3& scale, float low, float high, float cell);

	enum class SoftBodyPreset { Jelly = 0, Cushion, Rubber, Balloon, Flesh, Clay, Count };
	const char* SoftBodyPresetName(SoftBodyPreset preset);
	void ApplySoftBodyPreset(SoftBodyComponent& component, SoftBodyPreset preset);

}
