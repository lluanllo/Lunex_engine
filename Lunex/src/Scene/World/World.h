#pragma once

/**
 * @file World.h
 * @brief The world of the open scene: a node graph (WorldNodes) that says what the sky shows
 * and the light it gives, like Blender's World.
 *
 * The graph is evaluated into a WorldDescription (sky color or HDRI, strength, rotation...)
 * and handed to the sky renderer. Saved with the scene; scenes saved before the graph existed
 * get one built from their old sky settings.
 */

#include "Graph/NodeGraph.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>

namespace YAML { class Emitter; class Node; }

namespace Lunex {

	struct WorldDescription {
		std::string HDRIPath;                 // empty: the color is the sky
		glm::vec3 Color{ 0.05f };
		float Strength = 1.0f;
		float Rotation = 0.0f;                // degrees
		float Blur = 0.0f;
		glm::vec3 Tint{ 1.0f };

		// What fills the space between the camera and the surfaces (World Volume)
		struct Medium {
			bool Enabled = false;
			glm::vec3 Scattering{ 0.0f };   // per unit length (color x density)
			glm::vec3 Absorption{ 0.0f };   // per unit length (absorption x density)
			glm::vec3 Emission{ 0.0f };     // radiance per unit length
			float Anisotropy = 0.0f;        // Henyey-Greenstein g: > 0 forward (shafts toward the sun)
			float Height = 0.0f;            // full density below it
			float Falloff = 0.0f;           // e-folds per unit above Height (0 = the same everywhere)
			float Distance = 300.0f;        // how far it goes from the camera (the sky is this far)
		} Volume;
	};

	class World {
	public:
		static World& Get();

		const std::shared_ptr<Graph::NodeGraph>& GetGraph() const { return m_Graph; }
		// Sky drawn behind the scene (the light it gives stays)
		bool IsEnabled() const { return m_Enabled; }
		void SetEnabled(bool enabled);

		// Output <- Background(color): a dark grey world
		void Reset();
		// What the graph says now (defaults when it is incomplete)
		WorldDescription Evaluate() const;
		// The description applied last (what the renderers draw)
		const WorldDescription& GetDescription() const { return m_Description; }
		// Sends the description to the sky renderer when the graph changed since the last time
		void ApplyIfChanged();
		void Apply();

		// The node of the graph that feeds the Surface of the output (normally a Background)
		Graph::Node* FindBackground();
		// The World Volume feeding the Volume of the output, or null
		Graph::Node* FindVolume();
		// Puts a World Volume into the Volume of the output (when there is none); false removes it
		void SetVolumeEnabled(bool enabled);
		// Environment Texture feeding the Background color, or null
		Graph::Node* FindEnvironmentTexture();
		// Puts an Environment Texture with `path` into the Background color (adds the nodes it needs)
		void SetHDRI(const std::string& path);
		// Back to a plain color background
		void ClearHDRI();

		void Serialize(YAML::Emitter& out) const;
		bool Deserialize(const YAML::Node& node);
		// Scenes of the old format: a graph made from their sky settings
		void FromSkyboxSettings(bool enabled, const std::string& hdri, const glm::vec3& color, float intensity,
			float rotation, const glm::vec3& tint, float blur);

	private:
		World();
		Graph::Node* EnsureBackground();

		std::shared_ptr<Graph::NodeGraph> m_Graph;
		bool m_Enabled = true;
		uint64_t m_AppliedVersion = 0;
		std::string m_AppliedHDRI;
		WorldDescription m_Description;
	};

}
