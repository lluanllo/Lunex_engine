#pragma once

/**
 * @file ViewportProjection.h
 * @brief Conversions between the world and the pixels of the viewport (screen space of ImGui)
 */

#include <glm/glm.hpp>
#include <imgui.h>

#include <cmath>
#include <optional>

namespace Lunex {

	struct ViewportRect {
		glm::vec2 Min{ 0.0f }, Max{ 0.0f };

		glm::vec2 Size() const { return Max - Min; }
		bool Contains(const glm::vec2& p) const { return p.x >= Min.x && p.y >= Min.y && p.x < Max.x && p.y < Max.y; }
		bool IsValid() const { return Max.x > Min.x && Max.y > Min.y; }
	};

	class ViewportProjection {
	public:
		ViewportProjection() = default;
		ViewportProjection(const glm::mat4& view, const glm::mat4& projection, const ViewportRect& rect)
			: m_View(view), m_Projection(projection), m_ViewProjection(projection * view), m_Inverse(glm::inverse(projection * view)), m_Rect(rect) {}

		const glm::mat4& GetView() const { return m_View; }
		const glm::mat4& GetProjection() const { return m_Projection; }
		const ViewportRect& GetRect() const { return m_Rect; }
		bool IsOrthographic() const { return std::abs(m_Projection[3][3] - 1.0f) < 1e-4f; }

		// Pixel of a world point (nullopt behind the camera)
		std::optional<glm::vec2> WorldToScreen(const glm::vec3& world) const {
			const glm::vec4 clip = m_ViewProjection * glm::vec4(world, 1.0f);
			if (clip.w <= 1e-6f) return std::nullopt;
			const glm::vec2 ndc = glm::vec2(clip) / clip.w;
			const glm::vec2 size = m_Rect.Size();
			return glm::vec2(m_Rect.Min.x + (ndc.x * 0.5f + 0.5f) * size.x, m_Rect.Min.y + (0.5f - ndc.y * 0.5f) * size.y);
		}

		struct Ray { glm::vec3 Origin, Direction; };
		// World ray through a pixel
		Ray ScreenToRay(const glm::vec2& pixel) const {
			const glm::vec2 size = m_Rect.Size();
			const glm::vec2 ndc((pixel.x - m_Rect.Min.x) / size.x * 2.0f - 1.0f, 1.0f - (pixel.y - m_Rect.Min.y) / size.y * 2.0f);
			glm::vec4 a = m_Inverse * glm::vec4(ndc, -1.0f, 1.0f);
			glm::vec4 b = m_Inverse * glm::vec4(ndc, 1.0f, 1.0f);
			const glm::vec3 pa = glm::vec3(a) / a.w, pb = glm::vec3(b) / b.w;
			return { pa, glm::normalize(pb - pa) };
		}

		// Where a pixel's ray crosses the plane (point, normal); nullopt when parallel or behind
		std::optional<glm::vec3> ScreenToPlane(const glm::vec2& pixel, const glm::vec3& point, const glm::vec3& normal) const {
			const Ray ray = ScreenToRay(pixel);
			const float d = glm::dot(ray.Direction, normal);
			if (std::abs(d) < 1e-6f) return std::nullopt;
			const float t = glm::dot(point - ray.Origin, normal) / d;
			if (t < 0.0f) return std::nullopt;
			return ray.Origin + ray.Direction * t;
		}

		// Camera axes in world space
		glm::vec3 ViewForward() const { return -glm::normalize(glm::vec3(glm::inverse(m_View)[2])); }
		glm::vec3 ViewRight() const { return glm::normalize(glm::vec3(glm::inverse(m_View)[0])); }
		glm::vec3 ViewUp() const { return glm::normalize(glm::vec3(glm::inverse(m_View)[1])); }

	private:
		glm::mat4 m_View{ 1.0f }, m_Projection{ 1.0f }, m_ViewProjection{ 1.0f }, m_Inverse{ 1.0f };
		ViewportRect m_Rect;
	};

	inline ImVec2 ToImVec2(const glm::vec2& v) { return ImVec2(v.x, v.y); }
	inline glm::vec2 ToVec2(const ImVec2& v) { return glm::vec2(v.x, v.y); }

}
