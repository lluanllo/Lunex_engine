#include "stpch.h"
#include "LoadingScreenSection.h"

#include "Panels/Settings/SettingsSection.h"
#include "Project/Project.h"
#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <cmath>

namespace Lunex {

	namespace {
		constexpr const char* kInterfaceFile = "Scenes/LoadingScreen.lunex";
	}

	bool WriteLoadingInterface(const std::filesystem::path& file, const LoadingScreenConfig& like) {
		using Element = UIElementComponent;
		Ref<Scene> scene = CreateRef<Scene>();
		Entity canvas = scene->CreateEntity("Loading Canvas");
		canvas.AddComponent<UICanvasComponent>();
		const auto add = [&](const char* name, Element::ElementType type, Element::AnchorPreset anchor, glm::vec2 position, glm::vec2 size, int order) -> Element& {
			Entity entity = scene->CreateEntity(name);
			scene->SetParent(entity, canvas);
			Element& e = entity.AddComponent<Element>();
			e.Type = type;
			e.Anchor = anchor;
			e.Position = position;
			e.Size = size;
			e.Order = order;
			e.Interactable = false;
			return e;
		};
		const auto text = [&](const char* name, const char* shown, float size, glm::vec2 position, glm::vec2 box, int align, float alpha) {
			Element& e = add(name, Element::ElementType::Text, align == 2 ? Element::AnchorPreset::BottomRight : Element::AnchorPreset::BottomLeft, position, box, 2);
			e.Text = shown;
			e.FontSize = size;
			e.TextAlign = align;
			e.TextColor = glm::vec4(like.TextColor, alpha);
			return &e;
		};
		Element& picture = add("Picture", like.Picture.empty() ? Element::ElementType::Panel : Element::ElementType::Image, Element::AnchorPreset::Stretch, {}, {}, 0);
		picture.ImagePath = like.Picture;
		picture.ImageMode = 2;
		picture.Rounding = 0.0f;
		picture.Color = like.Picture.empty() ? glm::vec4(like.Background, 1.0f) : glm::vec4(glm::vec3(like.PictureBrightness), 1.0f);
		text("Scene Name", "{loading.scene}", 60.0f, { 72.0f, -150.0f }, { 1200.0f, 80.0f }, 0, 1.0f)->Font = "SemiBold";
		text("Stage", "{loading.stage}", 22.0f, { 72.0f, -112.0f }, { 1200.0f, 30.0f }, 0, 0.75f);
		text("Percent", "{loading.percent:0} %", 22.0f, { -72.0f, -112.0f }, { 200.0f, 30.0f }, 2, 1.0f);
		text("Tip", "{loading.tip}", 20.0f, { 72.0f, -44.0f }, { 1776.0f, 30.0f }, 0, 0.6f);
		Element& bar = add("Progress", Element::ElementType::ProgressBar, Element::AnchorPreset::BottomLeft, { 72.0f, -88.0f }, { 1776.0f, 6.0f }, 1);
		bar.ValueBinding = "loading.progress";
		bar.Color = glm::vec4(1.0f, 1.0f, 1.0f, 0.16f);
		bar.AccentColor = glm::vec4(like.BarColor, 1.0f);
		bar.Rounding = 3.0f;

		std::error_code error;
		std::filesystem::create_directories(file.parent_path(), error);
		return SceneSerializer(scene).Serialize(file.string());
	}

	// As the game shows it, from nothing to the end every few seconds
	void LoadingScreenSection::DrawPreview() {
		constexpr float kLoads = 5.0f, kStays = 1.6f;
		constexpr const char* kStages[] = { "Reading the scene", "Loading models", "Creating entities", "Preparing the game", "Compiling shaders" };
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float width = std::max(ImGui::GetContentRegionAvail().x, 80.0f);
		const ImVec2 size(width, std::round(width * 9.0f / 16.0f));
		ImGui::Dummy(size);
		m_Time += std::min(ImGui::GetIO().DeltaTime, 0.05f);
		if (!ImGui::IsItemVisible()) return;

		const float part = std::min(std::fmod(m_Time, kLoads + kStays) / kLoads, 1.0f);
		LoadingView::State state;
		const std::filesystem::path scene = Project::GetActive() ? Project::GetActive()->GetConfig().StartScene : std::filesystem::path();
		state.Scene = scene.empty() ? "My Level" : LoadingView::NameOf(scene.string());
		state.Progress = part;
		state.Stage = kStages[std::min(static_cast<size_t>(part * 5.0f), std::size(kStages) - 1)];
		state.Detail = "3 of 12  house.glb";
		state.Waiting = part >= 1.0f && LoadingScreenConfig::Get().WaitForKey;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		m_Preview.Draw(dl, { at.x, at.y }, { size.x, size.y }, state, m_Time, 1.0f, false);
		dl->AddRect(at, ImVec2(at.x + size.x, at.y + size.y), UI::Colors::BorderLight().ToImU32());
	}

