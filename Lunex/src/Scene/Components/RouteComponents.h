#pragma once

/**
 * @file RouteComponents.h
 * @brief A curve in the scene, and what walks along one (RouteSystem).
 */

#include "Gameplay/RouteFollower.h"
#include "Math/Spline.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace Lunex {

	// Points in the space of the entity
	struct CurveComponent {
		std::vector<Math::SplinePoint> Points{ { glm::vec3(-2.0f, 0.0f, 0.0f) }, { glm::vec3(2.0f, 0.0f, 0.0f) } };
		Math::SplineKind Kind = Math::SplineKind::CatmullRom;
		bool Closed = false;
	};

	// The entity walks along a curve: with its Nav Agent, else its Character Controller or body, else
	// by its transform. With an Interactable, using it makes it stop and attend
	struct RouteComponent {
		bool Enabled = true;
		uint64_t Curve = 0;                    // entity UUID with a Curve; 0: this one
		float Speed = 1.5f;                    // m/s
		Route::Mode Mode = Route::Mode::Loop;
		float Start = 0.0f;                    // 0..1 of the curve: several spread over one curve
		bool FaceMovement = true;              // (a Nav Agent turns as its own setting says)
		bool PauseOnInteract = true;
		float InteractTime = 4.0f;             // seconds that it attends; 0: until ResumeRoute
		bool FaceInteractor = true;
		std::vector<Route::Stop> Stops;

		// Of a saved game: how far it got. It is taken when the scene starts
		std::optional<Route::State> Saved;

		// Runtime (RouteSystem)
		Route::State Run;
		glm::vec3 LastPosition{ 0.0f };        // to notice that it is blocked
		float Still = 0.0f;
		int ClipBefore = -1;                   // the clip of the animator that a stop replaced

		RouteComponent() = default;
		RouteComponent(const RouteComponent& o) { *this = o; }
		// (entt moves components when another one is removed: what is running stays with it)
		RouteComponent(RouteComponent&&) = default;
		RouteComponent& operator=(RouteComponent&&) = default;
		RouteComponent& operator=(const RouteComponent& o) {
			Enabled = o.Enabled; Curve = o.Curve; Speed = o.Speed; Mode = o.Mode; Start = o.Start; FaceMovement = o.FaceMovement;
			PauseOnInteract = o.PauseOnInteract; InteractTime = o.InteractTime; FaceInteractor = o.FaceInteractor; Stops = o.Stops; Saved = o.Saved;
			Run = {}; LastPosition = glm::vec3(0.0f); Still = 0.0f; ClipBefore = -1;
			return *this;
		}
	};
	// (Mode and Stops are written apart)
#define LNX_ROUTE_FIELDS(F) F(Enabled) F(Curve) F(Speed) F(Start) F(FaceMovement) F(PauseOnInteract) F(InteractTime) F(FaceInteractor)

}
