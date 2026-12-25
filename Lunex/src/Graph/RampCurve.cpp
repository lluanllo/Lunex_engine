#include "stpch.h"
#include "RampCurve.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace Lunex::Graph {

	std::vector<CurvePoint> ParseCurve(const std::string& text) {
		std::vector<CurvePoint> points;
		std::stringstream ss(text);
		std::string item;
		while (std::getline(ss, item, ';')) {
			const size_t comma = item.find(',');
			if (comma == std::string::npos) continue;
			CurvePoint pt;
			pt.X = static_cast<float>(std::atof(item.substr(0, comma).c_str()));
			pt.Y = static_cast<float>(std::atof(item.substr(comma + 1).c_str()));
			points.push_back(pt);
		}
		std::sort(points.begin(), points.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.X < b.X; });
		if (points.empty()) points = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
		if (points.size() == 1) points.push_back({ points[0].X + 1.0f, points[0].Y });
		return points;
	}

	std::string WriteCurve(const std::vector<CurvePoint>& points) {
		std::ostringstream ss;
		for (size_t i = 0; i < points.size(); i++) {
			if (i) ss << ';';
			ss << points[i].X << ',' << points[i].Y;
		}
		return ss.str();
	}

	std::vector<float> CurveTangents(const std::vector<CurvePoint>& p) {
		const size_t n = p.size();
		std::vector<float> m(n, 0.0f);
		if (n < 2) return m;
		std::vector<float> d(n - 1);
		for (size_t i = 0; i + 1 < n; i++) d[i] = (p[i + 1].Y - p[i].Y) / std::max(p[i + 1].X - p[i].X, 1e-6f);
		m[0] = d[0];
		m[n - 1] = d[n - 2];
		for (size_t i = 1; i + 1 < n; i++) m[i] = (d[i - 1] * d[i] <= 0.0f) ? 0.0f : (d[i - 1] + d[i]) * 0.5f;
		// Fritsch-Carlson: no overshoot
		for (size_t i = 0; i + 1 < n; i++) {
			if (std::abs(d[i]) < 1e-7f) { m[i] = m[i + 1] = 0.0f; continue; }
			const float a = m[i] / d[i], b = m[i + 1] / d[i], h = a * a + b * b;
			if (h > 9.0f) { const float t = 3.0f / std::sqrt(h); m[i] = t * a * d[i]; m[i + 1] = t * b * d[i]; }
		}
		return m;
	}

	float EvaluateCurve(const std::vector<CurvePoint>& p, float x) {
		if (p.empty()) return x;
		if (x <= p.front().X) return p.front().Y;
		if (x >= p.back().X) return p.back().Y;
		const std::vector<float> m = CurveTangents(p);
		for (size_t i = 0; i + 1 < p.size(); i++) {
			if (x > p[i + 1].X) continue;
			const float h = std::max(p[i + 1].X - p[i].X, 1e-6f), t = (x - p[i].X) / h;
			const float t2 = t * t, t3 = t2 * t;
			return (2 * t3 - 3 * t2 + 1) * p[i].Y + (t3 - 2 * t2 + t) * h * m[i] + (-2 * t3 + 3 * t2) * p[i + 1].Y + (t3 - t2) * h * m[i + 1];
		}
		return p.back().Y;
	}

	std::vector<RampStop> ParseRamp(const std::string& text) {
		std::vector<RampStop> stops;
		std::stringstream ss(text);
		std::string item;
		while (std::getline(ss, item, ';')) {
			RampStop s;
			if (std::sscanf(item.c_str(), "%f:%f,%f,%f,%f", &s.Position, &s.Color.r, &s.Color.g, &s.Color.b, &s.Color.a) == 5)
				stops.push_back(s);
		}
		if (stops.empty()) stops = { { 0.0f, glm::vec4(0, 0, 0, 1) }, { 1.0f, glm::vec4(1.0f) } };
		std::sort(stops.begin(), stops.end(), [](const RampStop& a, const RampStop& b) { return a.Position < b.Position; });
		return stops;
	}

	std::string WriteRamp(const std::vector<RampStop>& stops) {
		std::string out;
		char buf[96];
		for (const auto& s : stops) {
			snprintf(buf, sizeof(buf), "%s%.4f:%.4f,%.4f,%.4f,%.4f", out.empty() ? "" : ";", s.Position, s.Color.r, s.Color.g, s.Color.b, s.Color.a);
			out += buf;
		}
		return out;
	}

	glm::vec4 EvaluateRamp(const std::vector<RampStop>& stops, const std::string& interpolation, float x) {
		x = std::clamp(x, 0.0f, 1.0f);
		if (stops.empty()) return glm::vec4(x, x, x, 1.0f);
		glm::vec4 color = stops.front().Color;
		for (size_t i = 1; i < stops.size(); i++) {
			float w;
			if (interpolation == "Constant") w = x >= stops[i].Position ? 1.0f : 0.0f;
			else {
				w = std::clamp((x - stops[i - 1].Position) / std::max(stops[i].Position - stops[i - 1].Position, 1e-5f), 0.0f, 1.0f);
				if (interpolation == "Ease") w = w * w * (3.0f - 2.0f * w);
			}
			color = glm::mix(color, stops[i].Color, w);
		}
		return color;
	}

}