	void LoadingScreenSection::Draw(const std::function<void(const std::filesystem::path&)>& openScene) {
		if (!Settings::BeginSection("Loading Screen")) return;
		LoadingScreenConfig& c = LoadingScreenConfig::Get();
		UI::PropertyCheckbox("Show", c.Enabled, "What the game shows when it starts and when it goes to another scene (LoadScene). Off: the last image stays until the next scene is there");
		ImGui::BeginDisabled(!c.Enabled);
		DrawPreview();
		ImGui::Dummy(ImVec2(0.0f, 2.0f));

		UI::PropertyAssetPath("Own Interface", c.Interface, { ".lunex" });
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("A scene whose canvases are the loading screen, made in the UI Editor.\nIts texts and bars use loading.progress, loading.percent, loading.stage, loading.detail, loading.scene and loading.tip");
		const UI::Size wide(ImGui::GetContentRegionAvail().x, 0);
		const std::filesystem::path own = Project::ResolveAssetPath(c.Interface.empty() ? std::string(kInterfaceFile) : c.Interface);
		std::error_code error;
		if (std::filesystem::is_regular_file(own, error)) {
			if (UI::Button("Edit My Interface", UI::ButtonVariant::Default, UI::ButtonSize::Small, wide)) {
				if (c.Interface.empty()) c.Interface = kInterfaceFile;
				if (openScene) openScene(own);
			}
		}
		else if (UI::Button("Make One to Edit", UI::ButtonVariant::Default, UI::ButtonSize::Small, wide)) {
			if (WriteLoadingInterface(own, c)) { c.Interface = kInterfaceFile; if (openScene) openScene(own); }
			else LNX_LOG_ERROR("Could not write {0}", own.string());
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("A canvas with the look of this screen, to change in the UI Editor: %s", kInterfaceFile);

		if (c.Interface.empty()) {
			int style = static_cast<int>(c.Style);
			if (UI::PropertyDropdown("Layout", style, { "Corner", "Center", "Minimal" }, "Where the texts and the bar are. Minimal: a ring in a corner")) c.Style = static_cast<LoadingScreenConfig::Layout>(style);
			UI::PropertyAssetPath("Picture", c.Picture, { ".png", ".jpg", ".jpeg", ".tga", ".bmp" });
			if (!c.Picture.empty()) {
				UI::PropertySlider("Brightness", c.PictureBrightness, 0.0f, 1.0f, "%.2f", "Of the picture, so that the texts are read");
				UI::PropertyCheckbox("Moves", c.PictureMoves, "The picture comes slowly closer");
			}
			if (c.Style != LoadingScreenConfig::Layout::Minimal) UI::PropertyText("Title", c.Title);
			UI::PropertyCheckbox("Stage", c.ShowStage, "What it is doing: loading models, compiling shaders... Translated with the keys loading.loading_models, loading.compiling_shaders...");
			UI::PropertyCheckbox("Files", c.ShowDetail, "How many are left and their names, for development");
			if (c.Style != LoadingScreenConfig::Layout::Minimal) UI::PropertyCheckbox("Percent", c.ShowPercent);
			UI::PropertyColor("Background", c.Background, "Behind the picture, and under the texts");
			UI::PropertyColor("Text Color", c.TextColor, nullptr);
			UI::PropertyColor("Bar Color", c.BarColor, nullptr);
		}
		if (!c.Interface.empty() || c.Style != LoadingScreenConfig::Layout::Minimal) {
			UI::PropertyText("Tips", c.Tips, true);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("One per line, shown in turns. \"#key\" is a translation");
			if (!c.Tips.empty()) UI::PropertySlider("Tip Time", c.TipSeconds, 1.0f, 20.0f, "%.0f s");
		}
		UI::PropertySlider("At Least", c.MinimumSeconds, 0.0f, 10.0f, "%.1f s", "However fast the scene loads, once the screen is seen. 0: no longer than it takes");
		UI::PropertySlider("Fade", c.FadeSeconds, 0.0f, 2.0f, "%.2f s");
		UI::PropertyCheckbox("Wait for a Key", c.WaitForKey, "The game begins when the player says so. Not in multiplayer");
		if (c.WaitForKey) UI::PropertyText("Its Text", c.WaitText);
		ImGui::EndDisabled();
		Settings::EndSection();
	}

}
