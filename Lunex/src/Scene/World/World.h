#pragma once

/**
 * @file World.h
 * @brief The world of the open scene: a node graph (WorldNodes) that says what the sky shows
 * and the light it gives, like Blender's World.
 *
 * The graph is a material graph with a World Output (WorldNodeTypes): every shading node works in
 * it. An HDRI file straight into the Background goes to the sky renderer as a file (it turns and
 * scales it); anything else is compiled and handed to WorldSky, which the renderer bakes into its
 * environment, with its average light as the plain background color where nothing bakes (OpenGL).
 * The medium of its Volume goes to WorldVolume, its Clouds to WorldClouds, and the sun, the moon and the stars
 * of a Day Night Sky to WorldDaySky (WorldDay.cpp). Saved with the scene; scenes saved before the
 * graph existed get one built from their old sky settings.
 */

#include "Graph/NodeGraph.h"
#include "Renderer/Sky/SkyState.h"
#include "Renderer/VolumeMedium.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <string>

namespace YAML { class Emitter; class Node; }

namespace Lunex {

	namespace MaterialGraph { class GraphRuntime; }

	struct WorldDescription {
		std::string HDRIPath;                 // an HDRI file straight into the Background; empty: the graph is baked (Color = its average light)
		glm::vec3 Color{ 0.05f };
		float Strength = 1.0f;
		float Rotation = 0.0f;                // degrees
		float Blur = 0.0f;
		glm::vec3 Tint{ 1.0f };

		VolumeMedium Volume;                  // what fills the space between the camera and the surfaces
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
		// The inputs of the World Volume feeding the output (none: clear air)
		std::optional<FogParams> EvaluateFog() const;
		// Sends the description to the sky renderer when the graph changed since the last time
		void ApplyIfChanged();
		void Apply();
		// The file of an image has changed, and its texture (TextureLibrary) already has what it has now: the sky that shows
		// it is made again. False when it does not
		bool ReloadImage(const std::string& path);

		// ---- Day and night (WorldDay.cpp) ----
		// The Day Night Sky feeding the Color of the Background, or null
		Graph::Node* FindDaySky();
		const Graph::Node* FindDaySky() const { return const_cast<World*>(this)->FindDaySky(); }
		// Puts one there, or a plain color back
		void SetDaySkyEnabled(bool enabled);
		std::optional<DaySkySettings> EvaluateDaySky() const;
		// The hour shown now: Time of the node, plus what passed while the game runs
		float GetTimeOfDay() const;
		// A running game moves the time without touching the graph (ResetTime takes it back)
		void SetTimeOfDay(float hour);
		float GetDayLength() const;             // minutes a day lasts, 0: it stands still
		void SetDayLength(float minutes);
		void ResetTime();
		// Time of a scene that runs: the hour and the wind of the clouds go on
		void Advance(float seconds);

		// The Volumetric Clouds feeding the Clouds of the output, or null
		Graph::Node* FindClouds();
		void SetCloudsEnabled(bool enabled);
		std::optional<CloudParams> EvaluateClouds() const;
		// ---- The map that says where the clouds are (WorldCloudMap.cpp): an image of the project, or painted ----
		std::string GetCloudMapPath() const;     // as the node keeps it; empty: none
		void SetCloudMapPath(const std::string& path);
		// A new file where nothing is painted, and the clouds with it
		bool CreateCloudMap(const std::string& path);
		// What the sky shows from now on, before it is written to its file
		void PaintCloudMap(std::shared_ptr<const CloudMap> map);
		bool SaveCloudMap();

		// The sky of a new scene: day and night, with clouds
		void SetStarterSky();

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

		~World();

	private:
		World();
		Graph::Node* EnsureBackground();
		// The graph compiled for the renderer to bake (WorldSky)
		void PublishSky();
		// The graph with the inputs of its Day Night Sky filled for the hour (the same graph without one); sets WorldDaySky
		const Graph::NodeGraph& SolveDaySky();
		// The node feeding an input of the World Output when it is of this type
		Graph::Node* FindInto(const char* input, const char* type);
		void SetInto(const char* input, const char* type, const char* output, bool enabled, float down);

		std::shared_ptr<Graph::NodeGraph> m_Graph;
		bool m_Enabled = true;
		uint64_t m_AppliedVersion = 0;
		std::unique_ptr<Graph::NodeGraph> m_Solved;      // copy whose Day Night Sky has its hidden inputs filled
		uint64_t m_SolvedVersion = 0;
		glm::vec3 m_BakedSun{ 0.0f };                    // where the sun was in the last sky sent to bake
		float m_HoursPassed = 0.0f;
		std::optional<float> m_DayLength;                // the game's, instead of the node's
		// Reads the file of the clouds' map when it is another one (or `again`). False when what it holds is already there
		bool LoadCloudMap(bool again);

		std::string m_AppliedHDRI, m_CloudMapPath;
		std::shared_ptr<const CloudMap> m_CloudMapFile;   // as its file was last read or written
		std::unique_ptr<MaterialGraph::GraphRuntime> m_SkyRuntime;
	};

}
