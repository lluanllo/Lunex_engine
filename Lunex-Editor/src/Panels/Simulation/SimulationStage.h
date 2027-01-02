#pragma once

/**
 * @file SimulationStage.h
 * @brief A small scene of its own with one gas domain, a floor and a sun, and its picture. The graph is evaluated here
 * every frame (GasSystem is not used), so it can be the one being edited or a preset that has no file.
 */

#include "Core/Core.h"
#include "Graph/NodeGraph.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "../../Viewport/ViewportProjection.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Lunex {

	class Texture2D;

	class SimulationStage {
	public:
		struct Obstacle { bool On = false, Box = false; glm::vec3 Position{ 0.0f, 1.0f, 0.0f }; float Size = 0.6f; };

		SimulationStage();

		void SetGraph(std::shared_ptr<Graph::NodeGraph> graph);

		void Play() { m_Playing = true; m_RunTo = -1.0f; }
		void Pause() { m_Playing = false; m_RunTo = -1.0f; }
		void Stop() { Pause(); Restart(); }
		void Restart();
		void StepFrame() { Pause(); m_Step = true; }
		// Gas cannot go back: an earlier time starts again and runs up to it
		void RunTo(float seconds);

		bool IsPlaying() const { return m_Playing; }
		float RunningTo() const { return m_RunTo; }   // below 0: no
		float Time() const;
		glm::ivec2 Voxels() const;
		glm::vec3 BoxSize() const { return m_BoxSize; }
		const std::vector<std::pair<Graph::ID, std::string>>& Errors() const { return m_Errors; }

		void Update(float seconds);
		// Null until something was drawn
		Ref<Texture2D> Render(uint32_t width, uint32_t height);
		const Ref<Texture2D>& Picture() const { return m_Picture; }

		void Orbit(float yaw, float pitch);
		void Zoom(float steps);
		void Pan(float right, float up);   // share of the height of the view
		void ResetView() { m_Yaw = 0.5f; m_Pitch = 0.18f; m_Zoom = 1.0f; m_Pan = glm::vec3(0.0f); }
		ViewportProjection Projection(const ViewportRect& rect) const;

		float Speed = 1.0f;
		float SunAngle = 0.8f;             // radians about the vertical
		bool Sky = false;
		Obstacle Block;

	private:
		void Evaluate();
		void PlaceThings();
		glm::mat4 ViewMatrix() const;

		Ref<Scene> m_Scene;
		Entity m_Domain, m_Floor, m_Sun, m_Block;
		std::shared_ptr<Graph::NodeGraph> m_Graph;
		Ref<Texture2D> m_Picture;
		std::vector<std::pair<Graph::ID, std::string>> m_Errors;
		glm::vec3 m_BoxSize{ 4.0f };
		bool m_Playing = true, m_Step = false;
		float m_RunTo = -1.0f;
		float m_Yaw = 0.5f, m_Pitch = 0.18f, m_Zoom = 1.0f, m_Aspect = 1.0f;
		glm::vec3 m_Pan{ 0.0f };
	};

}
