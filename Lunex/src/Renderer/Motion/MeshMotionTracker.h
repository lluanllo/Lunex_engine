#pragma once

/**
 * @file MeshMotionTracker.h
 * @brief How the meshes of each view moved since that view's last frame: the meshes are recorded
 * while a view is drawn, then compared with what the same view drew last time (the OpenGL motion
 * blur reads it). Views are told apart by a key (their target), so previews drawn in between do
 * not break the history of the main view.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct MeshMove {
		int Entity = -1;
		glm::mat4 PreviousFromCurrent{ 1.0f };   // last frame's model * inverse(this frame's)
	};

	struct ViewMotion {
		bool HasHistory = false;                 // the view was drawn last frame (else nothing moved)
		glm::mat4 PreviousViewProjection{ 1.0f };
		std::vector<MeshMove> Moved;             // entities whose transform changed
	};

	class MeshMotionTracker {
	public:
		// Starts recording the meshes of a view
		void BeginView();
		// The first transform of an entity in the view counts; negative IDs (no entity) are ignored
		void Record(int entity, const glm::mat4& model);
		// Ends the view: what moved since its last frame; this frame becomes its history
		ViewMotion EndView(uint64_t viewKey, const glm::mat4& viewProjection);

	private:
		struct History {
			glm::mat4 ViewProjection{ 1.0f };
			std::unordered_map<int, glm::mat4> Models;
			uint64_t LastFrame = 0;
		};
		void ForgetOldViews();

		std::unordered_map<int, glm::mat4> m_Recording;
		std::unordered_map<uint64_t, History> m_Views;
		uint64_t m_Frame = 0;
	};

}
