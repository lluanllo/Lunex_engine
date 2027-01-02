#pragma once

/**
 * @file HairStudioPanel.h
 * @brief Makes hairstyles (.luhair) on a ball or on a 3D model: hair is put and taken out with brushes, combed, cut, tied
 * (ponytails, braids, buns), gathered in locks (dreadlocks, braids) and given gel where it must not move. It moves with the same
 * physics as in a scene: the head turns, nods or walks, with wind.
 *
 * It grows on a worker, lighter while the mouse is down.
 *
 * HairStudioPanel.cpp: the document, the jobs, the layout and the library. HairStudioView.cpp: the view, its brushes, what is
 * tied and the movements. HairStudioValues.cpp: the right column.
 */

#include "Editor/Scene/OpenDocument.h"
#include "Nature/Grown.h"
#include "Nature/HairPresets.h"
#include "Panels/ModelPreview.h"
#include "Panels/Nature/ScanPicker.h"
#include "Scene/Components/HairAsset.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Lunex {

	class MaterialAsset;
	class MaterialPreviewRenderer;
	class Mesh;
	class Texture2D;

	class HairStudioPanel {
	public:
		HairStudioPanel();
		~HairStudioPanel();

		static void Open(const std::filesystem::path& path);
		// Without a preset (Nature::HairPresets) it asks for one when it is opened
		static std::filesystem::path CreateIn(const std::filesystem::path& folder, const std::string& name = "Hairstyle", const char* preset = nullptr);

		// Puts it on what is selected in the scene
		std::function<void(const std::filesystem::path&)> OnPlace;

		void OnImGuiRender();
		void CollectDocuments(OpenDocuments& out);

		enum class Tool : uint8_t { Comb, Add, Remove, Lengthen, Shorten, Smooth, Puff, Flatten, Gel, Wash, Tie, Gather, Let, Count };

	private:
		struct State {
			Nature::HairStyle Style;
			Nature::HairPhysics Physics;
			std::string Material;
			bool operator==(const State&) const = default;
		};
		// One growth, on a worker
		struct Growth;
		enum class Motion : uint8_t { Still, Turn, Nod, Shake, Walk, Jump, Count };

		void OpenFile(const std::filesystem::path& path);
		void Save();
		State Now() const;
		void Take(const State& state);
		void Record();
		void Step(int way);
		void Changed() { m_Dirty = true; }

		void OpenHead();                          // the ball, or the model
		void ChooseHead(const std::string& model);
		void Grow();
		void Assemble();                          // the head and its hair, as one model
		void Animate();

		void DrawToolbar();
		void DrawLibrary();
		void LoadPreset(const char* name);
		Ref<Texture2D> Picture(const char* name);

		void DrawView(const ImVec2& size);
		void DrawTools(const ImVec2& origin, const ImVec2& size);
		void DrawBrushBar(const ImVec2& origin, const ImVec2& size);
		void DrawMotionBar(const ImVec2& origin, const ImVec2& size);
		bool Mouse();                             // true: it is of a brush or of a handle
		void Stroke(const ImVec2& mouse);
		bool Dab(Tool tool, const glm::vec2& at, const glm::vec2& moved);
		void DrawGuides(ImDrawList* dl) const;
		bool DrawTies(bool mine);                 // true: the mouse is on one of its handles
		void NewTie(const glm::vec3& point, const glm::vec3& normal);
		void RemoveTie(size_t tie);
		bool Pick(const ImVec2& mouse, glm::vec3& point, glm::vec3& normal) const;
		bool Faces(const glm::vec3& normal) const;
		Nature::HairGroom& Edit();                // a copy of the combing, to be changed. Publish gives it
		void Publish();

		void DrawValues();
		void DrawTie();
		void DrawPhysics();

		Ref<HairAsset> m_Asset;
		bool m_Open = false, m_Dirty = false, m_AskPreset = false, m_Starts = false;
		int m_Focus = 0;
		std::vector<State> m_History;
		size_t m_At = 0;
		static constexpr size_t kSteps = 64;

		// What it grows on
		std::shared_ptr<const Nature::HairSkin> m_Skin;
		Nature::HairHead m_Head;
		Nature::HairSeats m_Seats;
		Nature::HairOutside m_Outside;
		std::vector<Ref<Mesh>> m_HeadMeshes;
		Ref<MaterialAsset> m_Clay;
		std::string m_HeadOf = "?";

		// What is shown, and what is on its way
		ModelPreview m_Preview;
		std::shared_ptr<Growth> m_Job;
		Ref<Nature::Grown> m_Grown;
		std::unique_ptr<Nature::HairChains> m_Chains;
		State m_Shown;
		bool m_Any = false, m_ShownWhole = false;
		float m_Time = 0.0f;                      // ms of the last growth

		// Brushes
		Tool m_Tool = Tool::Comb;
		float m_Radius = 46.0f, m_Strength = 0.6f;
		bool m_Mirror = false, m_ShowGuides = true;
		bool m_Stroking = false;
		ImVec2 m_Last{ 0, 0 };
		float m_Held = 0.0f;
		std::shared_ptr<Nature::HairGroom> m_Editing;
		std::vector<float> m_Lengths;
		std::shared_ptr<const Nature::HairGroom> m_LengthsOf;

		// Ties
		int m_Tie = -1;
		Nature::Weave m_NewTie = Nature::Weave::Loose;
		struct Handle { int Which = -1; ImVec2 From{ 0, 0 }; glm::vec3 Point{ 0.0f }; } m_Handle;
		int m_Over = -1;

		// Movement
		Motion m_Motion = Motion::Still;
		float m_Speed = 1.0f, m_Wind = 0.0f, m_Clock = 0.0f, m_Amount = 0.0f;
		bool m_Sky = true;

		// Library
		struct Card { Ref<Texture2D> Picture; std::shared_ptr<Growth> Job; bool Asked = false; };
		std::map<std::string, Card> m_Cards;
		Scope<MaterialPreviewRenderer> m_Painter;
		std::shared_ptr<const Nature::HairSkin> m_Ball;
		ScanPicker m_Photos;

		static inline HairStudioPanel* s_Instance = nullptr;
	};

}
