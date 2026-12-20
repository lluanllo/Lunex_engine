#include "stpch.h"
#include "DebugDraw.h"

#include <imgui.h>

#include <cmath>
#include <vector>

namespace Lunex::DebugDraw {

	namespace {
		struct LineItem { glm::vec3 A, B; ImU32 Color; float Left; };
		struct PointItem { glm::vec3 At; ImU32 Color; float Left, Pixels; };
		struct TextItem { glm::vec3 At; std::string Text; ImU32 Color; float Left; };

		constexpr size_t kMaxLines = 60000;   // (a script that forgets to stop)
		std::vector<LineItem> s_Lines;
		std::vector<PointItem> s_Points;
		std::vector<TextItem> s_Texts;
		bool s_Enabled = true;

		ImU32 Color(const glm::vec3& c) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, 0.95f)); }

		void Circle(const glm::vec3& c, const glm::vec3& u, const glm::vec3& v, float from, float to, const glm::vec3& color, float seconds) {
			const int steps = std::max(4, static_cast<int>(28.0f * (to - from) / 6.2832f));
			glm::vec3 last = c + u * std::cos(from) + v * std::sin(from);
			for (int i = 1; i <= steps; i++) {
				const float a = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
				const glm::vec3 p = c + u * std::cos(a) + v * std::sin(a);
				Line(last, p, color, seconds);
				last = p;
			}
		}

		template<typename Item>
		void Age(std::vector<Item>& items, float dt) {
			if (dt <= 0.0f) return;
			std::erase_if(items, [dt](Item& i) { i.Left -= dt; return i.Left <= 0.0f; });
		}
	}

	void SetEnabled(bool enabled) { s_Enabled = enabled; if (!enabled) Clear(); }
	bool IsEnabled() { return s_Enabled; }
	void Clear() { s_Lines.clear(); s_Points.clear(); s_Texts.clear(); }

	void Line(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color, float seconds) {
		if (s_Enabled && s_Lines.size() < kMaxLines) s_Lines.push_back({ a, b, Color(color), seconds });
	}

	void Point(const glm::vec3& at, const glm::vec3& color, float seconds, float pixels) {
		if (s_Enabled && s_Points.size() < kMaxLines) s_Points.push_back({ at, Color(color), seconds, pixels });
	}

	void Text(const glm::vec3& at, const std::string& text, const glm::vec3& color, float seconds) {
		if (s_Enabled && s_Texts.size() < 2000) s_Texts.push_back({ at, text, Color(color), seconds });
	}

	void Arrow(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color, float seconds) {
		Line(a, b, color, seconds);
		const glm::vec3 d = b - a;
		const float length = glm::length(d);
		if (length < 1e-5f) return;
		const glm::vec3 n = d / length, side = glm::normalize(glm::cross(n, std::abs(n.y) < 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0))), up = glm::cross(side, n);
		const float head = std::min(length * 0.2f, 0.25f);
		for (const glm::vec3& s : { side, -side, up, -up }) Line(b, b - n * head + s * (head * 0.4f), color, seconds);
	}

	void Sphere(const glm::vec3& c, float r, const glm::vec3& color, float seconds) {
		Circle(c, { r, 0, 0 }, { 0, r, 0 }, 0.0f, 6.2832f, color, seconds);
		Circle(c, { r, 0, 0 }, { 0, 0, r }, 0.0f, 6.2832f, color, seconds);
		Circle(c, { 0, r, 0 }, { 0, 0, r }, 0.0f, 6.2832f, color, seconds);
	}

	void Box(const glm::vec3& center, const glm::vec3& half, const glm::quat& rotation, const glm::vec3& color, float seconds) {
		glm::vec3 p[8];
		for (int i = 0; i < 8; i++) p[i] = center + rotation * (half * glm::vec3(i & 1 ? 1.0f : -1.0f, i & 2 ? 1.0f : -1.0f, i & 4 ? 1.0f : -1.0f));
		for (int i = 0; i < 8; i++) for (int axis = 1; axis < 8; axis <<= 1) if (!(i & axis)) Line(p[i], p[i | axis], color, seconds);
	}

	void Capsule(const glm::vec3& center, float radius, float height, const glm::quat& rotation, const glm::vec3& color, float seconds) {
		const glm::vec3 x = rotation * glm::vec3(radius, 0, 0), y = rotation * glm::vec3(0, radius, 0), z = rotation * glm::vec3(0, 0, radius);
		const glm::vec3 middle = rotation * glm::vec3(0.0f, std::max(height * 0.5f - radius, 0.0f), 0.0f);
		for (const float s : { 1.0f, -1.0f }) {
			const glm::vec3 c = center + middle * s;
			Circle(c, x, z, 0.0f, 6.2832f, color, seconds);
			Circle(c, x, y * s, 0.0f, 3.1416f, color, seconds);
			Circle(c, z, y * s, 0.0f, 3.1416f, color, seconds);
		}
		for (const glm::vec3& side : { x, -x, z, -z }) Line(center + middle + side, center - middle + side, color, seconds);
	}

	void Render(ImDrawList* dl, const glm::mat4& viewProjection, const glm::vec2& min, const glm::vec2& size, float dt) {
		if (dl && size.x >= 1.0f && size.y >= 1.0f && (!s_Lines.empty() || !s_Points.empty() || !s_Texts.empty())) {
			constexpr float kNear = 0.01f;
			const auto screen = [&](const glm::vec4& c) { return ImVec2(min.x + (c.x / c.w * 0.5f + 0.5f) * size.x, min.y + (0.5f - c.y / c.w * 0.5f) * size.y); };
			dl->PushClipRect({ min.x, min.y }, { min.x + size.x, min.y + size.y }, true);
			for (const LineItem& l : s_Lines) {
				glm::vec4 a = viewProjection * glm::vec4(l.A, 1.0f), b = viewProjection * glm::vec4(l.B, 1.0f);
				if (a.w < kNear && b.w < kNear) continue;
				// (the part in front of the camera)
				if (a.w < kNear) a = glm::mix(a, b, (kNear - a.w) / (b.w - a.w));
				else if (b.w < kNear) b = glm::mix(b, a, (kNear - b.w) / (a.w - b.w));
				dl->AddLine(screen(a), screen(b), l.Color, 1.5f);
			}
			for (const PointItem& p : s_Points) {
				const glm::vec4 c = viewProjection * glm::vec4(p.At, 1.0f);
				if (c.w >= kNear) dl->AddCircleFilled(screen(c), p.Pixels * 0.5f, p.Color);
			}
			for (const TextItem& t : s_Texts) {
				const glm::vec4 c = viewProjection * glm::vec4(t.At, 1.0f);
				if (c.w < kNear) continue;
				ImVec2 at = screen(c);
				const ImVec2 wide = ImGui::CalcTextSize(t.Text.c_str());
				at = { std::floor(at.x - wide.x * 0.5f), std::floor(at.y - wide.y * 0.5f) };
				dl->AddText({ at.x + 1.0f, at.y + 1.0f }, IM_COL32(0, 0, 0, 200), t.Text.c_str());
				dl->AddText(at, t.Color, t.Text.c_str());
			}
			dl->PopClipRect();
		}
		Age(s_Lines, dt);
		Age(s_Points, dt);
		Age(s_Texts, dt);
	}

}
