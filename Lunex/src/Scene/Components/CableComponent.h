#pragma once

/**
 * @file CableComponent.h
 * @brief A rope, a cable or a wire between two places: it hangs, moves with what holds it, lies on what it touches
 * and can hold the bodies at its ends (CableSystem).
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>

namespace Lunex {

	class Model;
	struct CableRuntime;

	struct CableComponent {
		// ---- Ends ----
		uint64_t From = 0;                       // the entity where it begins; 0: this one
		uint64_t To = 0;                         // where it ends; 0: this one
		glm::vec3 FromAnchor{ 0.0f };            // in the space of each
		glm::vec3 ToAnchor{ 2.0f, 0.0f, 0.0f };
		bool Loose = false;                      // nothing holds its end
		// ---- Rope ----
		float Slack = 0.15f;                     // how much longer than the way between its ends
		float Length = 0.0f;                     // metres; 0: by the slack
		float Radius = 0.02f;
		float Stiffness = 0.0f;                  // 0 a string, 1 a bar
		float Damping = 0.4f;
		float GravityScale = 1.0f;
		float AirDrag = 0.3f;                    // 1/s: how much the wind takes it along
		// ---- Bodies ----
		bool Holds = true;                       // the bodies at its ends go no farther than its length
		float BreakForce = 0.0f;                 // newtons that part it; 0: nothing does
		bool Collides = true;
		float Friction = 0.5f;
		// ---- Drawing ----
		int Segments = 24;
		int Sides = 8;
		float Tile = 0.5f;                       // metres of rope for one image

		// ---- While it runs (not saved, not copied) ----
		std::shared_ptr<CableRuntime> Runtime;
		float CutRequested = -1.0f;              // 0..1 of its length
		bool BrokeThisFrame = false;

		CableComponent() = default;
		CableComponent(const CableComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		CableComponent(CableComponent&&) = default;
		CableComponent& operator=(CableComponent&&) = default;
		CableComponent& operator=(const CableComponent& o) {
			From = o.From; To = o.To; FromAnchor = o.FromAnchor; ToAnchor = o.ToAnchor; Loose = o.Loose; Slack = o.Slack; Length = o.Length; Radius = o.Radius;
			Stiffness = o.Stiffness; Damping = o.Damping; GravityScale = o.GravityScale; AirDrag = o.AirDrag; Holds = o.Holds; BreakForce = o.BreakForce;
			Collides = o.Collides; Friction = o.Friction; Segments = o.Segments; Sides = o.Sides; Tile = o.Tile;
			Runtime.reset(); CutRequested = -1.0f; BrokeThisFrame = false;
			return *this;
		}
	};
#define LNX_CABLE_FIELDS(F) F(From) F(To) F(FromAnchor) F(ToAnchor) F(Loose) F(Slack) F(Length) F(Radius) F(Stiffness) F(Damping) F(GravityScale) F(AirDrag) \
	F(Holds) F(BreakForce) F(Collides) F(Friction) F(Segments) F(Sides) F(Tile)

}
