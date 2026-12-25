#include "stpch.h"
#include "SculptTextureBar.h"
#include "UI/Controls/ValueSlider.h"

#include "Editor/Sculpt/SculptSession.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "UI/Controls/UIText.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialGraph.h"
#include "Graph/NodeGraph.h"
#include "Project/Project.h"
#include "Renderer/Texture.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <vector>

namespace Lunex {

	namespace {
		using namespace Terrain;

		constexpr float kPadding = 6.0f;
		constexpr int kPreviewSize = 64;
		constexpr const char* kImageFilter = "Images (*.png;*.jpg;*.tga;*.bmp;*.hdr;*.exr)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.hdr;*.exr\0";
		constexpr const char* kMaterialFilter = "Materials (*.lumat)\0*.lumat\0";
		const char* kFeatures[] = { "Cells", "Cracks", "Second Cells" };
		const char* kKeys = "Left drag: sculpt   Ctrl: inverted   Shift: smooth   [ ]: radius   Shift+[ ]: strength";

		void Tip(const char* text) {
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
		}

		std::string Lower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }
		bool IsImage(const std::string& ext) { return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".hdr" || ext == ".bmp" || ext == ".exr"; }

		// Stored relative to the project's assets
		std::string Stored(const std::filesystem::path& path) {
			if (Project::GetActive()) {
				std::error_code ec;
				const auto relative = std::filesystem::relative(path, Project::GetActiveAssetDirectory(), ec);
				if (!ec && !relative.empty() && relative.native()[0] != '.') return relative.generic_string();
			}
			return path.generic_string();
		}

