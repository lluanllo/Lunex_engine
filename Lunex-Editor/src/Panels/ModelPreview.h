#pragma once

/**
 * @file ModelPreview.h
 * @brief A model in a box of the interface: turn it, move it and zoom with the mouse. Over it, its
 * size in meters and a person of 1.80 m next to it, to see at a glance if the scale is right.
 */

#include "Core/Core.h"

#include <glm/glm.hpp>
#include <imgui.h>

#include <vector>

namespace Lunex {

	class MaterialAsset;
	class MaterialPreviewRenderer;
	class Model;

	class ModelPreview {
	public:
		ModelPreview();
		~ModelPreview();

		// `materials`: one for each the submeshes of the model index (empty: plain gray)
		void SetModel(Ref<Model> model, std::vector<Ref<MaterialAsset>> materials);
		void Clear();
		bool HasModel() const { return m_Model != nullptr; }

		// `transform`: what is done to the model as its file has it. `useMaterials` false: plain gray
		void Draw(const glm::mat4& transform, const ImVec2& size, bool useMaterials);

	private:
		void HandleMouse(float distance);
		void DrawSize(ImDrawList* dl) const;
		void DrawPerson(ImDrawList* dl) const;
		bool Project(const glm::vec3& point, ImVec2& out) const;
		void Line(ImDrawList* dl, const glm::vec3& a, const glm::vec3& b, ImU32 color, float thickness) const;
		void Label(ImDrawList* dl, const glm::vec3& at, ImU32 color, const char* text) const;

	private:
		Scope<MaterialPreviewRenderer> m_Renderer;   // made the first time something is drawn
		Ref<MaterialAsset> m_Gray;
		Ref<Model> m_Model;
		std::vector<Ref<MaterialAsset>> m_Materials;
		glm::vec3 m_FileMin{ 0.0f }, m_FileMax{ 0.0f };

		float m_Yaw = 0.6f, m_Pitch = 0.35f, m_Zoom = 1.0f;
		glm::vec2 m_Pan{ 0.0f };   // in radii of the model
		bool m_ShowMaterials = true, m_ShowSize = true, m_ShowPerson = true;

		// Of the frame being drawn
		glm::vec3 m_Min{ 0.0f }, m_Max{ 0.0f };
		glm::mat4 m_ViewProjection{ 1.0f };
		glm::vec3 m_Right{ 1.0f, 0.0f, 0.0f }, m_Toward{ 0.0f, 0.0f, 1.0f };   // of the screen, and to the camera
		ImVec2 m_Origin{ 0, 0 }, m_Size{ 0, 0 };
	};

}
