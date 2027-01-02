#pragma once

/**
 * @file ModelPreview.h
 * @brief A model in a box of the interface: turn it, move it and zoom with the mouse. Over it, its
 * size in meters and a person of 1.80 m next to it, to see at a glance if the scale is right. Its
 * clips play, and it can be shown with the triangles it has from a distance.
 */

#include "Core/Core.h"
#include "ModelDetail.h"

#include <glm/glm.hpp>
#include <imgui.h>

#include <functional>
#include <vector>

namespace Lunex {

	class MaterialAsset;
	class MaterialPreviewRenderer;
	class Model;
	struct AnimationClip;

	class ModelPreview {
	public:
		ModelPreview();
		~ModelPreview();

		// `materials`: one for each the submeshes of the model index (empty: plain gray)
		void SetModel(Ref<Model> model, std::vector<Ref<MaterialAsset>> materials);
		void ShowPerson(bool show) { m_ShowPerson = show; }
		void SetMaterials(std::vector<Ref<MaterialAsset>> materials) { m_Materials = std::move(materials); }
		// Outdoors, with the sky and the sun of the scene (Vulkan). `ground`: what it stands on, null for none. `wind`: m/s
		struct Outdoors { bool On = false; Ref<MaterialAsset> Ground; glm::vec3 Wind{ 0.0f }; };
		void SetOutdoors(Outdoors outdoors) { m_Outdoors = std::move(outdoors); }
		void ShowButtons(bool show) { m_ShowButtons = show; }   // the row at the top left: for panels that have their own
		bool &Materials() { return m_ShowMaterials; }
		bool &Size() { return m_ShowSize; }
		bool &Person() { return m_ShowPerson; }
		bool &Triangles() { return m_ShowTriangles; }
		bool &Distance() { return m_ShowDetail; }
		// Goes around by itself, in degrees each second (0: no)
		void Spin(float speed) { m_Spin = speed; }
		void Clear();
		bool HasModel() const { return m_Model != nullptr; }
		const Ref<Model>& GetModel() const { return m_Model; }

		// A clip of the model, playing in a loop (-1: none)
		void PlayClip(int index);
		int GetClip() const { return m_Clip; }

		// `transform`: what is done to the model as its file has it. `useMaterials` false: plain gray
		void Draw(const glm::mat4& transform, const ImVec2& size, bool useMaterials);

		// For what a panel draws over it. Asked once a frame, with the image already there: true when the mouse is on something
		// of the panel (the model does not turn)
		std::function<bool()> Grab;
		void After(std::function<void(ImDrawList*)> draw) { m_After.push_back(std::move(draw)); }   // over the image of this frame
		bool ToScreen(const glm::vec3& point, ImVec2& out) const { return m_Drawn && Project(point, out); }   // (as it was in the last frame)
		bool RayAt(const ImVec2& mouse, glm::vec3& from, glm::vec3& along) const;
		// The model was clicked, without dragging, in this frame
		bool WasClicked() const { return m_Clicked; }
		// The same mouse as the viewport, for what is edited with brushes: the left button is of the panel, the right one turns
		// and the middle one moves
		void LeftIsFree(bool free) { m_LeftIsFree = free; }
		// What the view frames, instead of the model. And its bones, in place of a clip (empty: as its vertices are)
		void FrameOn(const glm::vec3& low, const glm::vec3& high) { m_Framed = true; m_FileMin = low; m_FileMax = high; }
		void SetBones(std::vector<glm::mat4> bones) { m_Bones = std::move(bones); }
		const glm::vec3& Toward() const { return m_Toward; }   // from the model to the camera
		void LookFrom(float yaw, float pitch, float zoom = 1.0f) { m_Yaw = yaw; m_Pitch = pitch; m_Zoom = zoom; m_Pan = glm::vec2(0.0f); }
		// The view stays as it is while the size of the model changes
		void Hold(bool hold);

	private:
		const AnimationClip* Clip() const;
		// Where the clip has taken it from its pose at rest, in the space of the file
		glm::vec3 UpdatePose();
		// Rows of controls at the bottom of the image, from the last one up
		void DrawDetailBar(float scale, float& bottom);
		void DrawClipBar(float& bottom);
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

		// (outdoors from the height of a person: the horizon is seen)
		void LookAgain() { m_Yaw = 0.6f; m_Pitch = m_Outdoors.On ? 0.14f : 0.35f; m_Zoom = 1.0f; m_Pan = glm::vec2(0.0f); }
		float m_Yaw = 0.6f, m_Pitch = 0.35f, m_Zoom = 1.0f;
		glm::vec2 m_Pan{ 0.0f };   // in radii of the model
		bool m_ShowMaterials = true, m_ShowSize = true, m_ShowPerson = true, m_ShowTriangles = false, m_ShowDetail = false;

		ModelDetail m_Detail;       // made the first time it is asked for
		float m_Distance = 0.0f;    // it is seen from, in meters

		int m_Clip = -1;
		bool m_Playing = false;
		float m_Time = 0.0f;        // seconds

		Outdoors m_Outdoors;
		std::shared_ptr<std::vector<glm::mat4>> m_Air;   // as MeshComponent::Wind
		double m_AirTime = 0.0;
		bool m_ShowButtons = true;
		float m_Spin = 0.0f;

		// Of the frame being drawn
		glm::vec3 m_Min{ 0.0f }, m_Max{ 0.0f };
		glm::mat4 m_ViewProjection{ 1.0f };
		glm::vec3 m_Right{ 1.0f, 0.0f, 0.0f }, m_Toward{ 0.0f, 0.0f, 1.0f };   // of the screen, and to the camera
		ImVec2 m_Origin{ 0, 0 }, m_Size{ 0, 0 };
		std::vector<std::function<void(ImDrawList*)>> m_After;
		bool m_LeftIsFree = false, m_Framed = false;
		std::vector<glm::mat4> m_Bones;
		bool m_Drawn = false, m_Clicked = false, m_Taken = false, m_Held = false;
	};

}
