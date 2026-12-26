// Breaking a mesh into pieces (Geometry/Operations/MeshFracture): nothing is lost, everything is closed
#include "../Suite.h"
#include "Geometry/Operations/MeshFracture.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>
#include <tuple>

namespace Suite_Fracture {

	using namespace Lunex;
	using namespace Lunex::Geo;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }

	static void Quad(FracturePart& part, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d) {
		const uint32_t first = static_cast<uint32_t>(part.Vertices.size());
		const glm::vec3 n = glm::normalize(glm::cross(b - a, c - a));
		for (const glm::vec3& p : { a, b, c, d }) { Vertex v{}; v.Position = p; v.Normal = n; v.Color = glm::vec4(1.0f); part.Vertices.push_back(v); }
		part.Indices.insert(part.Indices.end(), { first, first + 1, first + 2, first, first + 2, first + 3 });
	}
	static void Box(FracturePart& p, const glm::vec3& lo, const glm::vec3& hi, bool inwards = false) {
		const auto at = [&](int x, int y, int z) { return glm::vec3(x ? hi.x : lo.x, y ? hi.y : lo.y, z ? hi.z : lo.z); };
		const auto quad = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d) { if (inwards) Quad(p, d, c, b, a); else Quad(p, a, b, c, d); };
		quad(at(0, 0, 1), at(1, 0, 1), at(1, 1, 1), at(0, 1, 1));
		quad(at(1, 0, 0), at(0, 0, 0), at(0, 1, 0), at(1, 1, 0));
		quad(at(1, 0, 1), at(1, 0, 0), at(1, 1, 0), at(1, 1, 1));
		quad(at(0, 0, 0), at(0, 0, 1), at(0, 1, 1), at(0, 1, 0));
		quad(at(0, 1, 1), at(1, 1, 1), at(1, 1, 0), at(0, 1, 0));
		quad(at(0, 0, 0), at(1, 0, 0), at(1, 0, 1), at(0, 0, 1));
	}
	// A wall with a window through it, as one closed mesh: a cut across it has a hole or two pieces
	static void Frame(FracturePart& p) {
		const float z0 = -0.2f, z1 = 0.2f;
		const glm::vec2 o[4] = { { -2, 0 }, { 2, 0 }, { 2, 3 }, { -2, 3 } }, i[4] = { { -0.7f, 1 }, { 0.7f, 1 }, { 0.7f, 2.2f }, { -0.7f, 2.2f } };
		for (int k = 0; k < 4; k++) {
			const int n = (k + 1) % 4;
			Quad(p, { o[k], z1 }, { o[n], z1 }, { i[n], z1 }, { i[k], z1 });
			Quad(p, { i[k], z0 }, { i[n], z0 }, { o[n], z0 }, { o[k], z0 });
			Quad(p, { o[k], z0 }, { o[n], z0 }, { o[n], z1 }, { o[k], z1 });
			Quad(p, { i[k], z1 }, { i[n], z1 }, { i[n], z0 }, { i[k], z0 });
		}
	}
	static void Ball(FracturePart& p, int rings, int around, float radius) {
		const auto at = [&](int r, int a) {
			const float t = 3.14159265f * r / rings, f = 6.2831853f * (a % around) / around;
			return glm::vec3(std::sin(t) * std::cos(f), std::cos(t), std::sin(t) * std::sin(f)) * radius;
		};
		const auto triangle = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
			const uint32_t first = static_cast<uint32_t>(p.Vertices.size());
			for (const glm::vec3& q : { a, b, c }) { Vertex v{}; v.Position = q; v.Normal = glm::normalize(q); p.Vertices.push_back(v); }
			p.Indices.insert(p.Indices.end(), { first, first + 1, first + 2 });
		};
		for (int r = 0; r < rings; r++) for (int a = 0; a < around; a++) {
			if (r > 0) triangle(at(r, a), at(r, a + 1), at(r + 1, a));
			if (r + 1 < rings) triangle(at(r, a + 1), at(r + 1, a + 1), at(r + 1, a));
		}
	}

	static float TotalVolume(const FractureResult& r) { float v = 0.0f; for (const auto& p : r.Pieces) v += p.Volume; return v; }
	// The faces of a closed piece, each with its direction, add up to nothing
	static float Gap(const FracturePiece& piece) {
		glm::vec3 sum(0.0f);
		float area = 0.0f;
		for (const auto& part : piece.Parts)
			for (size_t i = 0; i + 2 < part.Indices.size(); i += 3) {
				const glm::vec3 c = glm::cross(part.Vertices[part.Indices[i + 1]].Position - part.Vertices[part.Indices[i]].Position, part.Vertices[part.Indices[i + 2]].Position - part.Vertices[part.Indices[i]].Position);
				sum += c;
				area += glm::length(c);
			}
		return area > 0.0f ? glm::length(sum) / area : 1.0f;
	}
	static float WorstGap(const FractureResult& r) { float worst = 0.0f; for (const auto& p : r.Pieces) worst = std::max(worst, Gap(p)); return worst; }
	static bool Connected(const FractureResult& r) {
		std::vector<int> parent(r.Pieces.size());
		std::iota(parent.begin(), parent.end(), 0);
		const auto of = [&](int i) { while (parent[i] != i) i = parent[i]; return i; };
		for (const auto& l : r.Links) parent[of(l.A)] = of(l.B);
		for (size_t i = 1; i < parent.size(); i++) if (of(static_cast<int>(i)) != of(0)) return false;
		return !r.Pieces.empty();
	}
	static bool FacesLookOut(const FractureResult& r) {
		for (const auto& piece : r.Pieces)
			for (const auto& part : piece.Parts)
				for (size_t i = 0; i + 2 < part.Indices.size(); i += 3) {
					const Vertex &a = part.Vertices[part.Indices[i]], &b = part.Vertices[part.Indices[i + 1]], &c = part.Vertices[part.Indices[i + 2]];
					const glm::vec3 n = glm::cross(b.Position - a.Position, c.Position - a.Position);
					if (glm::length(n) > 1e-5f && glm::dot(glm::normalize(n), a.Normal) < 0.5f) return false;
				}
		return true;
	}

	static void Whole(const char* name, const std::vector<FracturePart>& parts, float volume, FractureSettings settings, bool connected = true, float tolerance = 0.002f) {
		const auto start = std::chrono::steady_clock::now();
		const FractureResult r = Fracture(parts, settings);
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		const float got = TotalVolume(r), gap = WorstGap(r);
		printf("  %s: %zu pieces, %zu links, volume %.4f of %.4f, worst gap %.5f, %.1f ms\n", name, r.Pieces.size(), r.Links.size(), got, volume, gap, ms);
		char what[200];
		snprintf(what, sizeof(what), "%s: closed", name); Check(r.Closed, what);
		snprintf(what, sizeof(what), "%s: the pieces add up to it", name); Check(std::abs(got - volume) < volume * tolerance, what);
		snprintf(what, sizeof(what), "%s: every piece is closed", name); Check(gap < 0.002f, what);
		snprintf(what, sizeof(what), "%s: faces look outside", name); Check(FacesLookOut(r), what);
		snprintf(what, sizeof(what), "%s: about as many as asked", name); Check(static_cast<int>(r.Pieces.size()) >= settings.Pieces * 9 / 10, what);
		if (connected) { snprintf(what, sizeof(what), "%s: they hold together", name); Check(Connected(r), what); }
	}

	static int Run() {
		FractureSettings even;
		{
			std::vector<FracturePart> box(1);
			Box(box[0], { -2, 0, -0.15f }, { 2, 3, 0.15f });
			Whole("wall", box, 4.0f * 3.0f * 0.3f, even);
			even.Pieces = 500;
			Whole("wall of 500", box, 4.0f * 3.0f * 0.3f, even);
			even.Pieces = 40;
			FractureSettings other = even;
			other.Shape = FractureSettings::Pattern::Clustered;
			Whole("clustered", box, 3.6f, other);
			other.Shape = FractureSettings::Pattern::Splinters;
			Whole("splinters", box, 3.6f, other);
			const FractureResult r = Fracture(box, other);
			glm::vec3 size(0.0f);
			for (const auto& p : r.Pieces) size += p.Max - p.Min;
			Check(size.x > size.y * 1.8f, "splinters are long along the longest side");

			const FractureResult a = Fracture(box, even), b = Fracture(box, even);
			bool same = a.Pieces.size() == b.Pieces.size() && a.Links.size() == b.Links.size();
			for (size_t i = 0; same && i < a.Pieces.size(); i++) same = a.Pieces[i].Center == b.Pieces[i].Center && a.Pieces[i].Volume == b.Pieces[i].Volume;
			Check(same, "the same settings give the same pieces");
			float area = 0.0f;
			for (const auto& p : a.Pieces) for (size_t i = 0; i + 2 < p.Parts[0].Indices.size(); i += 3)
				area += 0.5f * glm::length(glm::cross(p.Parts[0].Vertices[p.Parts[0].Indices[i + 1]].Position - p.Parts[0].Vertices[p.Parts[0].Indices[i]].Position, p.Parts[0].Vertices[p.Parts[0].Indices[i + 2]].Position - p.Parts[0].Vertices[p.Parts[0].Indices[i]].Position));
			Check(std::abs(area - (24.0f + 2.4f + 1.8f)) < 0.05f, "its surface is all there");
		}
		{
			std::vector<FracturePart> frame(1);
			Frame(frame[0]);
			even.Pieces = 60;
			Whole("wall with a window", frame, (12.0f - 1.4f * 1.2f) * 0.4f, even);
			even.Pieces = 5;   // cells larger than the window
			Whole("window in few pieces", frame, (12.0f - 1.4f * 1.2f) * 0.4f, even);
		}
		{
			std::vector<FracturePart> hollow(1);
			Box(hollow[0], glm::vec3(-1), glm::vec3(1));
			Box(hollow[0], glm::vec3(-0.6f), glm::vec3(0.6f), true);
			even.Pieces = 24;
			Whole("hollow box", hollow, 8.0f - 1.728f, even);
		}
		{
			// Four legs apart: pieces of different legs are never one
			std::vector<FracturePart> legs(1);
			for (int x = 0; x < 2; x++) for (int z = 0; z < 2; z++) Box(legs[0], { x * 2.0f, 0, z * 2.0f }, { x * 2.0f + 0.1f, 1, z * 2.0f + 0.1f });
			even.Pieces = 3;
			Whole("legs", legs, 0.04f, even, false);
			const FractureResult r = Fracture(legs, even);
			bool apart = true;
			for (const auto& p : r.Pieces) apart &= p.Max.x - p.Min.x < 0.2f && p.Max.z - p.Min.z < 0.2f;
			Check(apart, "a cell across two legs gives two pieces");
			Check(Fracture(legs, even, 3).Pieces.size() == 3, "never more than allowed");
		}
		{
			std::vector<FracturePart> ball(1);
			Ball(ball[0], 48, 96, 1.0f);   // 9000 triangles
			float volume = 0.0f;
			for (size_t i = 0; i + 2 < ball[0].Indices.size(); i += 3) volume += glm::dot(ball[0].Vertices[ball[0].Indices[i]].Position, glm::cross(ball[0].Vertices[ball[0].Indices[i + 1]].Position, ball[0].Vertices[ball[0].Indices[i + 2]].Position)) / 6.0f;
			even.Pieces = 100;
			Whole("ball", ball, volume, even);
			// Two materials: each piece keeps them apart
			std::vector<FracturePart> two = ball;
			two.push_back({});
			Box(two[1], { 3, 0, 0 }, { 4, 1, 1 });
			const FractureResult r = Fracture(two, even);
			Check(!r.Pieces.empty() && r.Pieces[0].Parts.size() == 3, "one part for each given, and the cut faces");
		}
		{
			std::vector<FracturePart> sheet(1);
			Quad(sheet[0], { -1, 0, -1 }, { -1, 0, 1 }, { 1, 0, 1 }, { 1, 0, -1 });
			even.Pieces = 10;
			const FractureResult r = Fracture(sheet, even);
			Check(!r.Closed, "a sheet is not closed");
			bool finite = !r.Pieces.empty();
			for (const auto& p : r.Pieces) finite &= std::isfinite(p.Volume) && p.Volume > 0.0f && std::isfinite(p.Center.x);
			Check(finite, "and still breaks into something");
			Check(Fracture({}, even).Pieces.empty(), "nothing gives nothing");
		}
		printf("Fracture: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Fracture", Run);
}
