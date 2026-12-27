// The maths of curves (Math/Spline) and the logic of following a route (Gameplay/RouteFollower)
#include "../Suite.h"
#include "Math/Spline.h"
#include "Gameplay/RouteFollower.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace Suite_Route {

	using namespace Lunex;
	using namespace Lunex::Math;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }
	static bool Near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) <= e; }
	static bool Near(const glm::vec3& a, const glm::vec3& b, float e = 1e-3f) { return glm::length(a - b) <= e; }
	static bool Finite(const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
	static SplinePoint P(float x, float z) { return { glm::vec3(x, 0.0f, z) }; }

	static void Curves() {
		Spline none({}, SplineKind::CatmullRom, false);
		Check(none.Empty() && none.Length() == 0.0f && Finite(none.PositionAt(1.0f)) && Finite(none.TangentAt(1.0f)) && none.Closest({ 1, 2, 3 }) == 0.0f, "no points");
		Spline one({ P(2, 3) }, SplineKind::CatmullRom, true);
		Check(one.Length() == 0.0f && Near(one.PositionAt(5.0f), { 2, 0, 3 }) && Finite(one.TangentAt(0.0f)) && !one.Closed(), "one point");
		Spline two({ P(0, 0), P(10, 0) }, SplineKind::CatmullRom, false);
		Check(Near(two.Length(), 10.0f) && Near(two.PositionAt(2.5f), { 2.5f, 0, 0 }, 0.01f) && Near(two.TangentAt(3.0f), { 1, 0, 0 }), "two points: a straight line at a steady speed");
		Check(Near(two.Closest({ 4, 0, 5 }), 4.0f, 0.01f) && two.Closest({ -5, 0, 0 }) == 0.0f && Near(two.Closest({ 50, 0, 0 }), 10.0f), "closest, clamped at the ends");
		for (const SplineKind kind : { SplineKind::CatmullRom, SplineKind::Bezier, SplineKind::Linear }) {
			const float nan = std::numeric_limits<float>::quiet_NaN();
			Spline bad({ P(0, 0), P(0, 0), P(nan, 1), P(3, 0), P(3, 0), P(3, 0) }, kind, false);
			bool ok = std::isfinite(bad.Length());
			for (int i = 0; i <= 20; i++) ok &= Finite(bad.PositionAt(bad.Length() * i / 20.0f)) && Finite(bad.TangentAt(bad.Length() * i / 20.0f));
			ok &= Finite(bad.PositionAt(nan)) && std::isfinite(bad.Closest(glm::vec3(nan)));
			Check(ok, "repeated points and NaN");
			Spline same({ P(1, 1), P(1, 1), P(1, 1) }, kind, true);
			Check(same.Length() == 0.0f && Near(same.PositionAt(1.0f), { 1, 0, 1 }), "all points the same");
		}
		const std::vector<SplinePoint> square{ P(0, 0), P(4, 0), P(4, 4), P(0, 4) };
		Spline linear(square, SplineKind::Linear, true);
		Check(Near(linear.Length(), 16.0f) && Near(linear.PositionAt(6.0f), { 4, 0, 2 }) && Near(linear.PositionAt(16.0f), { 0, 0, 0 }), "closed");
		Spline round(square, SplineKind::CatmullRom, true);
		// Steady speed: equal distances, equal chords
		float low = 1e9f, high = 0.0f;
		for (int i = 0; i < 64; i++) {
			const float d = glm::length(round.PositionAt(round.Length() * (i + 1) / 64.0f) - round.PositionAt(round.Length() * i / 64.0f));
			low = std::min(low, d); high = std::max(high, d);
		}
		Check(round.Length() > 16.0f && high / low < 1.05f && Near(round.PositionAt(round.Length() * 0.25f), { 4, 0, 0 }, 0.05f), "Catmull-Rom goes through its points at a steady speed");
		std::vector<SplinePoint> bezier{ P(0, 0), P(4, 0) };
		bezier[0].TangentOut = { 0, 0, 2 }; bezier[1].TangentIn = { 0, 0, 2 };
		Spline arch(bezier, SplineKind::Bezier, false);
		Check(Near(arch.PositionAt(arch.Length() * 0.5f), { 2, 0, 1.5f }, 0.02f) && arch.Length() > 4.0f, "Bezier handles");
	}

	// Walks a straight 10 m route with something that follows the wanted point at once
	struct Walker {
		Route::State State;
		Route::Input In;
		std::vector<Route::Stop> Stops;
		std::vector<int> Reached;
		float At = 0.0f;
		Walker() { In.Length = 10.0f; In.Speed = 2.0f; In.Dt = 0.1f; In.Lead = 0.5f; In.Arrive = 0.05f; }
		void Run(int frames) {
			for (int i = 0; i < frames; i++) {
				In.Gap = std::fabs(State.Distance - At);
				if (State.Rejoin) { Route::Return(State, At); In.Gap = 0.0f; }
				const int r = Route::Advance(State, In, Stops);
				if (r >= 0) Reached.push_back(r);
				if (Route::IsWalking(State)) At = State.Distance;
			}
		}
	};

	static void Routes() {
		using namespace Route;
		Walker w;
		w.Run(10);
		Check(Near(w.State.Distance, 2.0f) && w.State.Now == Status::Walking, "advances at its speed");
		w.Run(45);
		Check(Near(w.State.Distance, 1.0f, 0.01f), "loops");

		Walker stops;
		stops.Stops = { { 0.5f, 1.0f, "", "", 4.0f }, { 0.25f, 0.0f, "", "", 0.0f } };
		stops.Run(15);
		Check(stops.Reached == std::vector<int>{ 1 } && stops.State.Now == Status::Walking, "a stop without wait only tells");
		stops.Run(13);
		Check(stops.Reached == std::vector<int>({ 1, 0 }) && stops.State.Now == Status::Waiting && Near(stops.State.Distance, 5.0f), "waits at the stop");
		stops.Run(5);
		Check(Near(stops.State.Distance, 5.0f), "stays while it waits");
		stops.Run(10);
		Check(stops.State.Now == Status::Walking && SpeedOf(stops.State, 2.0f) == 4.0f && stops.State.Distance > 5.0f, "goes on with the speed of the stop");

		Walker ping;
		ping.In.How = Mode::PingPong;
		ping.Run(60);
		Check(ping.State.Direction == -1 && Near(ping.State.Distance, 8.0f, 0.01f), "ping pong turns back");
		ping.Run(50);
		Check(ping.State.Direction == 1 && Near(ping.State.Distance, 2.0f, 0.01f), "and forth again");
		Walker ends;
		ends.In.How = Mode::PingPong;
		ends.Stops = { { 1.0f, 0.0f }, { 0.0f, 0.0f } };
		ends.Run(120);
		Check(ends.Reached == std::vector<int>({ 0, 1 }), "stops at both ends, once each");
		Walker loop;
		loop.Stops = { { 0.0f, 0.0f } };
		loop.Run(120);
		Check(loop.Reached == std::vector<int>({ 0, 0 }), "a stop at the start of a loop, once a lap");

		Walker once;
		once.In.How = Mode::Once;
		once.Stops = { { 1.0f, 0.5f } };
		once.Run(80);
		Check(once.State.Now == Status::Finished && once.Reached == std::vector<int>{ 0 } && Near(once.State.Distance, 10.0f), "once: ends, with the stop of the end");

		Walker blocked;
		for (int i = 0; i < 100; i++) { blocked.In.Gap = blocked.State.Distance; Advance(blocked.State, blocked.In, {}); }
		Check(blocked.State.Distance <= 0.71f, "the wanted point does not run away from a blocked one");

		Walker met;
		met.Run(20);
		Attend(met.State, 1.0f, 7);
		met.Run(5);
		Check(met.State.Now == Status::Attending && Near(met.State.Distance, 4.0f) && met.State.Interactor == 7, "attends");
		met.At = 3.0f;   // taken aside
		met.Run(7);
		Check(IsWalking(met.State) && met.State.Interactor == 0 && met.State.Distance < 3.5f, "after the time goes back to the closest point");
		met.Run(10);
		Check(met.State.Now == Status::Walking && met.State.Distance > 4.0f && met.State.Direction == 1, "and goes on");
		Attend(met.State, 0.0f, 0);
		met.Run(200);
		Check(met.State.Now == Status::Attending, "without time: until it is resumed");
		Resume(met.State);
		met.Run(3);
		Check(met.State.Now == Status::Walking, "resumed");

		// A behavior tree that decides when it walks
		Walker led;
		led.Run(20);
		Hold(led.State);
		led.Run(10);
		Check(led.State.Now == Status::Paused, "held");
		Attend(led.State, 1.0f, 7);
		led.Run(15);
		Check(led.State.Now == Status::Paused && led.State.Interactor == 0, "used while held: attends, and is held again");
		Release(led.State);
		led.Run(3);
		Check(IsWalking(led.State), "released");
		Attend(led.State, 1.0f, 7);
		Hold(led.State);
		Check(led.State.Now == Status::Attending, "who is being attended is not left halfway");
		Release(led.State);
		led.Run(15);
		Check(IsWalking(led.State), "and released meanwhile, it goes on");
		Walker ended;
		ended.In.How = Mode::Once;
		ended.Stops = { { 0.5f, 0.5f } };
		ended.Run(200);
		Check(ended.State.Now == Status::Finished && ended.State.Reached == 1, "it ended, with one stop");
		Release(ended.State);
		ended.Run(5);
		Check(IsWalking(ended.State) && ended.State.Distance < 5.0f, "released after the end, from the start");

		Walker waiting;
		waiting.Stops = { { 0.2f, 2.0f } };
		waiting.Run(14);
		const float left = waiting.State.Left;
		Pause(waiting.State);
		waiting.Run(30);
		Resume(waiting.State);
		waiting.Run(2);
		Check(left > 0.0f && waiting.State.Now == Status::Waiting && Near(waiting.State.Left, left - 0.1f), "interrupted at a stop, it finishes the wait");

		Walker nothing;
		nothing.In.Length = 0.0f;
		nothing.Stops = { { 0.5f, 1.0f } };
		nothing.Run(10);
		Check(nothing.State.Distance == 0.0f && nothing.Reached.empty(), "a curve without length");
	}

	static int Run() {
		g_Pass = g_Fail = 0;
		Curves();
		Routes();
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Suite("Route", Run);

}
