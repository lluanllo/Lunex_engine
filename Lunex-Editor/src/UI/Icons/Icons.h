#pragma once

/**
 * @file Icons.h
 * @brief Vector icons shared by every panel (no image files, crisp at any size)
 *
 * One place draws every small symbol of the editor: transport buttons of the timeline,
 * navigation of the content browser, viewport toggles, entity types of the hierarchy...
 * Panels never draw characters like "|<" or "[]" as icons: they ask for an Icon.
 */

#include <imgui.h>

namespace Lunex::UI {

	enum class Icon {
		// Transport
		Play, Pause, Stop, JumpStart, JumpEnd, PrevKey, NextKey, Loop, Record,
		// Navigation / files
		Back, Forward, Up, Refresh, Folder, FolderOpen, File, Search, Grid, List, Plus, Close, Settings,
		ChevronRight, ChevronDown,
		// Asset types (content browser, pickers)
		AssetScene, AssetMaterial, AssetImage, AssetAudio, AssetScript, AssetShader, AssetPrefab,
		AssetAnimation, AssetBlueprint, AssetFont,
		// Viewport
		Magnet, Wireframe, Solid, Rendered, TriangleGroups, BoxSelect, Move, Rotate, Scale, Eye, Lock,
		// Entity types
		EntityEmpty, EntityGroup, EntityCamera, EntitySun, EntityPointLight, EntitySpotLight, EntityMesh,
		EntitySkinnedMesh, EntitySprite, EntityParticles, EntityEnvironment,
		// Settings pages
		Render, RayTracing, Raster, Physics,
		// Editing (context menus)
		Duplicate, Link, Trash, Pencil, Frame, Hierarchy, Child,
		// Menus of the editor
		Save, Undo, Redo, Cut, Paste, Exit, History, Branch, Plugin, Console, Chart, Timeline, Interface, Keyboard, Palette, Package, Info,
		// Hands in the physics
		Hand, Punch, Burst, Wind,
	};

	// Draws `icon` in the square [pos, pos + size]
	void DrawIcon(ImDrawList* drawList, Icon icon, ImVec2 pos, float size, ImU32 color);

	struct IconButtonProps {
		float Size = 22.0f;                  // square button
		bool Selected = false;               // toggled on: accent background
		bool Enabled = true;
		const char* Tooltip = nullptr;
		ImU32 Color = IM_COL32(220, 220, 220, 255);
		float Padding = 0.22f;               // icon inset, fraction of the size
	};
	// Button with a vector icon (ImGui item: SameLine etc. work as usual). True when clicked.
	bool IconButton(const char* id, Icon icon, const IconButtonProps& props = {});
	// The cross that takes a line out of a list. The ID is the one of the line (PushID)
	bool RemoveButton(const char* tooltip = "Remove");

}
