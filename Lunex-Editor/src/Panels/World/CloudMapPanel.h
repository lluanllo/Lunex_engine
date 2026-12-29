#pragma once

/**
 * @file CloudMapPanel.h
 * @brief Where the volumetric clouds are, painted on the world seen from above (north up): more or fewer clouds, taller or
 * flatter ones, or back to what the settings say. The sky of the viewport changes while painting; each stroke is one step of undo and
 * writes the image of the map. Opened from Settings > World > Clouds.
 */

#include "Core/Core.h"
#include "Renderer/Sky/CloudWeather.h"

#include <memory>
#include <vector>

struct ImVec2;

namespace Lunex {

	class Texture2D;
	class World;

	class CloudMapPanel {
	public:
		CloudMapPanel() { s_Instance = this; }
		~CloudMapPanel() { if (s_Instance == this) s_Instance = nullptr; }

		// Makes a map for the open scene when it has none
		static void Open();
		void OnImGuiRender();

	private:
		enum class Brush { Clouds, Clear, Tall, Flat, Automatic };
		using Map = std::shared_ptr<const CloudMap>;

		void DrawTools(World& world);
		void DrawCanvas(World& world);
		void Paint(const glm::vec2& at, Brush brush, float seconds);
		void EndStroke();
		void Fill(uint8_t amount);
		void Commit(const Map& before, const Map& after, const char* name);
		// The picture of the canvas: the clouds there would be, some rows each frame
		void UpdatePicture();

		static constexpr int kPicture = 128;

		bool m_Open = false;
		int m_Focus = 0;
		Brush m_Brush = Brush::Clouds;
		float m_Radius = 0.12f;       // of the side of the map
		float m_Strength = 0.5f;
		glm::vec2 m_Last{ 0.0f };     // of the stroke
		Map m_Before;                 // the stroke began with this one
		bool m_Painting = false;

		Ref<Texture2D> m_Picture;
		std::vector<float> m_Noise;
		glm::vec4 m_NoiseOf{ 0.0f };  // seed, scale, center of what m_Noise holds
		glm::vec4 m_ShownOf{ 0.0f };  // map, coverage, size, type of the picture
		glm::vec2 m_NoiseDrift{ 0.0f };
		int m_Row = 0;                // of the noise, the next one

		static inline CloudMapPanel* s_Instance = nullptr;
	};

}
