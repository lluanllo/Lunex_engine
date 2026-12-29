#pragma once

/**
 * @file NaturePanel.h
 * @brief Makes plants, trees, rocks and crystals (.lunature). At the left the parts, each one on what it grows on, and a
 * library of pictures to start from; in the middle the thing, alive under the sky: a click on it chooses a part, and the
 * handles of the part change its size; at the right its numbers, colours and curves. Variations shows others of its kind.
 *
 * It grows on a worker, with less detail while something is being dragged.
 *
 * NaturePanel.cpp: the document, the jobs and the layout. NatureParts.cpp: the tree and what can be added.
 * NatureValues.cpp: the right column. NatureView.cpp: the view and the variations.
 */

#include "NatureLibrary.h"
#include "ScanMakerWindow.h"
#include "ScanPicker.h"
#include "Editor/Scene/OpenDocument.h"
#include "Nature/Grown.h"
#include "Nature/NatureAsset.h"
#include "Panels/ModelPreview.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Lunex {

	class MaterialAsset;
	class Texture2D;

	class NaturePanel {
	public:
		NaturePanel();
		~NaturePanel();

		static void Open(const std::filesystem::path& path);
		// With its presets on the screen when it is opened, if there is no `recipe`
		static std::filesystem::path CreateIn(const std::filesystem::path& folder, const std::string& name = "Plant", const Nature::Recipe* recipe = nullptr);

		// Puts it in the scene that is being edited
		std::function<void(const std::filesystem::path&)> OnPlace;

		std::function<void(const std::filesystem::path&)> OnEditMaterial;

		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);

	private:
		struct Other {   // one to choose from
			Nature::Recipe Of;
			std::shared_ptr<Nature::Growing> Job;
			Ref<Texture2D> Picture;
		};
		// How the view looks; kept while the editor is open
		struct ViewSettings {
			bool Sky = true, Turn = false;
			int Ground = 1;                 // 0 none, 1 moss, 2 stone, 3 sand, 4 a .lumat
			std::string GroundFile;
			float Wind = 2.5f;              // m/s
		};

		void OpenFile(const std::filesystem::path& path);
		void Save();
		void Grow();                      // follows the recipe: a new shape, or only its colours
		void Changed() { m_Dirty = true; }
		void Record();                    // a step of undo for each finished edit
		void Step(int way);               // -1 undo, 1 redo

		void DrawToolbar();
		void DrawLeft();
		void LoadPreset(const Nature::Preset& preset);
		void AddPreset(const Nature::Preset& preset);
		void AskReplace();

		void DrawParts();
		float DrawPart(uint32_t id, int depth);   // the height of the middle of its row; 0: the list changed
		void DrawPartMenu(Nature::Part& part);
		void DrawAddMenu();
		void AddPart(Nature::Kind kind, uint32_t on);

		void DrawView(const ImVec2& size);
		void DrawOverlay(const ImVec2& origin, const ImVec2& size);
		void DrawNumbers(const ImVec2& origin, const ImVec2& size);
		bool DrawHandles();               // true: the mouse is theirs
		uint32_t PartAt(const ImVec2& mouse) const;
		Ref<MaterialAsset> Ground();
		float StripHeight() const;
		void DrawOthers();
		void MakeOthers();

		void DrawRecipe();
		void DrawValues(Nature::Part& part);
		bool DrawHeader(Nature::Part& part);      // false: `part` is not where it was
		void DrawValue(Nature::Part& part, const Nature::ParamInfo& info);
		void DrawLook(Nature::Part& part);
		void DrawModel(Nature::Part& part);
		bool Wanted(const char* label) const;     // by the search of the values
		void EditMaterial(Nature::Part& part);

		Ref<Nature::NatureAsset> m_Asset;
		uint32_t m_Selected = 0, m_Hovered = 0;
		bool m_Open = false, m_Dirty = false, m_AskPreset = false;
		int m_Focus = 0;

		std::vector<Nature::Recipe> m_History;   // for undo; m_At: the one there is now
		size_t m_At = 0;
		static constexpr size_t kSteps = 64;

		// What is shown, and what is on its way
		ModelPreview m_Preview;
		Ref<Nature::Grown> m_Grown;
		std::optional<Nature::Recipe> m_Shown, m_Asked;
		bool m_ShownWhole = false, m_AskedWhole = false;
		std::shared_ptr<Nature::Growing> m_Job;
		double m_AskedAt = 0.0;
		float m_WholeTime = 0.0f;         // seconds that it takes with all its detail
		bool m_Sprout = false;            // the next shape grows into view
		double m_SproutAt = -1.0;
		ViewSettings m_View;
		Ref<MaterialAsset> m_Grounds[3];
		Ref<MaterialAsset> m_GroundOwn;

		struct Handle { bool Active = false; int Which = 0; float From = 0.0f, Value = 0.0f; } m_Handle;
		std::string m_Renaming;
		uint32_t m_RenamedPart = 0;

		bool m_ShowOthers = false, m_Placed = false;   // m_Placed: the view is set for what is open
		float m_HowMuch = 0.35f;
		uint32_t m_OthersSeed = 1;
		std::vector<Other> m_Others;
		std::optional<Nature::Recipe> m_OthersOf;
		Scope<class MaterialPreviewRenderer> m_Painter;
		ScanPicker m_Photos;
		ScanMakerWindow m_Maker;
		uint32_t m_MadeFor = 0;           // the part that takes the scan that is being made

		NatureLibrary m_Library;
		bool m_ShowLibrary = false;       // that tab, once
		const Nature::Preset* m_Replace = nullptr;   // waiting for a yes

		bool m_AddOnSelected = true;
		bool m_Simple = true;
		char m_Filter[48] = {};

		static inline NaturePanel* s_Instance = nullptr;
	};

}
