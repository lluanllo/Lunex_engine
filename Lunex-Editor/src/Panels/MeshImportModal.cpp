/**
 * @file MeshImportModal.cpp
 * @brief The dialog that turns a model file into a mesh asset (see MeshImportModal.h)
 */

#include "stpch.h"
#include "MeshImportModal.h"
#include "Log/Log.h"
#include "Utils/PlatformUtils.h"

#include "../UI/UICore.h"
#include "../UI/UIComponents.h"
#include "../UI/UILayout.h"
#include "../UI/UIWidgets.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {

		struct UnitPreset { const char* Label; float Scale; };
		constexpr UnitPreset kUnits[] = {
			{ "Meters (x1)", 1.0f },
			{ "Centimeters (x0.01)", 0.01f },
			{ "Millimeters (x0.001)", 0.001f },
			{ "Inches (x0.0254)", 0.0254f },
			{ "Feet (x0.3048)", 0.3048f },
			{ "Custom", 0.0f },
		};
		constexpr int kCustomUnit = static_cast<int>(std::size(kUnits)) - 1;

		int UnitOf(float scale) {
			for (int i = 0; i < kCustomUnit; i++)
				if (std::abs(kUnits[i].Scale - scale) < kUnits[i].Scale * 1e-4f) return i;
			return kCustomUnit;
		}

		bool ValidFileName(const std::string& name) {
			return !name.empty() && name.find_first_of("\\/:*?\"<>|") == std::string::npos && name.back() != '.' && name.back() != ' ';
		}

		bool Inside(const std::filesystem::path& path, const std::filesystem::path& directory) {
			if (directory.empty()) return true;
			std::error_code error;
			const std::filesystem::path relative = std::filesystem::relative(path, directory, error);
			return !error && !relative.empty() && relative.native().rfind(L"..", 0) != 0;
		}

		std::string Count(uint32_t value) {
			std::string digits = std::to_string(value);
			for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<size_t>(i), ",");
			return digits;
		}

	}

	// ============================================================================
	// OPEN / CLOSE
	// ============================================================================

	void MeshImportModal::Open(const std::filesystem::path& sourcePath, const std::filesystem::path& assetDirectory, bool placeInScene) {
		if (!std::filesystem::exists(sourcePath) || !MeshImporter::IsSupported(sourcePath)) {
			LNX_LOG_ERROR("Cannot import {0}: missing file or unsupported format", sourcePath.string());
			return;
		}
		m_Reimport = false;
		m_AssetDirectory = assetDirectory;
		m_PlaceInScene = placeInScene;
		m_Settings = MeshImportSettings();
		OpenWith(sourcePath, MeshImporter::DefaultOutputPath(sourcePath, assetDirectory));
	}

	void MeshImportModal::OpenReimport(const std::filesystem::path& meshAssetPath) {
		Ref<MeshAsset> asset = MeshAsset::LoadFromFile(meshAssetPath);
		if (!asset) {
			LNX_LOG_ERROR("Cannot reimport {0}: the mesh asset could not be read", meshAssetPath.string());
			return;
		}
		m_Reimport = true;
		m_AssetDirectory.clear();
		m_PlaceInScene = false;
		m_Settings = asset->GetImportSettings();
		OpenWith(asset->GetSourcePath(), meshAssetPath);
		if (!asset->HasValidSource())
			m_Error = "The source file is missing: " + asset->GetSourcePath().string();
	}

	void MeshImportModal::OpenWith(const std::filesystem::path& sourcePath, const std::filesystem::path& outputPath) {
		m_SourcePath = sourcePath;
		m_Folder = outputPath.parent_path();
		m_Name = outputPath.stem().string();
		m_Summary = std::filesystem::exists(sourcePath) ? ModelSummary::Read(sourcePath) : ModelSummary{};
		m_Error = m_Summary.Valid || !std::filesystem::exists(sourcePath) ? "" : "The file could not be read: " + m_Summary.Error;
		m_ImportCountdown = 0;
		m_IsOpen = true;
	}

	void MeshImportModal::Close() {
		m_IsOpen = false;
		m_ImportCountdown = 0;
	}

	std::filesystem::path MeshImportModal::OutputPath() const {
		return m_Folder / (m_Name + ".lumesh");
	}

	// ============================================================================
	// RENDER
	// ============================================================================

	void MeshImportModal::OnImGuiRender() {
		if (!m_IsOpen) return;
		using namespace UI;

		if (!ImGui::IsPopupOpen("Import 3D Model")) ImGui::OpenPopup("Import 3D Model");
		ImGui::SetNextWindowSize(ImVec2(600, 760), ImGuiCond_Appearing);
		CenterNextWindow();
		bool open = true;
		if (ImGui::BeginPopupModal("Import 3D Model", &open, ImGuiWindowFlags_NoCollapse)) {
			Text("%s %s", m_Reimport ? "Reimport:" : "Import:", m_SourcePath.filename().string().c_str());
			TextStyled(m_SourcePath.parent_path().string(), TextVariant::Muted);
			Separator();

			const float footer = ImGui::GetFrameHeightWithSpacing() * 2.6f;
			ImGui::BeginChild("##ImportBody", ImVec2(0, -footer));
			DrawSummary();
			AddSpacing(SpacingValues::SM);
			DrawDestination();
			DrawTransform();
			DrawGeometry();
			DrawMaterialsAndPhysics();
			ImGui::EndChild();

			Separator();
			DrawFooter();

			// Runs a frame after "Importing" is on screen: big files take seconds
			if (m_ImportCountdown > 0 && --m_ImportCountdown == 0) Import();
			if (!m_IsOpen) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		if (!open) Close();
	}

	void MeshImportModal::DrawSummary() {
		using namespace UI;
		if (!m_Summary.Valid) return;

		StatItem("Meshes", Count(m_Summary.Meshes).c_str());
		StatItem("Triangles", Count(m_Summary.Triangles).c_str());
		StatItem("Vertices", Count(m_Summary.Vertices).c_str());
		const glm::vec3 size = m_Summary.Size() * m_Settings.Scale;
		char text[96];
		snprintf(text, sizeof(text), "%.2f x %.2f x %.2f m", size.x, size.y, size.z);
		StatItem("Size", text);
		const float largest = std::max({ size.x, size.y, size.z });
		if (largest > 500.0f) TextStyled("Very large: the file may be in centimeters (see Units below)", TextVariant::Warning);
		else if (largest > 0.0f && largest < 0.02f) TextStyled("Very small: the file may be in meters scaled down, or in kilometers", TextVariant::Warning);

		if (m_Summary.Bones > 0) StatItem("Skeleton", (Count(m_Summary.Bones) + " bones").c_str());
		if (!m_Summary.Animations.empty()) StatItem("Animations", static_cast<uint32_t>(m_Summary.Animations.size()));
		if (m_Summary.Lights > 0) StatItem("Lights", m_Summary.Lights);
		if (m_Summary.Cameras > 0) TextStyled("Cameras of the file are not imported", TextVariant::Muted);

		if (ImGui::TreeNode("##materials", "Materials (%d)", static_cast<int>(m_Summary.Materials.size()))) {
			for (const auto& material : m_Summary.Materials)
				BulletText(material.Name + (material.Textures ? "  (" + std::to_string(material.Textures) + " maps)" : ""));
			ImGui::TreePop();
		}
		const uint32_t missing = m_Summary.MissingImages();
		if (ImGui::TreeNode("##images", "Images (%d)%s", static_cast<int>(m_Summary.Images.size()), missing ? "  - some are missing" : "")) {
			for (const auto& image : m_Summary.Images) {
				if (!image.Found) TextColored(Colors::Warning(), "missing: %s", image.Reference.c_str());
				else BulletText(image.Embedded ? image.Reference + "  (embedded)" : image.Reference);
			}
			ImGui::TreePop();
		}
		if (missing) TextStyled(std::to_string(missing) + " image(s) not found next to the model: those maps stay empty", TextVariant::Warning);
	}

	void MeshImportModal::DrawDestination() {
		using namespace UI;
		if (!BeginSection("Asset", true)) return;

		ImGui::BeginDisabled(m_Reimport);
		TextStyled("Name", TextVariant::Secondary);
		InputText("##MeshName", m_Name);
		TextStyled("Folder", TextVariant::Secondary);
		const float browse = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
		ImGui::SameLine(ImGui::GetContentRegionMax().x - browse);
		if (ImGui::SmallButton("Browse...")) {
			const std::string chosen = FileDialogs::SelectFolder();
			if (!chosen.empty()) m_Folder = chosen;
		}
		std::string folder = m_Folder.string();
		if (InputText("##MeshFolder", folder)) m_Folder = folder;
		ImGui::EndDisabled();

		if (!ValidFileName(m_Name)) TextStyled("The name cannot be empty or contain \\ / : * ? \" < > |", TextVariant::Danger);
		else if (!m_Reimport && std::filesystem::exists(OutputPath()))
			TextStyled("A mesh asset with this name is there: it is replaced and the scenes using it get the new import", TextVariant::Warning);
		if (!m_Reimport && !Inside(m_Folder, m_AssetDirectory))
			TextStyled("The folder is outside the project's assets", TextVariant::Warning);
		if (!m_Reimport) PropertyCheckbox("Add to the scene", m_PlaceInScene, "Creates an entity with the mesh in the edited scene");
		EndSection();
	}

	void MeshImportModal::DrawTransform() {
		using namespace UI;
		if (!BeginSection("Transform", true)) return;
		int unit = UnitOf(m_Settings.Scale);
		std::vector<std::string> units;
		for (const auto& preset : kUnits) units.emplace_back(preset.Label);
		if (PropertyDropdown("Units", unit, units, "The unit the file is in: meshes are converted to meters") && unit != kCustomUnit)
			m_Settings.Scale = kUnits[unit].Scale;
		PropertyFloat("Scale", m_Settings.Scale, 0.001f, 0.0001f, 10000.0f);
		PropertyVec3("Rotation", m_Settings.Rotation, 1.0f, "Degrees. Z-up files usually need X = -90");
		PropertyVec3("Offset", m_Settings.Translation, 0.1f, "Moves the mesh from its origin");
		EndSection();
	}

	void MeshImportModal::DrawGeometry() {
		using namespace UI;
		if (!BeginSection("Geometry", false)) return;
		PropertyCheckbox("Generate Normals", m_Settings.GenerateNormals, "Smooth normals for meshes the file gives none");
		PropertyCheckbox("Generate Tangents", m_Settings.GenerateTangents, "Needed by normal maps");
		PropertyCheckbox("Optimize", m_Settings.OptimizeMesh, "Merges meshes that share a material and reorders triangles for the GPU");
		PropertyCheckbox("Flip UVs", m_Settings.FlipUVs, "For files whose textures show upside down");
		EndSection();
	}

	void MeshImportModal::DrawMaterialsAndPhysics() {
		using namespace UI;
		if (!BeginSection("Materials and Physics", true)) return;
		PropertyCheckbox("Import Materials", m_Settings.ImportMaterials,
			"Node materials (.lumat) made from the file's materials and maps, in Materials/<model> next to it");
		if (m_Summary.Lights > 0)
			PropertyCheckbox("Import Lights", m_Settings.ImportLights, "The file's lights become children of the placed entity (lights without intensity are left out)");
		int collision = static_cast<int>(m_Settings.Collision);
		static const std::vector<std::string> kCollisions = { "None", "Static (triangle mesh)", "Dynamic (convex hull)" };
		if (PropertyDropdown("Collision", collision, kCollisions, "Physics of the entities placed with this mesh"))
			m_Settings.Collision = static_cast<MeshCollision>(collision);
		EndSection();
	}

	void MeshImportModal::DrawFooter() {
		using namespace UI;
		if (m_ImportCountdown > 0) {
			Spinner("##importing", 8.0f);
			SameLine();
			Text("Importing %s...", m_SourcePath.filename().string().c_str());
			return;
		}
		if (!m_Error.empty()) TextStyled(m_Error, TextVariant::Danger);

		const bool ready = std::filesystem::exists(m_SourcePath) && m_Summary.Valid && ValidFileName(m_Name) && m_Settings.Scale > 0.0f;
		const float width = 120.0f;
		ImGui::SetCursorPosX(ImGui::GetWindowWidth() - width * 2 - ImGui::GetStyle().WindowPadding.x - 8.0f);
		ImGui::BeginDisabled(!ready);
		if (Button(m_Reimport ? "Reimport" : "Import", ButtonVariant::Success, ButtonSize::Medium, Size(width, 0))) {
			m_Error.clear();
			m_ImportCountdown = 2;
		}
		ImGui::EndDisabled();
		SameLine(0, 8);
		if (Button("Cancel", ButtonVariant::Default, ButtonSize::Medium, Size(width, 0))) Close();
	}

	// ============================================================================
	// IMPORT
	// ============================================================================

	void MeshImportModal::Import() {
		const MeshImportResult result = MeshImporter::Import(m_SourcePath, OutputPath(), m_Settings);
		if (!result.Success) {
			m_Error = result.ErrorMessage;
			LNX_LOG_ERROR("Mesh import failed: {0}", result.ErrorMessage);
			return;
		}
		LNX_LOG_INFO("Mesh asset {0}: {1}", result.Replaced ? "reimported" : "imported", result.OutputPath.string());
		if (m_OnImportCallback) m_OnImportCallback(result, m_PlaceInScene);
		Close();
	}

} // namespace Lunex
