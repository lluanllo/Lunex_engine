/**
 * @file MeshImportModal.cpp
 * @brief The dialog that turns model files into mesh assets (see MeshImportModal.h)
 */

#include "stpch.h"
#include "MeshImportModal.h"
#include "UI/Controls/ValueSlider.h"
#include "Assets/Materials/MaterialImporter.h"
#include "ImGui/ImGuiLayer.h"
#include "Log/Log.h"
#include "Resources/Mesh/Model.h"
#include "Resources/Mesh/ModelFiles.h"
#include "Renderer/Textures/TextureLibrary.h"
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

		constexpr const char* kTitle = "Import 3D Model";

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

		std::string Count(uint64_t value) {
			std::string digits = std::to_string(value);
			for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<size_t>(i), ",");
			return digits;
		}

		// How the preview reads a file: the transform is applied while drawing
		MeshImportSettings WithoutTransform(MeshImportSettings settings) {
			settings.Scale = 1.0f;
			settings.Rotation = settings.Translation = glm::vec3(0.0f);
			return settings;
		}

		bool SameReading(const MeshImportSettings& a, const MeshImportSettings& b) {
			return a.FlipUVs == b.FlipUVs && a.GenerateNormals == b.GenerateNormals && a.GenerateTangents == b.GenerateTangents && a.OptimizeMesh == b.OptimizeMesh && a.WeldVertices == b.WeldVertices;
		}

		// A number over its name
		void Figure(const char* name, const std::string& value) {
			ImGui::BeginGroup();
			ImGui::PushFont(ImGuiLayer::Fonts().SemiBold);
			ImGui::TextUnformatted(value.c_str());
			ImGui::PopFont();
			ImGui::TextDisabled("%s", name);
			ImGui::EndGroup();
			ImGui::SameLine(0, 22);
		}

	}

	bool MeshImportModal::File::Ready() const {
		return (!Known || Summary.Valid) && ValidFileName(Name) && Settings.Scale > 0.0f && std::filesystem::exists(Source);
	}

	// ============================================================================
	// OPEN / CLOSE
	// ============================================================================

	void MeshImportModal::Open(const std::vector<std::filesystem::path>& sources, const std::filesystem::path& assetDirectory, bool placeInScene) {
		Close();
		m_Reimport = false;
		m_AssetDirectory = assetDirectory;
		for (const auto& source : sources) {
			if (!std::filesystem::exists(source) || !MeshImporter::IsSupported(source)) {
				LNX_LOG_ERROR("Cannot import {0}: missing file or unsupported format", source.string());
				continue;
			}
			Add(source, MeshImporter::DefaultOutputPath(source, assetDirectory));
			File& file = *m_Files.back();
			file.Place = placeInScene;
			file.Outside = file.Copy = !assetDirectory.empty() && !Inside(source, assetDirectory);
		}
		m_IsOpen = !m_Files.empty();
	}

	void MeshImportModal::OpenReimport(const std::filesystem::path& meshAssetPath) {
		Ref<MeshAsset> asset = MeshAsset::LoadFromFile(meshAssetPath);
		if (!asset) {
			LNX_LOG_ERROR("Cannot reimport {0}: the mesh asset could not be read", meshAssetPath.string());
			return;
		}
		Close();
		m_Reimport = true;
		m_AssetDirectory.clear();
		Add(asset->GetSourcePath(), meshAssetPath);
		File& file = *m_Files.back();
		file.Settings = asset->GetImportSettings();
		file.Place = false;
		if (!asset->HasValidSource()) {
			file.Known = true;
			file.Error = "The source file is missing: " + asset->GetSourcePath().string();
		}
		m_IsOpen = true;
	}

	void MeshImportModal::Add(const std::filesystem::path& source, const std::filesystem::path& output) {
		Ref<File> file = CreateRef<File>();
		file->Source = source;
		file->Folder = output.parent_path();
		const std::string stem = output.stem().string();
		file->Name = stem;
		// Two files of the same name must not end in the same asset
		auto taken = [&] { return std::any_of(m_Files.begin(), m_Files.end(), [&](const Ref<File>& other) { return other->Output() == file->Output(); }); };
		for (int i = 2; taken(); i++) file->Name = stem + "_" + std::to_string(i);
		m_Files.push_back(std::move(file));
	}

	void MeshImportModal::Close() {
		m_IsOpen = false;
		m_Files.clear();
		m_Selected = 0;
		m_Previewed = nullptr;
		m_Preview.Clear();
	}

	void MeshImportModal::Select(size_t index) { m_Selected = index; }

	// ============================================================================
	// READING (worker)
	// ============================================================================

	void MeshImportModal::StartReading(Reading::Kind what, const Ref<File>& file, const MeshImportSettings& settings) {
		m_Reading = {};
		m_Reading.What = what;
		m_Reading.Of = file;
		m_Reading.Settings = settings;
		std::function<void()> work;
		if (what == Reading::Kind::Summary) {
			m_Reading.Summary = CreateRef<ModelSummary>();
			work = [out = m_Reading.Summary, source = file->Source] { *out = ModelSummary::Read(source); };
		}
		else if (what == Reading::Kind::Copy) {
			m_Reading.Moved = CreateRef<Copied>();
			work = [out = m_Reading.Moved, source = file->Source, known = file->Known, summary = file->Summary, folder = m_AssetDirectory / "Models" / file->Source.stem()] {
				out->Source = ModelFiles::Copy(source, known ? summary : ModelSummary::Read(source), folder, out->Error);
			};
		}
		else {
			m_Reading.Data = CreateRef<Ref<ModelData>>();
			// The images inside a file are written next to it when it is read: until it is imported, not in a
			// folder that is not ours
			std::filesystem::path source = file->Source;
			const auto& images = file->Summary.Images;
			if (what == Reading::Kind::Preview && file->Outside && std::any_of(images.begin(), images.end(), [](const auto& image) { return image.Embedded; })) {
				std::error_code ec;
				std::string error;
				source = ModelFiles::Copy(file->Source, file->Summary, std::filesystem::temp_directory_path(ec) / "Lunex" / "ImportPreview" / file->Source.stem(), error);
				m_Reading.Shown = source;
			}
			auto reader = MeshAsset::Reader(source, settings);
			// Its images too: compressing them is most of the time, and making the model must not wait for it
			if (reader) work = [out = m_Reading.Data, reader = std::move(reader), path = source.string(), cache = TextureLibrary::CacheDirectory()] {
				Ref<ModelData> data = reader();
				if (data) {
					std::vector<std::string> images;
					std::vector<uint8_t> colors;
					Model::ImageFiles(path, *data, images, colors);
					TextureLibrary::PrepareFiles(images, colors, cache);
				}
				*out = std::move(data);
			};
		}
		if (!work) return;
		if (!JobSystem::IsInitialized()) { work(); return; }
		m_Reading.Pending = JobSystem::Get().CreateCounter(1);
		JobSystem::Get().ScheduleIO(std::move(work), m_Reading.Pending);
	}

	void MeshImportModal::UpdateReading() {
		if (m_Reading.Of) {
			if (m_Reading.Pending && !JobSystem::Get().Poll(m_Reading.Pending)) return;
			FinishReading();
		}
		// Imports first, then what the dialog shows, then the other files of the list
		if (!m_Queue.empty()) {
			const Ref<File> next = m_Queue.front();
			StartReading(next->CopyPending() ? Reading::Kind::Copy : Reading::Kind::Import, next, next->Settings);
			return;
		}
		if (!m_IsOpen) return;
		const Ref<File> current = Current();
		if (current && !current->Known) { StartReading(Reading::Kind::Summary, current, {}); return; }
		if (current && current->Summary.Valid && (m_Previewed != current || !SameReading(m_PreviewSettings, current->Settings))) {
			StartReading(Reading::Kind::Preview, current, WithoutTransform(current->Settings));
			return;
		}
		for (const Ref<File>& file : m_Files)
			if (!file->Known) { StartReading(Reading::Kind::Summary, file, {}); return; }
	}

	void MeshImportModal::FinishReading() {
		Reading done = std::exchange(m_Reading, {});
		switch (done.What) {
			case Reading::Kind::Summary:
				done.Of->Summary = std::move(*done.Summary);
				done.Of->Known = true;
				if (!done.Of->Summary.Valid) {
					done.Of->Error = "The file could not be read: " + done.Of->Summary.Error;
					done.Of->Chosen = false;
				}
				break;
			case Reading::Kind::Preview:
				if (m_IsOpen && Current() == done.Of) {
					m_PreviewSettings = done.Settings;
					ShowPreview(done.Of, done.Shown.empty() ? done.Of->Source : done.Shown, std::move(*done.Data));
				}
				break;
			case Reading::Kind::Copy:
				if (done.Moved->Source.empty()) FinishImport(*done.Of, nullptr, done.Moved->Error);
				else {   // then it is read there
					done.Of->Source = done.Moved->Source;
					done.Of->Outside = false;
				}
				break;
			case Reading::Kind::Import:
				FinishImport(*done.Of, std::move(*done.Data), {});
				break;
		}
	}

	void MeshImportModal::ShowPreview(const Ref<File>& file, const std::filesystem::path& source, Ref<ModelData> data) {
		m_Previewed = file;   // also when it failed: it is not tried every frame
		if (!data) { m_Preview.Clear(); return; }
		const Ref<Model> model = Model::CreateFromData(source.string(), std::move(*data));
		if (!model || model->GetMeshes().empty()) { m_Preview.Clear(); return; }
		m_Preview.SetModel(model, MaterialImporter::CreatePreviewMaterials(model));
	}

	// ============================================================================
	// DIALOG
	// ============================================================================

	void MeshImportModal::OnImGuiRender() {
		UpdateReading();
		DrawProgress();
		if (!m_IsOpen) return;
		using namespace UI;

		if (!ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
		const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
		const float unit = ImGui::GetFontSize() / 15.0f;
		ImGui::SetNextWindowSize(ImVec2(std::min(1240.0f * unit, screen.x * 0.92f), std::min(780.0f * unit, screen.y * 0.9f)), ImGuiCond_Appearing);
		ImGui::SetNextWindowSizeConstraints(ImVec2(760.0f * unit, 420.0f * unit), screen);
		CenterNextWindow();
		bool open = true;
		if (ImGui::BeginPopupModal(kTitle, &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
			const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2.0f;
			const float height = ImGui::GetContentRegionAvail().y - footer;
			const float files = m_Files.size() > 1 ? 230.0f * unit : 0.0f, settings = 370.0f * unit;
			const float spacing = ImGui::GetStyle().ItemSpacing.x;
			if (files > 0.0f) {
				ImGui::BeginChild("##ImportFiles", ImVec2(files, height), ImGuiChildFlags_Borders);
				DrawFiles();
				ImGui::EndChild();
				ImGui::SameLine();
			}
			const float middle = ImGui::GetContentRegionAvail().x - settings - spacing;
			ImGui::BeginChild("##ImportModel", ImVec2(middle, height), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			const float contents = std::max(height * 0.27f, 130.0f * unit);
			DrawModel(ImVec2(middle, height - contents - ImGui::GetStyle().ItemSpacing.y * 2.0f));
			ImGui::BeginChild("##ImportContents", ImVec2(0, 0), ImGuiChildFlags_Borders);
			DrawContents();
			ImGui::EndChild();
			ImGui::EndChild();
			ImGui::SameLine();
			ImGui::BeginChild("##ImportSettings", ImVec2(0, height), ImGuiChildFlags_Borders);
			DrawSettings();
			ImGui::EndChild();

			DrawFooter();
			if (!m_IsOpen) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		if (!open) Close();
	}

	void MeshImportModal::DrawFiles() {
		using namespace UI;
		TextStyled(std::to_string(m_Files.size()) + " files", TextVariant::Muted);
		for (size_t i = 0; i < m_Files.size(); i++) {
			File& file = *m_Files[i];
			ImGui::PushID(static_cast<int>(i));
			ImGui::BeginDisabled(file.Known && !file.Summary.Valid);
			UI::Checkbox("##chosen", &file.Chosen);
			ImGui::EndDisabled();
			ImGui::SameLine();
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const float line = ImGui::GetTextLineHeight();
			if (ImGui::Selectable("##file", m_Selected == i, 0, ImVec2(0, line * 2.0f + 6.0f))) Select(i);
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", file.Source.string().c_str());
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const float width = ImGui::GetItemRectMax().x - at.x;
			dl->AddText(ImVec2(at.x + 4.0f, at.y + 2.0f), Colors::TextPrimary().ToImU32(), FitText(file.Source.filename().string(), width - 8.0f).c_str());
			const std::string state = !file.Known ? "Reading..." : !file.Summary.Valid ? "Cannot be read" : Count(file.Summary.Triangles) + " triangles";
			dl->AddText(ImVec2(at.x + 4.0f, at.y + line + 4.0f), (file.Known && !file.Summary.Valid ? Colors::Danger() : Colors::TextMuted()).ToImU32(), state.c_str());
			ImGui::PopID();
		}
	}

	void MeshImportModal::DrawModel(const ImVec2& size) {
		using namespace UI;
		const Ref<File> file = Current();
		if (!file) return;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const bool shown = m_Previewed == file && m_Preview.HasModel();
		if (shown) m_Preview.Draw(file->Settings.GetTransform(), size, file->Settings.ImportMaterials);
		else {
			ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), Colors::BgDark().ToImU32(), 4.0f);
			ImGui::Dummy(size);
		}
		const ImVec2 after = ImGui::GetCursorScreenPos();

		const bool failed = !file->Error.empty() || (m_Previewed == file && !m_Preview.HasModel());
		if (failed) {
			const std::string text = file->Error.empty() ? "This model cannot be shown" : FitText(file->Error, size.x - 40.0f);
			const ImVec2 length = ImGui::CalcTextSize(text.c_str());
			ImGui::SetCursorScreenPos(ImVec2(at.x + (size.x - length.x) * 0.5f, at.y + size.y * 0.5f));
			TextStyled(text, TextVariant::Danger);
		}
		else if (!shown || !SameReading(m_PreviewSettings, file->Settings)) {
			ImGui::SetCursorScreenPos(ImVec2(at.x + size.x * 0.5f - 60.0f, at.y + size.y * 0.5f - 8.0f));
			Spinner("##reading", 8.0f);
			ImGui::SameLine();
			TextStyled("Reading the model", TextVariant::Secondary);
		}
		else {
			const char* help = "Drag: turn    Right button: move    Wheel: zoom    Double click: reset";
			const ImVec2 length = ImGui::CalcTextSize(help);
			if (length.x + 16.0f < size.x)
				ImGui::GetWindowDrawList()->AddText(ImVec2(at.x + size.x - length.x - 10.0f, at.y + size.y - length.y - 8.0f), Colors::TextMuted().ToImU32(), help);
		}
		ImGui::SetCursorScreenPos(after);
		ImGui::Dummy(ImVec2(0, 0));
	}

	void MeshImportModal::DrawContents() {
		using namespace UI;
		const Ref<File> file = Current();
		if (!file || !file->Summary.Valid) return;
		const ModelSummary& summary = file->Summary;

		Figure("triangles", Count(summary.Triangles));
		// Of the model as it will be, once it is read (the file may repeat them)
		size_t vertices = summary.Vertices;
		if (m_Previewed == file && m_Preview.HasModel()) {
			vertices = 0;
			for (const auto& mesh : m_Preview.GetModel()->GetMeshes()) vertices += mesh->GetVertices().size();
		}
		Figure("vertices", Count(vertices));
		Figure("meshes", Count(summary.Meshes));
		if (summary.Bones > 0) Figure("bones", Count(summary.Bones));
		if (!summary.Animations.empty()) Figure("animations", Count(summary.Animations.size()));
		if (summary.Lights > 0) Figure("lights", Count(summary.Lights));
		ImGui::NewLine();

		const uint32_t missing = summary.MissingImages();
		if (missing) TextStyled(std::to_string(missing) + " image(s) not found next to the model: those maps stay empty", TextVariant::Warning);
		if (summary.Cameras > 0) TextStyled("Cameras of the file are not imported", TextVariant::Muted);

		if (!UI::BeginTabBar("##contents")) return;
		if (ImGui::BeginTabItem(("Materials (" + std::to_string(summary.Materials.size()) + ")###materials").c_str())) {
			for (const auto& material : summary.Materials)
				BulletText(material.Name + (material.Textures ? "  (" + std::to_string(material.Textures) + " maps)" : ""));
			ImGui::EndTabItem();
		}
		if (!summary.Images.empty() && ImGui::BeginTabItem(((missing ? "Images (" + std::to_string(missing) + " missing)" : "Images (" + std::to_string(summary.Images.size()) + ")") + "###images").c_str())) {
			for (const auto& image : summary.Images) {
				if (!image.Found) TextColored(Colors::Warning(), "missing: %s", image.Reference.c_str());
				else BulletText(image.Embedded ? image.Reference + "  (embedded)" : image.Reference);
			}
			ImGui::EndTabItem();
		}
		if (!summary.Animations.empty() && ImGui::BeginTabItem(("Animations (" + std::to_string(summary.Animations.size()) + ")###animations").c_str())) {
			// The ones of the model once it is read: they play
			const Ref<Model> model = m_Previewed == file ? m_Preview.GetModel() : nullptr;
			if (!model || !model->IsSkinned()) for (const auto& animation : summary.Animations) BulletText(animation.empty() ? std::string("(no name)") : animation);
			else for (int i = 0; i < static_cast<int>(model->GetAnimations().size()); i++) {
				const AnimationClip& clip = *model->GetAnimations()[i];
				ImGui::PushID(i);
				const bool playing = m_Preview.GetClip() == i;
				const std::string name = clip.Name.empty() ? std::string("(no name)") : clip.Name;
				if (ImGui::Selectable((name + "##clip").c_str(), playing)) m_Preview.PlayClip(playing ? -1 : i);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip(playing ? "Stop it" : "Play it in the picture");
				ImGui::SameLine(ImGui::GetContentRegionAvail().x - 60.0f);
				ImGui::TextDisabled("%.2f s", clip.GetDurationSeconds());
				ImGui::PopID();
			}
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}

	void MeshImportModal::DrawUnitHint(File& file) {
		using namespace UI;
		if (!file.Summary.Valid || UnitOf(file.Settings.Scale) != 0) return;
		const glm::vec3 size = file.Summary.Size() * file.Settings.Scale;
		const float largest = std::max({ size.x, size.y, size.z });
		// A character of 180 m, or anything as large as a city block, is in centimeters more often than not
		if (largest <= (file.Summary.Bones > 0 ? 20.0f : 100.0f)) return;
		TextStyled("Very large. It may be in centimeters.", TextVariant::Warning);
		if (Button("Use centimeters", ButtonVariant::Warning, ButtonSize::Small)) file.Settings.Scale = 0.01f;
	}

	void MeshImportModal::DrawSettings() {
		using namespace UI;
		const Ref<File> shared = Current();
		if (!shared) return;
		File& file = *shared;
		MeshImportSettings& settings = file.Settings;
		ImGui::PushID(static_cast<int>(m_Selected));

		if (BeginSection("Asset", true)) {
			ImGui::BeginDisabled(m_Reimport);
			TextStyled("Name", TextVariant::Secondary);
			InputText("##MeshName", file.Name);
			TextStyled("Folder", TextVariant::Secondary);
			const float browse = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
			ImGui::SameLine(ImGui::GetContentRegionMax().x - browse);
			if (ImGui::SmallButton("Browse...")) {
				const std::string chosen = FileDialogs::SelectFolder();
				if (!chosen.empty()) file.Folder = chosen;
			}
			// From the project's folder when it is in it: "Assets/Meshes"
			const std::filesystem::path project = m_AssetDirectory.parent_path();
			std::string folder = Inside(file.Folder, m_AssetDirectory) ? file.Folder.lexically_normal().lexically_relative(project.lexically_normal()).generic_string() : file.Folder.string();
			if (InputText("##MeshFolder", folder)) file.Folder = std::filesystem::path(folder).is_absolute() ? std::filesystem::path(folder) : project / folder;
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", file.Folder.string().c_str());
			ImGui::EndDisabled();

			ImGui::PushTextWrapPos(0.0f);
			if (!ValidFileName(file.Name)) TextStyled("The name cannot be empty or contain \\ / : * ? \" < > |", TextVariant::Danger);
			else if (!m_Reimport && std::filesystem::exists(file.Output()))
				TextStyled("There is an asset with this name: it is replaced, also in the scenes that use it", TextVariant::Warning);
			if (!m_Reimport && !Inside(file.Folder, m_AssetDirectory)) TextStyled("The folder is outside the project's assets", TextVariant::Warning);
			ImGui::PopTextWrapPos();
			if (file.Outside) PropertyCheckbox("Copy into the project", file.Copy, "The model and its images go to Models/<name> of the project. Without it the asset uses the file where it is now: "
				"it is lost if that file moves, and an exported game does not have it");
			if (!m_Reimport) PropertyCheckbox("Add to the scene", file.Place, "Creates an entity with the mesh in the edited scene");
			EndSection();
		}
		if (BeginSection("Transform", true)) {
			int unit = UnitOf(settings.Scale);
			std::vector<std::string> units;
			for (const auto& preset : kUnits) units.emplace_back(preset.Label);
			if (PropertyDropdown("Units", unit, units, "The unit the file is in: meshes are converted to meters") && unit != kCustomUnit)
				settings.Scale = kUnits[unit].Scale;
			DrawUnitHint(file);
			PropertyFloat("Scale", settings.Scale, 0.001f, 0.0001f, 10000.0f);
			PropertyVec3("Rotation", settings.Rotation, 1.0f, "Degrees. Z-up files usually need X = -90");
			PropertyVec3("Offset", settings.Translation, 0.1f, "Moves the mesh from its origin");
			EndSection();
		}
		if (BeginSection("Materials and Physics", true)) {
			PropertyCheckbox("Import Materials", settings.ImportMaterials,
				"Node materials (.lumat) made from the file's materials and maps, in Materials/<model> next to it");
			if (file.Summary.Lights > 0)
				PropertyCheckbox("Import Lights", settings.ImportLights, "The file's lights become children of the placed entity (lights without intensity are left out)");
			int collision = static_cast<int>(settings.Collision);
			static const std::vector<std::string> kCollisions = { "None", "Static (triangle mesh)", "Dynamic (convex hull)" };
			if (PropertyDropdown("Collision", collision, kCollisions, "Physics of the entities placed with this mesh"))
				settings.Collision = static_cast<MeshCollision>(collision);
			EndSection();
		}
		if (BeginSection("Geometry", false)) {
			PropertyCheckbox("Generate Normals", settings.GenerateNormals, "Smooth normals for meshes the file gives none");
			PropertyCheckbox("Generate Tangents", settings.GenerateTangents, "Needed by normal maps");
			PropertyCheckbox("Optimize", settings.OptimizeMesh, "Merges meshes that share a material and reorders triangles for the GPU");
			PropertyCheckbox("Weld Vertices", settings.WeldVertices, m_Reimport ? "Joins the vertices that are the same: less memory, and it can be simplified from far away. Weights and shapes painted on this mesh have to be made again" :
				"Joins the vertices that are the same: less memory, and it can be simplified from far away");
			PropertyCheckbox("Flip UVs", settings.FlipUVs, "For files whose textures show upside down");
			EndSection();
		}
		if (m_Files.size() > 1) {
			AddSpacing(SpacingValues::SM);
			if (Button("Use these settings for all the files", ButtonVariant::Default, ButtonSize::Medium, Size(ImGui::GetContentRegionAvail().x, 0)))
				for (const Ref<File>& other : m_Files) { other->Settings = settings; other->Folder = file.Folder; other->Place = file.Place; other->Copy = file.Copy; }
			Tooltip("Units, rotation, geometry, materials, physics and folder. Each keeps its name");
		}
		ImGui::PopID();
	}

	void MeshImportModal::DrawFooter() {
		using namespace UI;
		size_t chosen = 0;
		bool ready = true, repeated = false;
		for (const Ref<File>& file : m_Files) {
			if (!file->Chosen) continue;
			chosen++;
			ready &= file->Ready();
			for (const Ref<File>& other : m_Files) repeated |= other != file && other->Chosen && other->Output() == file->Output();
		}

		ImGui::AlignTextToFramePadding();
		if (repeated) TextStyled("Two files have the same name and folder", TextVariant::Danger);
		else TextStyled(Current() ? FitText(Current()->Source.string(), ImGui::GetContentRegionAvail().x - 320.0f) : std::string(), TextVariant::Muted);

		const std::string label = m_Reimport ? "Reimport" : m_Files.size() > 1 ? "Import " + std::to_string(chosen) : "Import";
		const float width = 120.0f;
		ImGui::SameLine(ImGui::GetWindowWidth() - width * 2.0f - ImGui::GetStyle().WindowPadding.x - 8.0f);
		if (Button("Cancel", ButtonVariant::Default, ButtonSize::Medium, Size(width, 0))) Close();
		SameLine(0, 8);
		ImGui::BeginDisabled(chosen == 0 || !ready || repeated);
		if (Button(label, ButtonVariant::Primary, ButtonSize::Medium, Size(width, 0))) Import();
		ImGui::EndDisabled();
	}

	// ============================================================================
	// IMPORT
	// ============================================================================

	void MeshImportModal::Import() {
		if (m_Queue.empty()) { m_QueueSize = m_Imported = 0; m_Failures.clear(); }
		for (const Ref<File>& file : m_Files)
			if (file->Chosen) { m_Queue.push_back(file); m_QueueSize++; }
		Close();
	}

	void MeshImportModal::FinishImport(File& file, Ref<ModelData> data, const std::string& error) {
		if (m_Queue.empty() || m_Queue.front().get() != &file) return;   // canceled
		MeshImportResult result;
		if (data) result = MeshImporter::Import(file.Source, file.Output(), file.Settings, std::move(data));
		else result.ErrorMessage = !error.empty() ? error : "The file has no meshes or could not be read: " + file.Source.filename().string();
		m_Queue.pop_front();
		m_NoteTime = 4.0f;
		if (!result.Success) {
			m_Failures.push_back(result.ErrorMessage);
			LNX_LOG_ERROR("Mesh import failed: {0}", result.ErrorMessage);
			return;
		}
		m_Imported++;
		LNX_LOG_INFO("Mesh asset {0}: {1}", result.Replaced ? "reimported" : "imported", result.OutputPath.string());
		if (m_OnImportCallback) m_OnImportCallback(result, file.Place);
	}

	// The note in the corner
	void MeshImportModal::DrawProgress() {
		using namespace UI;
		if (m_Queue.empty()) {
			if (m_Failures.empty()) m_NoteTime -= ImGui::GetIO().DeltaTime;
			if (m_NoteTime <= 0.0f && m_Failures.empty()) return;
		}
		const ImGuiViewport* screen = ImGui::GetMainViewport();
		const float unit = ImGui::GetFontSize() / 15.0f;
		ImGui::SetNextWindowPos(ImVec2(screen->WorkPos.x + screen->WorkSize.x - 18.0f, screen->WorkPos.y + screen->WorkSize.y - 18.0f), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
		ImGui::SetNextWindowSize(ImVec2(340.0f * unit, 0.0f));
		ImGui::SetNextWindowViewport(screen->ID);
		ScopedStyle padding(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
		if (ImGui::Begin("##ImportNote", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
			if (!m_Queue.empty()) {
				const size_t done = m_QueueSize - m_Queue.size();
				Spinner("##importing", 7.0f);
				ImGui::SameLine();
				if (m_QueueSize > 1) Text("Importing %d of %d", static_cast<int>(done + 1), static_cast<int>(m_QueueSize));
				else Text("Importing");
				ImGui::SameLine(ImGui::GetWindowWidth() - 14.0f - ImGui::CalcTextSize("Cancel").x - ImGui::GetStyle().FramePadding.x * 2.0f);
				if (ImGui::SmallButton("Cancel")) { m_Queue.clear(); m_NoteTime = 0.0f; }
				else TextStyled(FitText(m_Queue.front()->Source.filename().string(), ImGui::GetContentRegionAvail().x), TextVariant::Muted);
				if (m_QueueSize > 1) ImGui::ProgressBar(static_cast<float>(done) / static_cast<float>(m_QueueSize), ImVec2(-1, 4.0f * unit), "");
			}
			else {
				if (m_Imported > 0) TextStyled(m_Imported == 1 ? std::string("Model imported") : std::to_string(m_Imported) + " models imported", TextVariant::Success);
				ImGui::PushTextWrapPos(0.0f);
				for (const std::string& failure : m_Failures) TextStyled(failure, TextVariant::Danger);
				ImGui::PopTextWrapPos();
				if (!m_Failures.empty() && ImGui::SmallButton("Close")) { m_Failures.clear(); m_NoteTime = 0.0f; }
			}
		}
		ImGui::End();
	}

} // namespace Lunex
