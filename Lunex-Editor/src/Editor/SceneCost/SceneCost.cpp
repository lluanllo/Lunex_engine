#include "stpch.h"
#include "SceneCost.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Renderer/Quality.h"
#include "Renderer/Shadows/ShadowSystem.h"
#include "Renderer/Texture.h"
#include "RHI/RHI.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Components.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace Lunex {

	namespace {
		std::string FileName(const std::string& path) {
			const size_t slash = path.find_last_of("/\\");
			return slash == std::string::npos ? path : path.substr(slash + 1);
		}

		// With its folder: libraries call every color map the same
		std::string TextureName(const std::string& path) {
			const size_t slash = path.find_last_of("/\\");
			if (slash == std::string::npos || slash == 0) return path;
			const size_t folder = path.find_last_of("/\\", slash - 1);
			return folder == std::string::npos ? path : path.substr(folder + 1);
		}

		std::string Megabytes(uint64_t bytes) {
			char text[32];
			snprintf(text, sizeof(text), "%.0f MB", static_cast<double>(bytes) / (1 << 20));
			return text;
		}

		// Entities with the same file share a model; primitives and generated geometry are models of their own
		std::string ModelName(const MeshComponent& mesh) {
			if (mesh.Generated) return {};
			if (!mesh.MeshAssetPath.empty()) return FileName(mesh.MeshAssetPath);
			if (!mesh.FilePath.empty()) return FileName(mesh.FilePath);
			switch (mesh.Type) {
			case ModelType::Cube: return "Cube";
			case ModelType::Sphere: return "Sphere";
			case ModelType::Plane: return "Plane";
			case ModelType::Cylinder: return "Cylinder";
			default: return {};
			}
		}

		void MeasureModel(SceneCost::Model& row, const Model& model) {
			row.Skinned = model.IsSkinned();
			for (const Ref<Mesh>& mesh : model.GetMeshes()) {
				if (!mesh) continue;
				row.Submeshes++;
				row.Triangles += mesh->GetIndices().size() / 3;
				row.Bytes += mesh->GetVertices().size() * sizeof(Vertex) + mesh->GetIndices().size() * sizeof(uint32_t);
			}
		}

		void AddTextures(const MaterialAsset& material, std::unordered_set<const Texture2D*>& out) {
			if (auto* graph = material.GetGraphRuntime()) {
				for (const Ref<Texture2D>& texture : graph->GetTextures()) if (texture) out.insert(texture.get());
				return;
			}
			for (const Ref<Texture2D>& texture : { material.GetAlbedoMap(), material.GetNormalMap(), material.GetMetallicMap(), material.GetRoughnessMap(),
				material.GetSpecularMap(), material.GetEmissionMap(), material.GetAOMap(), material.GetLayeredTextureConfig().Texture })
				if (texture) out.insert(texture.get());
			for (const DetailNormalMap& detail : material.GetDetailNormalMaps()) if (detail.Texture) out.insert(detail.Texture.get());
		}

		void CountMeshes(Scene& scene, SceneCost& cost) {
			std::unordered_map<std::string, size_t> modelOf;
			std::unordered_map<const Texture2D*, size_t> imageOf;
			for (auto e : scene.GetAllEntitiesWith<IDComponent, MeshComponent>()) {
				Entity entity{ e, &scene };
				const MeshComponent& mesh = entity.GetComponent<MeshComponent>();
				if (!mesh.MeshModel) continue;
				std::string name = ModelName(mesh);
				const bool own = name.empty();
				if (own) name = entity.GetComponent<TagComponent>().Tag + " (generated)";
				// (two folders may have files of the same name)
				const std::string key = own ? "#" + std::to_string(static_cast<uint64_t>(entity.GetUUID())) : mesh.MeshAssetPath + mesh.FilePath + "|" + name;
				const auto [at, added] = modelOf.try_emplace(key, cost.Models.size());
				if (added) {
					cost.Models.push_back({ name });
					MeasureModel(cost.Models.back(), *mesh.MeshModel);
				}
				cost.Models[at->second].Users.push_back(entity);

				std::unordered_set<const Texture2D*> textures;
				const MaterialComponent* material = entity.HasComponent<MaterialComponent>() ? &entity.GetComponent<MaterialComponent>() : nullptr;
				if (mesh.HasPerSubmeshMaterials() && (!material || material->IsDefaultMaterial())) {
					for (const Ref<MaterialAsset>& m : mesh.SubmeshMaterials()) if (m) AddTextures(*m, textures);
				}
				else if (material && material->Instance && material->Instance->GetBaseAsset()) AddTextures(*material->Instance->GetBaseAsset(), textures);
				for (const Texture2D* texture : textures) {
					const auto [image, isNew] = imageOf.try_emplace(texture, cost.Images.size());
					if (isNew) {
						SceneCost::Image row;
						row.Path = texture->GetPath();
						row.Name = row.Path.empty() ? "(made by the engine)" : TextureName(row.Path);
						row.Width = texture->GetWidth();
						row.Height = texture->GetHeight();
						if (const auto* rhi = texture->GetRHITexture()) {
							row.Bytes = rhi->GetGPUMemorySize();
							row.Compressed = RHI::IsCompressedFormat(rhi->GetFormat());
						}
						cost.Images.push_back(std::move(row));
					}
					cost.Images[image->second].Users.push_back(entity);
				}
			}
		}

		void CountLights(Scene& scene, SceneCost& cost) {
			const ShadowConfig shadows = Quality::Shadows(ShadowSystem::Get().GetConfig());
			const bool shadowsOn = ShadowSystem::Get().IsEnabled();
			for (auto e : scene.GetAllEntitiesWith<IDComponent, LightComponent>()) {
				Entity entity{ e, &scene };
				const LightComponent& light = entity.GetComponent<LightComponent>();
				SceneCost::Light row{ entity.GetComponent<TagComponent>().Tag };
				row.Owner = entity;
				const bool casts = shadowsOn && light.GetCastShadows();
				switch (light.GetType()) {
				case LightType::Directional: row.Kind = "Directional"; row.ShadowMaps = casts ? shadows.CSMCascadeCount : 0; break;
				case LightType::Spot: row.Kind = "Spot"; row.Range = light.GetRange(); row.ShadowMaps = casts ? 1 : 0; break;
				default: row.Kind = "Point"; row.Range = light.GetRange(); row.ShadowMaps = casts ? 6 : 0; break;
				}
				if (light.GetType() != LightType::Directional) cost.LocalShadowMaps += row.ShadowMaps;
				cost.Lights.push_back(std::move(row));
			}
		}

		// Only what the counts themselves show
		void GiveAdvice(SceneCost& cost) {
			if (!cost.Models.empty()) {
				const SceneCost::Model& top = cost.Models.front();
				const uint64_t share = cost.Triangles ? top.TotalTriangles() * 100 / cost.Triangles : 0;
				if (cost.Triangles > 500000 && share >= 25)
					cost.Advice.push_back(top.Name + " has " + std::to_string(share) + "% of the triangles of the scene. The camera has no levels of detail: a lighter model is the only way to draw fewer.");
				const auto parts = std::max_element(cost.Models.begin(), cost.Models.end(), [](const auto& a, const auto& b) { return a.TotalDraws() < b.TotalDraws(); });
				if (parts->Submeshes >= 8 && parts->TotalDraws() * 4 >= cost.Draws)
					cost.Advice.push_back(parts->Name + " is drawn in " + std::to_string(parts->Submeshes) + " pieces each time, " + std::to_string(parts->TotalDraws()) +
						" draw calls in all: fewer materials in the model means fewer pieces.");
			}
			uint64_t raw = 0;
			uint32_t rawCount = 0;
			for (const SceneCost::Image& image : cost.Images)
				if (!image.Compressed && image.Bytes >= (4u << 20)) { raw += image.Bytes; rawCount++; }
			if (rawCount) cost.Advice.push_back(std::to_string(rawCount) + " large textures are not compressed (" + Megabytes(raw) + "): BC7 takes a quarter of that.");
			uint64_t big = 0;
			for (const SceneCost::Image& image : cost.Images) if (std::max(image.Width, image.Height) >= 4096) big += image.Bytes;
			if (big >= (64u << 20)) cost.Advice.push_back("Textures of 4096 pixels or more take " + Megabytes(big) + ": at half the size, a quarter.");
			// The atlas halves its tiles down to a sixteenth of its side: 256 of them
			if (cost.LocalShadowMaps > 256)
				cost.Advice.push_back("The point and spot lights want " + std::to_string(cost.LocalShadowMaps) + " shadow maps and 256 fit at once: seen together, the farthest lights have no shadow.");
		}
	}

	SceneCost SceneCost::Count(Scene& scene) {
		SceneCost cost;
		CountMeshes(scene, cost);
		CountLights(scene, cost);
		for (const Model& model : cost.Models) {
			cost.Triangles += model.TotalTriangles();
			cost.Draws += model.TotalDraws();
			cost.ModelBytes += model.Bytes;
		}
		for (const Image& image : cost.Images) cost.ImageBytes += image.Bytes;
		std::sort(cost.Models.begin(), cost.Models.end(), [](const Model& a, const Model& b) { return a.TotalTriangles() > b.TotalTriangles(); });
		std::sort(cost.Images.begin(), cost.Images.end(), [](const Image& a, const Image& b) { return a.Bytes > b.Bytes; });
		std::sort(cost.Lights.begin(), cost.Lights.end(), [](const Light& a, const Light& b) { return a.ShadowMaps > b.ShadowMaps; });
		GiveAdvice(cost);
		return cost;
	}

}
