#pragma once

/**
 * @file MotionHistory.h
 * @brief Last frame's camera and mesh transforms of one view: what the motion vectors of the
 * G-buffer (and the camera-only ones of the motion blur) are measured against.
 */

#include "Renderer/TransformHistory.h"
#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Lunex::VulkanScene {

	class MotionHistory {
	public:
		// Starts a frame of the view; returns last frame's view-projection (this one on the first
		// frame, and always when `track` is false: offscreen previews share their slots)
		glm::mat4 BeginFrame(const glm::mat4& viewProj, bool track);

		// Gives every draw that moved since last frame its previous model matrix: appended to
		// `matrices` (the bones buffer), indexed by DrawItem::PrevModel. Draws are matched by
		// entity and order within it, so call it before sorting. Skinned draws get last frame's
		// bone matrices too (DrawItem::PrevBones), so the animation itself has motion vectors
		void AssignPreviousModels(std::vector<DrawItem>& draws, std::vector<glm::mat4>& matrices);

	private:
		bool m_Track = false;
		bool m_HasCamera = false;
		glm::mat4 m_ViewProj{ 1.0f };
		TransformHistory m_Models;
		std::unordered_map<int, std::vector<glm::mat4>> m_PreviousBones, m_CurrentBones;   // by entity
	};

}
