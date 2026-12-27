#include "stpch.h"
#include "RouteFollower.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Route {

	namespace {
		// The first stop in (from, to] going forwards, or [to, from) backwards
		int FirstStop(const std::vector<Stop>& stops, float length, float from, float to, bool fromToo) {
			int found = -1;
			float best = 1e30f;
			const bool forward = to >= from;
			for (int i = 0; i < static_cast<int>(stops.size()); i++) {
				const float at = std::clamp(stops[static_cast<size_t>(i)].At, 0.0f, 1.0f) * length;
				const bool inside = forward ? (at > from || (fromToo && at >= from)) && at <= to : (at < from || (fromToo && at <= from)) && at >= to;
				if (inside && std::abs(at - from) < best) { best = std::abs(at - from); found = i; }
			}
			return found;
		}

		// Moves the wanted point by `step`, stopping at the first stop on the way
		void Move(State& s, const Input& in, const std::vector<Stop>& stops, float step) {
			bool wrapped = false;
			// (twice at most: past one end and on from the other; a step longer than the curve is cut)
			step = std::min(step, in.Length);
			for (int leg = 0; leg < 2 && step > 0.0f; leg++) {
				if (in.How != Mode::PingPong) s.Direction = 1;
				const float end = s.Direction > 0 ? in.Length : 0.0f;
				const float to = s.Direction > 0 ? std::min(s.Distance + step, end) : std::max(s.Distance - step, end);
				const int stop = FirstStop(stops, in.Length, s.Distance, to, wrapped);
				if (stop >= 0) {
					s.Distance = std::clamp(stops[static_cast<size_t>(stop)].At, 0.0f, 1.0f) * in.Length;
					s.Pending = stop;
					return;
				}
				step -= std::abs(to - s.Distance);
				s.Distance = to;
				// (only past an end: a rounding rest of the step must not take it back to the start)
				if (to != end || step <= 0.0f || in.How == Mode::Once) return;
				if (in.How == Mode::Loop) { s.Distance = 0.0f; wrapped = true; }
				else s.Direction = -s.Direction;
			}
		}
	}

	float SpeedOf(const State& s, float ownSpeed) {
		const float speed = s.SpeedOverride > 0.0f ? s.SpeedOverride : s.StopSpeed > 0.0f ? s.StopSpeed : ownSpeed;
		return std::isfinite(speed) ? std::max(speed, 0.0f) : 0.0f;
	}

	int Advance(State& s, const Input& in, const std::vector<Stop>& stops) {
		if (!(in.Dt > 0.0f)) return -1;
		switch (s.Now) {
		case Status::Paused:
		case Status::Finished:
			return -1;
		case Status::Attending:
			if (s.AttendLeft > 0.0f && (s.AttendLeft -= in.Dt) <= 0.0f) {
				s.AttendLeft = 0.0f;
				if (s.Held) { s.Held = false; s.Interactor = 0; s.Now = Status::Paused; }
				else s.Rejoin = true;
			}
			return -1;
		case Status::Returning:
			if (in.Gap <= in.Arrive || (in.Stalled && in.Gap <= in.Lead)) s.Now = s.Left > 0.0f ? Status::Waiting : Status::Walking;
			return -1;
		case Status::Waiting:
			if ((s.Left -= in.Dt) <= 0.0f) { s.Left = 0.0f; s.Now = Status::Walking; }
			return -1;
		case Status::Walking:
			break;
		}

		if (s.Pending >= 0) {
			// (a blocked character that is close enough counts: the stop may be inside something)
			if (!(in.Gap <= in.Arrive || (in.Stalled && in.Gap <= in.Lead))) return -1;
			const int reached = s.Pending;
			s.Pending = -1;
			s.Reached++;
			if (reached >= static_cast<int>(stops.size())) return -1;   // (the list changed)
			const Stop& stop = stops[static_cast<size_t>(reached)];
			if (stop.Speed > 0.0f) s.StopSpeed = stop.Speed;
			if (stop.Wait > 0.0f) { s.Left = stop.Wait; s.Now = Status::Waiting; }
			return reached;
		}

		if (!(in.Length > 0.0f)) return -1;
		s.Distance = std::clamp(s.Distance, 0.0f, in.Length);
		if (in.How == Mode::Once && s.Distance >= in.Length) {
			if (in.Gap <= in.Arrive || (in.Stalled && in.Gap <= in.Lead)) s.Now = Status::Finished;
			return -1;
		}
		if (in.Gap <= in.Lead) Move(s, in, stops, SpeedOf(s, in.Speed) * in.Dt);
		return -1;
	}

	void Attend(State& s, float seconds, uint64_t who) {
		s.Held = s.Now == Status::Paused || (s.Now == Status::Attending && s.Held);
		s.Now = Status::Attending;
		s.AttendLeft = std::max(seconds, 0.0f);
		s.Interactor = who;
		s.Rejoin = false;
	}

	void Pause(State& s) {
		s.Held = false;
		s.Now = Status::Paused;
		s.Rejoin = false;
	}

	void Resume(State& s) {
		s.Held = false;
		if (s.Now == Status::Paused || s.Now == Status::Attending) s.Rejoin = true;
	}

	void Release(State& s) {
		if (s.Now == Status::Attending) s.Held = false;
		else if (s.Now == Status::Finished) Return(s, 0.0f);
		else Resume(s);
	}

	void Hold(State& s) {
		if (s.Now == Status::Attending) s.Held = true;
		else if (s.Now != Status::Finished) Pause(s);
	}

	void Return(State& s, float distance) {
		s.Rejoin = false;
		s.Interactor = 0;
		s.AttendLeft = 0.0f;
		s.Distance = distance;
		s.Pending = -1;
		s.Now = Status::Returning;
	}

	bool IsWalking(const State& s) { return s.Now == Status::Walking || s.Now == Status::Returning; }

}
