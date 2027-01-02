#include "stpch.h"
#include "HairPresets.h"
#include "Parts/Pieces.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string_view>

namespace Lunex::Nature {

	namespace {
		// 0..1: how much hair grows at a side of a head. Down to the nape behind, over the ears, and up to the forehead
		bool OnScalp(const glm::vec3& d) {
			const float front = std::atan2(std::abs(d.x), d.z) / kPi;   // 0: the front, 1: the back
			const float line = front < 0.28f ? glm::mix(0.55f, 0.42f, front / 0.28f) : front < 0.5f ? glm::mix(0.42f, -0.02f, (front - 0.28f) / 0.22f) : glm::mix(-0.02f, -0.5f, std::min((front - 0.5f) / 0.3f, 1.0f));
			return d.y > line;
		}

		struct Head {
			const HairSkin& Skin;
			HairHead Ball;
			glm::vec3 Side(const glm::vec3& p) const { return Unit(p - Ball.Center); }
			bool Near(const glm::vec3& p) const { return glm::distance(p, Ball.Center) < Ball.Radius * 1.9f; }
			glm::vec3 On(const glm::vec3& side, float out = 1.0f) const { return Ball.Center + Unit(side) * Ball.Radius * out; }
		};
	}

	const std::vector<HairPreset>& HairPresets() {
		static const std::vector<HairPreset> presets = {
			{ "Long", "Loose", "Down to the shoulders and more, parted in the middle" },
			{ "Wavy", "Loose", "Long, with waves" },
			{ "Curls", "Loose", "Many curls, to the shoulders" },
			{ "Bob", "Loose", "To the jaw" },
			{ "Fringe", "Loose", "Long behind, straight over the forehead" },
			{ "Short", "Short", "Combed to a side" },
			{ "Buzz Cut", "Short", "A few millimeters" },
			{ "Slicked Back", "Short", "With gel: it does not move" },
			{ "Mohawk", "Short", "A crest held up, the sides shaved" },
			{ "Afro", "Short", "A ball of tight curls" },
			{ "Beard", "Short", "From ear to ear" },
			{ "Ponytail", "Tied", "High, behind" },
			{ "Pigtails", "Tied", "One at each side" },
			{ "Braid", "Tied", "One, long, behind" },
			{ "Twin Braids", "Tied", "One at each side" },
			{ "Bun", "Tied", "Up, in a coil" },
			{ "Dreadlocks", "Locks", "All over the head" },
			{ "Box Braids", "Locks", "Thin braids all over the head" },
			{ "Rope Twists", "Locks", "Two strands around each other, all over the head" },
		};
		return presets;
	}

	void Drape(HairGuide& guide, const HairHead& head, const glm::vec3& flow, float length, float meter, float gravity) {
		const float step = length * meter / kGuideSteps, ball = head.Radius * 1.04f;
		glm::vec3 p = guide.Root, way = Unit(flow, guide.Normal);
		const float start = glm::distance(p, head.Center);
		for (int i = 0; i < kGuideSteps; i++) {
			// (it gets heavier along it: a short one stands, a long one hangs)
			way = Unit(way + glm::vec3(0, -1, 0) * (gravity * std::min(step / (head.Radius * 0.35f), 1.5f)), way);
			glm::vec3 next = p + way * step;
			const float out = std::max(ball, std::min(start * 1.03f, head.Radius * 1.5f) * (next.y > head.Center.y - head.Radius * 0.6f ? 1.0f : 0.0f));
			// Around the ball and not into it. Under it, it falls straight
			glm::vec3 d = next - head.Center;
			if (d.y > -head.Radius * 0.75f) {
				const float wide = std::max(out, 1e-6f);
				if (glm::length(d) < wide) next = head.Center + Unit(d, guide.Normal) * wide;
			}
			else {
				const float wide = head.Radius * 0.72f, across = std::hypot(d.x, d.z);
				if (across < wide && across > 1e-5f) { next.x = head.Center.x + d.x / across * wide; next.z = head.Center.z + d.z / across * wide; }
			}
			guide.Ways[i] = Unit(next - p, way);
			way = Unit(way + guide.Ways[i], guide.Ways[i]);
			p += guide.Ways[i] * step;
		}
	}

