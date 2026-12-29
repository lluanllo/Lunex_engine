#pragma once

/**
 * @file RouteFollower.h
 * @brief The logic of following a route, apart from the scene: where the wanted point is, the stops,
 * attending somebody and going back. RouteSystem moves the entity towards the wanted point.
 */

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex::Route {

	enum class Mode { Loop = 0, PingPong, Once, Held };   // Held: it does not walk, it stays where Start says
	enum class Status { Walking = 0, Waiting, Attending, Returning, Paused, Finished };

	struct Stop {
		float At = 0.5f;               // 0..1 of the curve
		float Wait = 2.0f;             // seconds
		std::string Animation;         // clip or montage, as BT.PlayAnimation
		std::string Event;             // sent to the entity, as BT.SendEvent
		float Speed = 0.0f;            // from here to the next stop with one; 0: no change
	};

	struct State {
		bool Started = false;
		Status Now = Status::Walking;
		float Distance = 0.0f;         // of the wanted point, along the curve
		int Direction = 1;             // PingPong
		float Left = 0.0f;             // of the wait at a stop
		float AttendLeft = 0.0f;       // 0 while attending: until Resume
		int Pending = -1;              // stop the wanted point is at, the entity not yet there
		float StopSpeed = 0.0f;        // of the last stop that set one
		float SpeedOverride = 0.0f;    // of a script; 0: none
		bool Rejoin = false;           // go back to the closest point of the curve (the system finds it)
		uint64_t Interactor = 0;       // entity UUID of who it attends
		bool Held = false;             // it was paused when somebody used it: it is again, after attending
		uint32_t Reached = 0;          // stops it got to
	};

	struct Input {
		float Length = 0.0f;           // of the curve
		float Speed = 0.0f;
		Mode How = Mode::Loop;
		float Dt = 0.0f;
		float Gap = 0.0f;              // from the entity to the wanted point
		float Lead = 0.0f;             // the wanted point waits when it is further ahead than this
		float Arrive = 0.0f;           // close enough to be there
		bool Stalled = false;          // it has not moved for a while
	};

	float SpeedOf(const State& s, float ownSpeed);

	// One frame. Returns the stop the entity has just got to, or -1
	int Advance(State& s, const Input& in, const std::vector<Stop>& stops);

	void Attend(State& s, float seconds, uint64_t who);   // seconds 0: until Resume
	void Pause(State& s);
	void Resume(State& s);                                // ends Pause and Attending
	// From whoever decides when it walks (a behavior tree): who is being attended is not left halfway.
	// One that ended starts again
	void Release(State& s);
	void Hold(State& s);
	// After Rejoin: the closest point of the curve to the entity
	void Return(State& s, float distance);
	bool IsWalking(const State& s);                       // on its way: walking or going back

}
