#pragma once

/**
 * @file MaterialGraphPanel.h
 * @brief Standalone material node editor window (Unreal/Blender style).
 *
 * Opened from the Material Editor ("Node Editor"), from the Content Browser for graph
 * materials, or from the inspector. Layout:
 *   [toolbar: Save | Frame | compile status | node previews]
 *   [node details | node canvas]
 *   [shortcut hints]
 */

#include "Core/Core.h"
#include "Assets/Materials/MaterialAsset.h"
#include "Editor/Scene/OpenDocument.h"
#include "../UI/Graph/ShadingGraphEditor.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class MaterialGraphPanel {
	public:
		MaterialGraphPanel();

		// Opens the material's graph (creating it from the current properties if needed)
		void Open(Ref<MaterialAsset> material);
		void Close();
		bool IsOpen() const { return m_IsOpen && m_Material; }
		Ref<MaterialAsset> GetMaterial() const { return m_Material; }

		void OnUpdate(float deltaTime);
		void OnImGuiRender();
		// Its document, when there is one
		void CollectDocuments(OpenDocuments& out);

		using SavedCallback = std::function<void(const std::filesystem::path&)>;
		void SetOnSavedCallback(SavedCallback cb) { m_OnSaved = std::move(cb); }
		// Project folder for the group library (<assets>/NodeGroups)
		void SetProjectAssets(const std::filesystem::path& assets) { m_Graph->SetProjectAssets(assets); }

	private:
		void DrawToolbar();
		void DrawMessages();
		void OnGraphChanged();
		void Save();

		Ref<MaterialAsset> m_Material;
		std::unique_ptr<UI::ShadingGraphEditor> m_Graph;   // canvas, node bodies, previews, details, groups
		std::vector<std::string> m_Messages;
		SavedCallback m_OnSaved;

		bool m_IsOpen = false;
		bool m_Dirty = false;
		int m_Focus = 0;
		float m_SidebarRatio = 0.22f;
	};

} // namespace Lunex
