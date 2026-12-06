/**
 * @file UIComponents.h
 * @brief Lunex UI Framework - All Components Include
 * 
 * Include this file to access all UI components.
 * Components are self-contained, reusable UI elements
 * that can be used to build complex interfaces.
 * 
 * ## Component Architecture
 * 
 * Each component follows the same pattern:
 * 
 * 1. **Style Struct**: Defines appearance options
 * 2. **Result Struct**: Returns interaction state
 * 3. **Component Class**: Encapsulates rendering logic
 * 4. **Static Helper**: Provides quick-use functions
 * 
 * ## Example Usage
 * 
 * ### Using Component Class (Recommended for repeated use):
 * ```cpp
 * UI::FileGrid grid;
 * grid.GetStyle().view = UI::FileGridView::List;
 * grid.Render(items, selection, callbacks);
 * ```
 * 
 * ### Using Static Helper (Quick one-off use):
 * ```cpp
 * if (UI::RenderSearchBar("##Find", buffer, sizeof(buffer))) Filter();
 * ```
 * 
 * ## Available Components
 * 
 * | Component       | Description                           |
 * |-----------------|---------------------------------------|
 * | EntityNode      | Scene hierarchy entity nodes          |
 * | MaterialPreview | Material preview with actions         |
 * | ScriptEntry     | Script component entries              |
 * | SearchBar       | Search input with icon                |
 * | Toolbar         | Floating toolbar with buttons         |
 * | StatusBar       | Bottom status bar                     |
 * | Toast           | Toast notifications                   |
 * | Breadcrumb      | Path navigation                       |
 * | Dialog          | Input and confirmation dialogs        |
 * | Splitter        | Resizable panel splitter              |
 * | DirectoryTree   | Hierarchical folder tree              |
 * | FileGrid        | Files and folders as cards or a list  |
 * | NavigationBar   | Back/forward/up, path, search, view   |
 * | PropertyCard    | Collapsible card of properties editors|
 * | ComponentDrawer | ECS component section drawer          |
 */

#pragma once

// Base components
#include "EntityNode.h"
#include "MaterialPreview.h"
#include "ScriptEntry.h"

// Navigation
#include "SearchBar.h"
#include "Breadcrumb.h"
#include "NavigationBar.h"

// Layout
#include "Splitter.h"
#include "DirectoryTree.h"
#include "FileGrid.h"

// Bars
#include "Toolbar.h"
#include "StatusBar.h"

// Feedback
#include "Toast.h"
#include "Dialog.h"

// ECS
#include "PropertyCard.h"
#include "ComponentDrawer.h"
