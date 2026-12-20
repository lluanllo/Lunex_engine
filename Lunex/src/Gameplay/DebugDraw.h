#pragma once

/**
 * @file DebugDraw.h
 * @brief Lines, shapes and texts in the world to see what the game is doing: from scripts (draw),
 * blueprints and the engine. Drawn over the viewport of the editor while playing, and in a compiled
 * game only when it is started with --debug-draw.
 *
 * `seconds` 0 = this frame only. Colors are 0..1.
 */

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <string>

struct ImDrawList;

namespace Lunex::DebugDraw {

	void SetEnabled(bool enabled);
	bool IsEnabled();

	void Line(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color, float seconds = 0.0f);
	void Arrow(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color, float seconds = 0.0f);
	void Point(const glm::vec3& at, const glm::vec3& color, float seconds = 0.0f, float pixels = 7.0f);
	void Sphere(const glm::vec3& center, float radius, const glm::vec3& color, float seconds = 0.0f);
	void Box(const glm::vec3& center, const glm::vec3& half, const glm::quat& rotation, const glm::vec3& color, float seconds = 0.0f);
	// `height`: the whole capsule
	void Capsule(const glm::vec3& center, float radius, float height, const glm::quat& rotation, const glm::vec3& color, float seconds = 0.0f);
	void Text(const glm::vec3& at, const std::string& text, const glm::vec3& color, float seconds = 0.0f);

	void Clear();
	// Over a view of the scene; `dt` 0 keeps everything where it is (paused)
	void Render(ImDrawList* dl, const glm::mat4& viewProjection, const glm::vec2& min, const glm::vec2& size, float dt);

}
