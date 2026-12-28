#pragma once

/**
 * @file NaturePanel.h
 * @brief Makes plants, trees, rocks and crystals (.lunature). At the left the parts, each one on what it grows on; in the
 * middle the thing, alive: a click on it chooses a part, and the handles of the part change its size; at the right its
 * numbers, colours and curves. It starts from a preset, and Variations shows others of its kind to choose from.
 *
 * It grows on a worker, with less detail while something is being dragged.
 */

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

		void OpenFile(const std::filesystem::path& path);
		void Save();
		void Grow();                      // follows the recipe: a new shape, or only its colours
		void Changed() { m_Dirty = true; }

		void DrawToolbar();
		void DrawPresets();
		void DrawParts();
		void DrawPart(uint32_t id, int depth);
		void DrawPartMenu(Nature::Part& part);
		void DrawView();
		bool DrawHandles();               // true: the mouse is theirs
		uint32_t PartAt(const ImVec2& mouse) const;
		void DrawOthers(const ImVec2& size);
		void MakeOthers();
		void DrawRecipe();
		void DrawValues(Nature::Part& part);
		void DrawValue(Nature::Part& part, const Nature::ParamInfo& info);
		void DrawLook(Nature::Part& part);
		void EditMaterial(Nature::Part& part);
		void AddPart(Nature::Kind kind, uint32_t on);

		Ref<Nature::NatureAsset> m_Asset;
		uint32_t m_Selected = 0;
		bool m_Open = false, m_Dirty = false, m_AskPreset = false;
		int m_Focus = 0;

		// What is shown, and what is on its way
		ModelPreview m_Preview;
		Ref<Nature::Grown> m_Grown;
		std::optional<Nature::Recipe> m_Shown, m_Asked;
		bool m_ShownWhole = false, m_AskedWhole = false;
		std::shared_ptr<Nature::Growing> m_Job;
		double m_AskedAt = 0.0;
		float m_WholeTime = 0.0f;         // seconds that it takes with all its detail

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

		static inline NaturePanel* s_Instance = nullptr;
	};

}