	HairTie MakeTie(const HairHead& head, float meter, const glm::vec3& point, const glm::vec3& out, float length, Weave is) {
		HairTie tie;
		tie.Is = is;
		tie.Point = point;
		tie.Out = Unit(out);
		const float l = length * meter;
		const glm::vec3 away = Unit(glm::vec3(tie.Out.x, std::min(tie.Out.y, 0.0f) * 0.2f, tie.Out.z), tie.Out);
		tie.Path[0] = tie.Out * (l * 0.14f) + away * (l * 0.06f);
		tie.Path[1] = away * (l * 0.24f) + glm::vec3(0, -l * 0.36f, 0);
		tie.Path[2] = away * (l * 0.2f) + glm::vec3(0, -l * 0.84f, 0);
		tie.Width = head.Radius * (is == Weave::Bun ? 0.5f : is == Weave::Loose ? 0.3f : 0.2f);
		tie.Tip = is == Weave::Loose ? 0.25f : 0.5f;
		tie.Turns = is == Weave::Bun ? 2.5f : std::max(length / 0.035f, 3.0f);
		tie.Fuzz = is == Weave::Loose ? 0.15f : 0.1f;
		if (is == Weave::Bun) tie.Gel = 1.0f;
		return tie;
	}

	HairDo MakeHairDo(const char* preset, const HairSkin& skin) {
		const std::string_view name = preset;
		const Head head{ skin, HeadOf(skin) };
		const HairHead& ball = head.Ball;
		const float meter = std::max(skin.Meter, 1e-9f), radius = ball.Radius / meter;   // (the sizes of a head of 10 cm, for any)
		const float scale = glm::clamp(radius / 0.1f, 0.05f, 50.0f);

		HairDo made;
		HairStyle& style = made.Style;
		HairPhysics& moves = made.Physics;
		moves.On = true;
		style.Count = 3200; style.Children = 5; style.ChildRadius = 0.007f * scale;
		style.Width = 0.0011f * scale; style.Taper = 0.6f; style.Segments = 12;
		style.Length = 0.4f * scale; style.LengthVary = 0.12f;
		style.Spread = 6.0f; style.Frizz = 0.05f; style.Clump = 0.55f;

		// Where it grows, and the way each guide starts
		std::function<bool(const glm::vec3&)> grows = OnScalp;
		std::function<glm::vec3(const glm::vec3&, const glm::vec3&)> flow = [](const glm::vec3& d, const glm::vec3& n) { return n * 0.35f + Unit(glm::vec3(d.x >= 0.0f ? 1.0f : -1.0f, -0.1f, -0.55f)); };
		std::function<float(const glm::vec3&)> length = [](const glm::vec3&) { return 1.0f; };
		float gravity = 0.9f, gel = 0.0f;
		const auto back = [](const glm::vec3&, const glm::vec3& n) { return n * 0.2f + glm::vec3(0, 0.25f, -1.0f); };

		if (name == "Wavy") { style.Curl = 0.035f; style.CurlTurns = 3.5f; style.Segments = 20; style.Clump = 0.7f; }
		else if (name == "Curls") { style.Length = 0.32f * scale; style.Curl = 0.032f; style.CurlTurns = 7.0f; style.Segments = 44; style.Count = 1700; style.ChildRadius = 0.006f * scale; style.Clump = 0.8f; style.Frizz = 0.06f; gravity = 0.75f; }
		else if (name == "Bob") { style.Length = 0.2f * scale; style.LengthVary = 0.05f; }
		else if (name == "Fringe") {
			const auto before = flow;
			flow = [before](const glm::vec3& d, const glm::vec3& n) { return d.z > 0.35f && std::abs(d.x) < 0.6f ? n * 0.25f + glm::vec3(d.x * 0.3f, 0.0f, 1.0f) : before(d, n); };
			length = [](const glm::vec3& d) { return d.z > 0.35f && std::abs(d.x) < 0.6f ? 0.3f : 1.0f; };
			style.LengthVary = 0.06f;
		}
		else if (name == "Short") {
			style.Length = 0.065f * scale; style.Count = 5200; style.Children = 3; style.ChildRadius = 0.004f * scale; style.Segments = 7; gravity = 0.55f;
			flow = [](const glm::vec3& d, const glm::vec3& n) { return n * 0.45f + glm::vec3(d.y > 0.55f ? 0.9f : 0.0f, d.y > 0.55f ? 0.0f : -1.0f, d.z > 0.2f ? 0.3f : -0.35f); };
			length = [](const glm::vec3& d) { return glm::mix(0.35f, 1.1f, Smooth(-0.1f, 0.7f, d.y)); };
		}
		else if (name == "Buzz Cut") {
			style.Length = 0.009f * scale; style.Count = 16000; style.Children = 2; style.ChildRadius = 0.002f * scale; style.Segments = 2; style.Width = 0.0008f * scale; gravity = 0.0f; gel = 1.0f;
			flow = [](const glm::vec3&, const glm::vec3& n) { return n + glm::vec3(0, -0.25f, 0.2f); };
		}
		else if (name == "Slicked Back") { style.Length = 0.16f * scale; style.Spread = 2.0f; style.Frizz = 0.01f; style.Clump = 0.8f; style.Roughness = 0.25f; flow = back; gravity = 0.7f; gel = 1.0f; }
		else if (name == "Mohawk") {
			style.Length = 0.13f * scale; style.Count = 2200; style.Children = 6; style.Spread = 5.0f; gravity = 0.0f; gel = 0.9f; style.Tip = { 0.7f, 0.08f, 0.1f }; style.Root = { 0.25f, 0.02f, 0.03f };
			grows = [](const glm::vec3& d) { return OnScalp(d) && std::abs(d.x) < 0.2f; };
			flow = [](const glm::vec3& d, const glm::vec3&) { return glm::vec3(0.0f, d.y + 0.35f, d.z); };
		}
		else if (name == "Afro") {
			style.Length = 0.11f * scale; style.Count = 3600; style.Children = 3; style.Width *= 1.2f; style.ChildRadius = 0.012f * scale; style.Curl = 0.09f; style.CurlTurns = 6.0f; style.Segments = 22; style.Frizz = 0.5f; style.Spread = 20.0f; style.Clump = 0.1f; gravity = 0.0f;
			flow = [](const glm::vec3&, const glm::vec3& n) { return n; };
		}
		else if (name == "Beard") {
			style.Length = 0.045f * scale; style.Count = 3500; style.Children = 2; style.Curl = 0.04f; style.CurlTurns = 2.0f; style.Segments = 9; style.Frizz = 0.2f; gravity = 0.5f; gel = 0.4f;
			grows = [](const glm::vec3& d) { return d.z > 0.05f && d.y < glm::mix(0.0f, -0.35f, Smooth(0.15f, 0.7f, d.z)) && d.y > -0.9f && !(d.y > -0.5f && std::abs(d.x) < 0.2f); };
			flow = [](const glm::vec3&, const glm::vec3& n) { return n * 0.7f + glm::vec3(0, -1, 0); };
		}
		const bool tied = std::string_view("Ponytail Pigtails Braid Twin Braids Bun").find(name) != std::string_view::npos && !name.empty();
		if (tied) {
			// (many steps along each one: fewer and thicker, for the same look)
			const bool woven = name != "Ponytail" && name != "Pigtails";
			style.Count = woven ? 2200 : 3000; style.Children = woven ? 2 : 3; style.Width *= woven ? 1.8f : 1.25f;
			flow = back; style.LengthVary = 0.25f;
		}
		if (name == "Dreadlocks") { style.Locks = 90; style.LockIs = Weave::Dreadlock; style.LockWidth = 0.0055f * scale; style.LockTurns = 3.0f; style.LockTip = 0.75f; style.LockFuzz = 0.35f; style.Count = 4200; style.Children = 2; style.Length = 0.36f * scale; style.Root = { 0.05f, 0.03f, 0.02f }; style.Tip = { 0.2f, 0.12f, 0.06f }; style.Roughness = 0.7f; }
		else if (name == "Box Braids") { style.Locks = 130; style.LockIs = Weave::Braid; style.LockWidth = 0.0048f * scale; style.LockTurns = 34.0f; style.LockTip = 0.6f; style.LockFuzz = 0.08f; style.Count = 2600; style.Width *= 1.3f; style.Children = 1; style.Length = 0.45f * scale; style.Root = style.Tip = { 0.035f, 0.025f, 0.02f }; }
		else if (name == "Rope Twists") { style.Locks = 110; style.LockIs = Weave::Twist; style.LockWidth = 0.005f * scale; style.LockTurns = 14.0f; style.LockTip = 0.6f; style.LockFuzz = 0.08f; style.Count = 2600; style.Width *= 1.3f; style.Children = 1; style.Length = 0.34f * scale; style.Root = { 0.05f, 0.03f, 0.02f }; style.Tip = { 0.15f, 0.08f, 0.04f }; }

		// The guides
		auto groom = std::make_shared<HairGroom>();
		// (a body is much more than its head: as many over it as on a head alone)
		HairSkin top;
		top.Positions = skin.Positions; top.Normals = skin.Normals; top.Meter = skin.Meter;
		for (size_t i = 0; i + 2 < skin.Indices.size(); i += 3) {
			const glm::vec3 middle = (skin.Positions[skin.Indices[i]] + skin.Positions[skin.Indices[i + 1]] + skin.Positions[skin.Indices[i + 2]]) / 3.0f;
			if (glm::distance(middle, ball.Center) < ball.Radius * 2.2f && middle.y > ball.Center.y - ball.Radius * 1.6f) top.Indices.insert(top.Indices.end(), { skin.Indices[i], skin.Indices[i + 1], skin.Indices[i + 2] });
		}
		const HairSeats places = SeatsOf(top.Indices.empty() ? skin : top, name == "Mohawk" || name == "Beard" ? 1600 : 700);
		for (size_t i = 0; i < places.Places.size(); i++) {
			const glm::vec3 side = head.Side(places.Places[i]);
			if (!head.Near(places.Places[i]) || !grows(side)) continue;
			HairGuide guide;
			guide.Root = places.Places[i];
			guide.Normal = places.Normals[i];
			guide.Length = glm::clamp(length(side), 0.02f, 5.0f);
			guide.Gel = gel;
			Drape(guide, ball, flow(side, guide.Normal), style.Length * guide.Length, meter, gravity);
			groom->Guides.push_back(guide);
		}
		groom->Reach = places.Apart * 1.05f;

		const auto tie = [&](const glm::vec3& side, const glm::vec3& out, float long_, Weave is, const std::function<bool(const glm::vec3&)>& takes) {
			groom->Ties.push_back(MakeTie(ball, meter, head.On(side, is == Weave::Bun ? 1.02f : 1.1f), out, long_ * scale, is));
			for (HairGuide& guide : groom->Guides) if (takes(head.Side(guide.Root))) guide.Tie = static_cast<uint8_t>(groom->Ties.size());
		};
		const auto all = [](const glm::vec3&) { return true; };
		const auto left = [](const glm::vec3& d) { return d.x < 0.0f; };
		const auto right = [](const glm::vec3& d) { return d.x >= 0.0f; };
		if (name == "Ponytail") tie({ 0, 0.45f, -0.9f }, { 0, 0.55f, -0.85f }, 0.42f, Weave::Loose, all);
		else if (name == "Braid") tie({ 0, -0.25f, -0.95f }, { 0, -0.1f, -1.0f }, 0.5f, Weave::Braid, all);
		else if (name == "Bun") tie({ 0, 0.55f, -0.85f }, { 0, 0.5f, -0.85f }, 0.1f, Weave::Bun, all);
		else if (name == "Pigtails" || name == "Twin Braids") {
			const bool braids = name == "Twin Braids";
			const Weave is = braids ? Weave::Braid : Weave::Loose;
			const float y = braids ? -0.3f : 0.3f, z = braids ? -0.1f : -0.35f;
			tie({ -0.95f, y, z }, { -0.9f, braids ? -0.2f : 0.35f, z }, braids ? 0.42f : 0.34f, is, left);
			tie({ 0.95f, y, z }, { 0.9f, braids ? -0.2f : 0.35f, z }, braids ? 0.42f : 0.34f, is, right);
		}
		style.Groom = std::move(groom);
		return made;
	}

}