		// A file of the Content Browser dropped on the last item
		void AcceptFile(bool (*accepts)(const std::string&), std::string& path) {
			if (!ImGui::BeginDragDropTarget()) return;
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
				if (!data->IsDirectory && accepts(Lower(data->Extension))) path = Stored(data->FilePath);
			}
			ImGui::EndDragDropTarget();
		}

		// The file button of an image / material: click to pick, drop from the Content Browser, right-click to clear
		void FileField(std::string& path, const char* empty, const char* filter, bool (*accepts)(const std::string&)) {
			const std::string name = path.empty() ? std::string(empty) : std::filesystem::path(path).stem().string();
			if (ImGui::Button(UI::FitText(name, 150.0f).c_str(), ImVec2(160.0f, 0.0f))) {
				const std::string file = FileDialogs::OpenFile(filter);
				if (!file.empty()) path = Stored(file);
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path.empty() ? "Click to pick a file, or drop one from the Content Browser" : (path + "\nRight-click to clear").c_str());
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) path.clear();
			AcceptFile(accepts, path);
		}

		// A material whose shading nodes make a mask: a Voronoi multiplied by a noise into the Base Color
		std::filesystem::path CreateMaskMaterial() {
			if (!Project::GetActive()) return {};
			const std::filesystem::path folder = Project::GetActiveAssetDirectory() / "Brushes";
			std::error_code ec;
			std::filesystem::create_directories(folder, ec);
			std::filesystem::path path = folder / "BrushMask.lumat";
			for (int i = 2; std::filesystem::exists(path); i++) path = folder / ("BrushMask" + std::to_string(i) + ".lumat");

			Ref<MaterialAsset> material = CreateRef<MaterialAsset>(path.stem().string());
			std::shared_ptr<Graph::NodeGraph> graph = material->EnsureNodeGraph();
			const Graph::Node* bsdfNode = graph->FindNodeByType(MaterialGraph::PrincipledBSDF);
			if (!bsdfNode) return {};
			const Graph::ID bsdf = bsdfNode->NodeID;
			const glm::vec2 at = bsdfNode->Position;
			const Graph::ID voronoi = graph->AddNode(MaterialGraph::VoronoiTexture, at + glm::vec2(-640.0f, -160.0f))->NodeID;
			const Graph::ID noise = graph->AddNode(MaterialGraph::NoiseTexture, at + glm::vec2(-640.0f, 140.0f))->NodeID;
			Graph::Node* mixNode = graph->AddNode(MaterialGraph::MixNode, at + glm::vec2(-300.0f, 0.0f));
			const Graph::ID mix = mixNode->NodeID;
			mixNode->Properties["Blending"] = "Multiply";
			mixNode->FindInput("Factor")->DefaultValue = glm::vec4(1.0f);
			auto out = [&](Graph::ID node, const char* name) { return graph->FindNode(node)->FindOutput(name)->PinID; };
			auto in = [&](Graph::ID node, const char* name) { return graph->FindNode(node)->FindInput(name)->PinID; };
			graph->Connect(out(voronoi, "Distance"), in(mix, "A"));
			graph->Connect(out(noise, "Fac"), in(mix, "B"));
			graph->Connect(out(mix, "Result"), in(bsdf, "Base Color"));
			material->SetNodeGraph(graph);
			material->RebuildGraph();
			return material->SaveToFile(path) ? path : std::filesystem::path();
		}

		std::filesystem::file_time_type FileTime(const std::string& stored) {
			std::error_code ec;
			const auto time = std::filesystem::last_write_time(Project::ResolveAssetPath(stored), ec);
			return ec ? std::filesystem::file_time_type{} : time;
		}
	}

	void SculptTextureBar::Draw(SculptSession& session, const ViewportRect& viewport, bool enabled) {
		m_Over = false;
		if (viewport.Size().x < 400.0f || viewport.Size().y < 200.0f) return;
		BrushTexture& texture = session.GetBrush().Texture;

		const float inner = ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.y;
		const ImVec2 origin(viewport.Min.x + 10.0f, viewport.Max.y - 10.0f - inner - kPadding * 2.0f);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->ChannelsSplit(2);
		draw->ChannelsSetCurrent(1);
		ImGui::PushID("##SculptTexture");
		ImGui::BeginDisabled(!enabled);

		// The mask: white is the full effect of the brush
		UpdatePreview(texture);
		const ImVec2 p(origin.x + kPadding, origin.y + kPadding);
		ImGui::SetCursorScreenPos(p);
		ImGui::Dummy(ImVec2(inner, inner));
		Tip(texture.Type == BrushTextureType::None ? "No texture: the brush acts evenly" : "Mask of the brush: white is the full effect, black none");
		if (m_Preview && texture.Type != BrushTextureType::None)
			draw->AddImage((ImTextureID)(intptr_t)m_Preview->GetRendererID(), p, ImVec2(p.x + inner, p.y + inner));
		else draw->AddRectFilled(p, ImVec2(p.x + inner, p.y + inner), IM_COL32(235, 235, 235, 255), 3.0f);
		draw->AddRect(p, ImVec2(p.x + inner, p.y + inner), IM_COL32(90, 90, 90, 255), 3.0f);

		ImGui::SameLine(0.0f, 8.0f);
		ImGui::BeginGroup();
		DrawSettings(texture);
		ImGui::EndGroup();
		const ImVec2 end(ImGui::GetItemRectMax().x + kPadding, origin.y + inner + kPadding * 2.0f);
		ImGui::EndDisabled();
		ImGui::PopID();

		draw->ChannelsSetCurrent(0);
		draw->AddRectFilled(origin, end, IM_COL32(30, 30, 30, 210), 6.0f);
		draw->AddRect(origin, end, IM_COL32(70, 70, 70, 160), 6.0f);
		draw->ChannelsMerge();
		m_Over = ImGui::IsMouseHoveringRect(origin, end);
	}

	void SculptTextureBar::DrawSettings(BrushTexture& texture) {
		auto next = [](float w) { ImGui::SameLine(0.0f, 8.0f); ImGui::SetNextItemWidth(w); };

		// Row 1: the kind of texture and how it is laid on the terrain
		ImGui::SetNextItemWidth(130.0f);
		if (ImGui::BeginCombo("##Type", BrushTextures::TypeName(texture.Type))) {
			for (int i = 0; i < static_cast<int>(BrushTextureType::Count); i++) {
				const auto type = static_cast<BrushTextureType>(i);
				if (ImGui::Selectable(BrushTextures::TypeName(type), type == texture.Type)) texture.Type = type;
			}
			ImGui::EndCombo();
		}
		Tip("Texture of the brush: a pattern that shapes every dab");

		if (texture.Type != BrushTextureType::None) {
			next(90.0f);
			if (ImGui::BeginCombo("##Mapping", BrushTextures::MappingName(texture.Mapping))) {
				for (int i = 0; i < static_cast<int>(BrushTextureMapping::Count); i++) {
					const auto mapping = static_cast<BrushTextureMapping>(i);
					if (ImGui::Selectable(BrushTextures::MappingName(mapping), mapping == texture.Mapping)) texture.Mapping = mapping;
				}
				ImGui::EndCombo();
			}
			Tip("World: the pattern stays on the terrain and strokes reveal it.\nBrush: it moves with the brush, one copy across the circle (stamps)");
			if (texture.Mapping == BrushTextureMapping::World) {
				next(100.0f);
				ImGui::DragFloat("##Tile", &texture.TileSize, 0.1f, 0.1f, 10000.0f, "Tile %.1f");
				Tip("Terrain units of one copy of the pattern");
			}
			if (texture.Type == BrushTextureType::Noise || texture.Type == BrushTextureType::Voronoi) {
				next(90.0f);
				ImGui::DragFloat("##Scale", &texture.Scale, 0.05f, 0.01f, 100.0f, "Scale %.2f");
				Tip("Features of the pattern per copy");
			}
			next(90.0f);
			ImGui::DragFloat("##Angle", &texture.Angle, 1.0f, -360.0f, 360.0f, "Angle %.0f");
			next(110.0f);
			UI::SliderFloat("##Contrast", &texture.Contrast, 0.0f, 4.0f, "Contrast %.2f");
			next(110.0f);
			UI::SliderFloat("##Amount", &texture.Amount, 0.0f, 1.0f, "Amount %.2f");
			Tip("How much the texture shapes the brush (0: not at all)");
			ImGui::SameLine(0.0f, 8.0f);
			UI::Checkbox("Invert", &texture.Invert);
		}

		// Row 2: where the pattern comes from, and the keys
		DrawSource(texture);
		ImGui::SameLine(0.0f, 16.0f);
		ImGui::AlignTextToFramePadding();
		if (!m_Problem.empty()) ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.35f, 1.0f), "%s", m_Problem.c_str());
		else ImGui::TextDisabled("%s", kKeys);
	}

	void SculptTextureBar::DrawSource(BrushTexture& texture) {
		auto next = [](float w) { ImGui::SameLine(0.0f, 8.0f); ImGui::SetNextItemWidth(w); };
		switch (texture.Type) {
			case BrushTextureType::Noise:
				ImGui::SetNextItemWidth(110.0f);
				UI::SliderFloat("##Detail", &texture.Detail, 0.0f, 8.0f, "Detail %.1f");
				next(120.0f);
				UI::SliderFloat("##Roughness", &texture.Roughness, 0.0f, 1.0f, "Roughness %.2f");
				break;
			case BrushTextureType::Voronoi:
				ImGui::SetNextItemWidth(130.0f);
				if (ImGui::BeginCombo("##Feature", kFeatures[std::clamp(texture.VoronoiFeature, 0, 2)])) {
					for (int i = 0; i < 3; i++) if (ImGui::Selectable(kFeatures[i], i == texture.VoronoiFeature)) texture.VoronoiFeature = i;
					ImGui::EndCombo();
				}
				Tip("Cells: domes.  Cracks: lines between the cells.  Second Cells: larger domes");
				next(130.0f);
				UI::SliderFloat("##Randomness", &texture.Randomness, 0.0f, 1.0f, "Randomness %.2f");
				break;
			case BrushTextureType::Image:
				FileField(texture.Path, "Pick an image", kImageFilter, IsImage);
				break;
			case BrushTextureType::Material: {
				FileField(texture.Path, "Pick a material", kMaterialFilter, [](const std::string& ext) { return ext == ".lumat"; });
				ImGui::SameLine(0.0f, 6.0f);
				ImGui::BeginDisabled(!Project::GetActive());
				if (ImGui::Button("New")) {
					const std::filesystem::path path = CreateMaskMaterial();
					if (!path.empty()) {
						texture.Path = Stored(path);
						if (OnEditMaterial) OnEditMaterial(path);
					}
				}
				Tip("A new material in Assets/Brushes with a Voronoi mixed with a noise: edit its nodes and the brush follows");
				ImGui::EndDisabled();
				ImGui::SameLine(0.0f, 6.0f);
				ImGui::BeginDisabled(texture.Path.empty());
				if (ImGui::Button("Edit Nodes") && OnEditMaterial) OnEditMaterial(Project::ResolveAssetPath(texture.Path));
				Tip("Open the material in the shading nodes: the color reaching its output is the mask (saved changes apply at once)");
				ImGui::EndDisabled();
				break;
			}
			default:
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled("Shape the brush with a pattern: noise, cells, an image or shading nodes");
				break;
		}
	}

	void SculptTextureBar::UpdatePreview(const BrushTexture& texture) {
		// What the preview depends on: the settings, and the file of an image / material
		const bool fromFile = texture.Type == BrushTextureType::Image || texture.Type == BrushTextureType::Material;
		const double now = ImGui::GetTime();
		std::string key = std::to_string(static_cast<int>(texture.Type)) + "|" + std::to_string(static_cast<int>(texture.Mapping)) + "|" +
			std::to_string(texture.TileSize) + "|" + std::to_string(texture.Scale) + "|" + std::to_string(texture.Angle) + "|" +
			std::to_string(texture.Offset.x) + "|" + std::to_string(texture.Offset.y) + "|" + std::to_string(texture.Contrast) + "|" +
			std::to_string(texture.Amount) + "|" + std::to_string(texture.Invert) + "|" + std::to_string(texture.Detail) + "|" +
			std::to_string(texture.Roughness) + "|" + std::to_string(texture.VoronoiFeature) + "|" + std::to_string(texture.Randomness) + "|" + texture.Path;
		if (fromFile && !texture.Path.empty()) {
			// The file is looked at twice a second (saved node edits show up)
			if (key == m_SettingsKey && now - m_PreviewCheck < 0.5) return;
			m_SettingsKey = key;
			m_PreviewCheck = now;
			key += "|" + std::to_string(FileTime(texture.Path).time_since_epoch().count());
		}
		else m_SettingsKey = key;
		if (key == m_PreviewKey) return;
		m_PreviewKey = key;

		m_Problem.clear();
		const std::shared_ptr<const BrushTextures::Sampler> sampler = BrushTextures::Prepare(texture);
		if (!sampler) return;
		m_Problem = sampler->Problem();

		// One copy of the pattern: the brush's circle, or one tile of the terrain
		std::vector<uint8_t> pixels(static_cast<size_t>(kPreviewSize) * kPreviewSize * 4);
		for (int y = 0; y < kPreviewSize; y++)
			for (int x = 0; x < kPreviewSize; x++) {
				const glm::vec2 uv((x + 0.5f) / kPreviewSize, 1.0f - (y + 0.5f) / kPreviewSize);
				const glm::vec2 local = texture.Mapping == BrushTextureMapping::Brush ? uv * 2.0f - 1.0f : uv * texture.TileSize;
				const float v = std::clamp(sampler->At(local, glm::vec2(0.0f), 1.0f), 0.0f, 1.0f);
				uint8_t* p = &pixels[(static_cast<size_t>(y) * kPreviewSize + x) * 4];
				p[0] = p[1] = p[2] = static_cast<uint8_t>(v * 255.0f + 0.5f);
				p[3] = 255;
			}
		if (!m_Preview) m_Preview = Texture2D::Create(kPreviewSize, kPreviewSize);
		m_Preview->SetData(pixels.data(), static_cast<uint32_t>(pixels.size()));
	}

}
