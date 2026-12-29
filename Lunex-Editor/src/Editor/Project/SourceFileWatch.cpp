#include "stpch.h"
#include "SourceFileWatch.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Graph/ImageSampler.h"
#include "Graph/NodeGraph.h"
#include "Project/Project.h"
#include "Renderer/EnvironmentMap.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/Textures/TextureLibrary.h"
#include "Resources/Mesh/ModelData.h"
#include "Scene/Components/GeometryComponents.h"
#include "Scene/Components/MeshComponents.h"
#include "Scene/Scene.h"
#include "Scene/World/World.h"

#include <chrono>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		constexpr float kPeriod = 1.0f;

		template<typename T>
		bool IsReady(const std::future<T>& result) { return result.valid() && result.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
	}

	std::vector<SourceFileWatch::File> SourceFileWatch::InUse(Scene* scene) {
		std::unordered_map<std::string, File> textures;
		const auto entry = [&textures](const std::string& path) -> File& {
			File& file = textures[fs::path(path).lexically_normal().generic_string()];   // (each part writes the same path its way)
			if (file.Path.empty()) file.Path = path;
			return file;
		};
		for (const TextureLibrary::LoadedFile& texture : TextureLibrary::LoadedFiles()) (texture.Color ? entry(texture.Path).Color : entry(texture.Path).Data) = true;
		// (of the project: icons and thumbnails are the editor's)
		const std::string assets = Project::GetActive() ? Project::GetActive()->GetAssetDirectory().lexically_normal().generic_string() : std::string();
		for (const std::string& path : TextureLibrary::TrackedFiles())
			if (!assets.empty() && fs::path(path).lexically_normal().generic_string().starts_with(assets)) entry(path).Whole = true;
		if (const Ref<EnvironmentMap> sky = SkyboxRenderer::GetGlobalEnvironment(); sky && !sky->GetPath().empty()) entry(sky->GetPath()).Whole = true;
		for (const std::string& path : Graph::ImageSampler::LoadedFiles()) entry(path);
		if (const std::string clouds = World::Get().GetCloudMapPath(); !clouds.empty()) entry(Project::ResolveAssetPath(clouds).string());
		std::vector<File> files;
		files.reserve(textures.size());
		for (auto& [path, file] : textures) files.push_back(std::move(file));
		for (const Ref<MaterialAsset>& material : MaterialRegistry::Get().GetAllMaterials())
			if (!material->GetPath().empty()) files.push_back({ material->GetPath().string(), Kind::Material });
		if (!scene) return files;
		std::unordered_set<const MeshAsset*> meshes;
		auto view = scene->GetAllEntitiesWith<MeshComponent>();
		for (auto e : view) {
			const Ref<MeshAsset>& mesh = view.get<MeshComponent>(e).Asset;
			if (!mesh || mesh->GetPath().empty() || mesh->GetSourcePath().empty() || !meshes.insert(mesh.get()).second) continue;
			File file{ mesh->GetSourcePath().string(), Kind::Model };
			file.Asset = mesh->GetPath().string();
			files.push_back(std::move(file));
		}
		return files;
	}

	void SourceFileWatch::Reset() {
		m_Seen.clear();
		m_Changed.clear();
		m_Looking = {};
		m_Preparing = {};
		m_ChangedModels.clear();
		m_Reading = {};
	}

	void SourceFileWatch::Update(float deltaSeconds, Scene* scene, bool editing) {
		m_Timer += deltaSeconds;
		if (IsReady(m_Looking)) Compare(m_Looking.get());
		if (IsReady(m_Preparing)) for (const File& file : m_Preparing.get()) ReadTexture(file, scene);
		if (editing) {
			if (IsReady(m_Reading)) for (ReadModel& read : m_Reading.get()) TakeModel(read);
			ReadModels();
		}

		if (!m_Changed.empty() && !m_Preparing.valid()) {
			// Compressing a big image takes a second: here only what is ready is taken
			m_Preparing = std::async(std::launch::async, [files = std::move(m_Changed), cache = TextureLibrary::CacheDirectory()]() mutable {
				std::vector<std::string> paths;
				std::vector<uint8_t> colors;
				for (const File& file : files) {
					if (file.Data) { paths.push_back(file.Path); colors.push_back(0); }
					if (file.Color) { paths.push_back(file.Path); colors.push_back(1); }
				}
				TextureLibrary::PrepareFiles(paths, colors, cache);
				for (File& file : files)
					if (file.Whole) file.Image = std::make_shared<Texture2D::DecodedImage>(Texture2D::DecodeFromFile(file.Path));
				return std::move(files);
			});
			m_Changed.clear();
		}

		if (m_Timer < kPeriod || m_Looking.valid()) return;
		m_Timer = 0.0f;
		m_Looking = std::async(std::launch::async, [files = InUse(scene)]() mutable {
			std::error_code error;
			for (File& file : files) {
				file.Time = fs::last_write_time(file.Path, error);
				if (error) file.Time = {};
			}
			return std::move(files);
		});
	}

	void SourceFileWatch::Compare(const std::vector<File>& files) {
		for (const File& file : files) {
			if (file.Time == fs::file_time_type{}) continue;   // not there now: what is loaded stays
			const auto [it, isNew] = m_Seen.try_emplace(file.Path + '|' + file.Asset, Seen{ file.Time, file.Time });
			Seen& seen = it->second;
			if (isNew || file.Time == seen.Time) { seen.Changed = file.Time; continue; }
			// Programs write in several goes: once it is the same twice
			if (file.Time != seen.Changed) { seen.Changed = file.Time; continue; }
			seen.Time = file.Time;
			if (file.What == Kind::Material) ReadMaterial(file);
			else if (file.What == Kind::Model) m_ChangedModels.push_back(file);
			else m_Changed.push_back(file);
		}
	}

	void SourceFileWatch::ReadModels() {
		if (m_ChangedModels.empty() || m_Reading.valid()) return;
		std::vector<std::pair<File, std::function<Ref<ModelData>()>>> work;
		for (File& file : m_ChangedModels)
			if (const Ref<MeshAsset> mesh = MeshAsset::LoadFromFile(file.Asset)) work.emplace_back(file, MeshAsset::Reader(file.Path, mesh->GetImportSettings()));
		m_ChangedModels.clear();
		if (work.empty()) return;
		// (one after the other: two assets of the same file write the same entry of the cache)
		m_Reading = std::async(std::launch::async, [work = std::move(work)] {
			std::vector<ReadModel> read;
			for (const auto& [file, reader] : work) read.push_back({ file, reader ? reader() : nullptr });
			return read;
		});
	}

	void SourceFileWatch::TakeModel(ReadModel& read) {
		const std::string name = fs::path(read.Source.Path).filename().string();
		if (!read.Data || read.Data->Meshes.empty()) {
			LNX_LOG_WARN("{0} has changed, but it could not be read: the model stays as it was", name);
			return;
		}
		// Another object: who loads it from now on gets this one too
		const Ref<MeshAsset> mesh = MeshAsset::LoadShared(read.Source.Asset);
		if (!mesh) return;
		mesh->Accept(std::move(read.Data));
		if (!mesh->GetModel()) return;
		LNX_LOG_INFO("Model read again: {0}", name);
		if (OnModel) OnModel(mesh);
	}

	bool SourceFileWatch::ReadInGeometry(const std::string& path, Scene* scene) {
		if (!scene) return false;
		const std::string name = fs::path(path).filename().string();
		std::unordered_map<std::string, bool> graphs;   // whether each one names the image, also inside its groups
		bool any = false;
		auto view = scene->GetAllEntitiesWith<GeometryNodesComponent>();
		for (auto e : view) {
			auto& nodes = view.get<GeometryNodesComponent>(e);
			if (nodes.GraphPath.empty()) continue;
			const auto [it, isNew] = graphs.try_emplace(nodes.GraphPath, false);
			if (isNew) {
				const auto asset = GeometryNodes::GeometryNodesAsset::GetOrLoad(Project::ResolveAssetPath(nodes.GraphPath));
				it->second = asset && asset->FileText().find(name) != std::string::npos;
			}
			if (!it->second) continue;
			nodes.State.Key = 0;   // evaluated again
			any = true;
		}
		return any;
	}

	void SourceFileWatch::ReadTexture(const File& file, Scene* scene) {
		if (file.Image && !file.Image->IsValid()) return;   // (the log says why): what is loaded stays
		bool shown = ReadInGeometry(file.Path, scene);
		shown |= TextureLibrary::Reload(file.Path);
		if (file.Image) shown |= TextureLibrary::ReloadTracked(*file.Image);
		shown |= World::Get().ReloadImage(file.Path);
		if (!shown) return;
		LNX_LOG_INFO("Image read again: {0}", fs::path(file.Path).filename().string());
		// What was made from its pixels (the light of a material that glows) is made again
		for (const Ref<MaterialAsset>& material : MaterialRegistry::Get().GetAllMaterials()) {
			const auto* runtime = material->GetGraphRuntime();
			if (!runtime || !material->GetNodeGraph()) continue;
			for (const Ref<Texture2D>& texture : runtime->GetTextures())
				if (texture && texture->GetPath() == file.Path) { material->GetNodeGraph()->Touch(); break; }
		}
	}

	void SourceFileWatch::ReadMaterial(const File& file) {
		const Ref<MaterialAsset> material = MaterialRegistry::Get().GetMaterialByPath(file.Path);
		if (!material) return;
		std::stringstream text;
		text << std::ifstream(file.Path).rdbuf();
		if (text.str() == material->FileText()) return;   // saved here
		const std::string name = fs::path(file.Path).filename().string();
		if (material->IsDirty()) {
			LNX_LOG_WARN("{0} was changed by another program, and it has changes here that are not saved: these stay. Saving it writes over the others", name);
			return;
		}
		if (material->Reload()) LNX_LOG_INFO("Material read again: {0}", name);
	}

}
