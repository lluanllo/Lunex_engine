#include "stpch.h"
#include "SourceFileWatch.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Graph/ImageSampler.h"
#include "Graph/NodeGraph.h"
#include "Project/Project.h"
#include "Renderer/Textures/TextureLibrary.h"
#include "Scene/Components/GeometryComponents.h"
#include "Scene/Scene.h"

#include <chrono>
#include <fstream>
#include <sstream>

namespace Lunex {

	namespace fs = std::filesystem;

	namespace {
		constexpr float kPeriod = 1.0f;

		template<typename T>
		bool IsReady(const std::future<T>& result) { return result.valid() && result.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
	}

	std::vector<SourceFileWatch::File> SourceFileWatch::InUse() {
		std::unordered_map<std::string, File> textures;
		for (const TextureLibrary::LoadedFile& texture : TextureLibrary::LoadedFiles()) {
			File& file = textures[texture.Path];
			file.Path = texture.Path;
			(texture.Color ? file.Color : file.Data) = true;
		}
		std::unordered_map<std::string, const File*> known;   // (each part writes the same path its way)
		for (const auto& [path, file] : textures) known[fs::path(path).generic_string()] = &file;
		std::vector<std::string> sampled;
		for (const std::string& path : Graph::ImageSampler::LoadedFiles()) if (!known.contains(fs::path(path).generic_string())) sampled.push_back(path);
		for (const std::string& path : sampled) textures[path].Path = path;
		std::vector<File> files;
		files.reserve(textures.size());
		for (auto& [path, file] : textures) files.push_back(std::move(file));
		for (const Ref<MaterialAsset>& material : MaterialRegistry::Get().GetAllMaterials())
			if (!material->GetPath().empty()) files.push_back({ material->GetPath().string(), Kind::Material });
		return files;
	}

	void SourceFileWatch::Reset() {
		m_Seen.clear();
		m_Changed.clear();
		m_Looking = {};
		m_Preparing = {};
	}

	void SourceFileWatch::Update(float deltaSeconds, Scene* scene) {
		m_Timer += deltaSeconds;
		if (IsReady(m_Looking)) Compare(m_Looking.get());
		if (IsReady(m_Preparing)) for (const File& file : m_Preparing.get()) ReadTexture(file, scene);

		if (!m_Changed.empty() && !m_Preparing.valid()) {
			// Compressing a big image takes a second: here only what is ready is taken
			m_Preparing = std::async(std::launch::async, [files = std::move(m_Changed), cache = TextureLibrary::CacheDirectory()] {
				std::vector<std::string> paths;
				std::vector<uint8_t> colors;
				for (const File& file : files) {
					if (file.Data) { paths.push_back(file.Path); colors.push_back(0); }
					if (file.Color) { paths.push_back(file.Path); colors.push_back(1); }
				}
				TextureLibrary::PrepareFiles(paths, colors, cache);
				return files;
			});
			m_Changed.clear();
		}

		if (m_Timer < kPeriod || m_Looking.valid()) return;
		m_Timer = 0.0f;
		m_Looking = std::async(std::launch::async, [files = InUse()]() mutable {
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
			const auto [it, isNew] = m_Seen.try_emplace(file.Path, Seen{ file.Time, file.Time });
			Seen& seen = it->second;
			if (isNew || file.Time == seen.Time) { seen.Changed = file.Time; continue; }
			// Programs write in several goes: once it is the same twice
			if (file.Time != seen.Changed) { seen.Changed = file.Time; continue; }
			seen.Time = file.Time;
			if (file.What == Kind::Material) ReadMaterial(file);
			else m_Changed.push_back(file);
		}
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
		const bool sampled = ReadInGeometry(file.Path, scene);
		if (!TextureLibrary::Reload(file.Path) && !sampled) return;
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
