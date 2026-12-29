#include "stpch.h"
#include "MaterialEmission.h"
#include "Project/Project.h"

#include "MaterialAsset.h"
#include "MaterialGraphCompiler.h"
#include "MaterialGraphPreview.h"
#include "Resources/Mesh/Mesh.h"
#include "RHI/RHI.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Renderer/Texture.h"

#include <glm/gtc/packing.hpp>

#include <glad/glad.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>

namespace Lunex {

	namespace {
		struct Entry {
			std::weak_ptr<MaterialAsset> Asset;
			MaterialEmission::Overrides Overrides;
			uint64_t Version = 0;            // graph version + overrides of the last bake
			uint64_t Wanted = 0;
			bool Queued = false, InFlight = false, Animated = false;
			std::chrono::steady_clock::time_point BakedAt{};
			std::shared_ptr<MaterialGraph::NodePreviewRenderer> Renderer;
			Ref<const EmissionMap> Map;
			uint64_t LastUsed = 0;
		};

		// Leaked on purpose: they own GPU objects, gone before static destruction
		std::unordered_map<uint64_t, std::shared_ptr<Entry>>& Entries() { static auto& e = *new std::unordered_map<uint64_t, std::shared_ptr<Entry>>(); return e; }
		std::deque<std::shared_ptr<Entry>>& Queue() { static auto& q = *new std::deque<std::shared_ptr<Entry>>(); return q; }
		uint64_t s_Frame = 0;

		void HashValue(uint64_t& h, uint64_t v) { h ^= v; h *= 1099511628211ull; }
		uint64_t HashOverrides(const MaterialEmission::Overrides& overrides) {
			uint64_t h = 14695981039346656037ull, sum = 0;
			// Order independent: the map has none
			for (const auto& [name, value] : overrides) {
				uint64_t e = std::hash<std::string>()(name);
				for (int i = 0; i < 4; i++) HashValue(e, std::hash<float>()(value[i]));
				sum += e;
			}
			HashValue(h, sum);
			return h;
		}

		uint64_t NextMapID() { static uint64_t s_NextID = 1; return s_NextID++; }

		// The preview template stores pow(c, 1 / 2.2) in 8 bits; the graph writes c = e / (1 + e)
		Ref<const EmissionMap> Decode(const std::vector<uint8_t>& pixels, uint32_t w, uint32_t h) {
			auto map = CreateRef<EmissionMap>();
			map->ID = NextMapID();
			map->Pixels.resize(static_cast<size_t>(EmissionMap::kSize) * EmissionMap::kSize);
			for (int y = 0; y < EmissionMap::kSize; y++)
				for (int x = 0; x < EmissionMap::kSize; x++) {
					const size_t src = (static_cast<size_t>(y * h / EmissionMap::kSize) * w + x * w / EmissionMap::kSize) * 4;
					glm::vec3 c(0.0f);
					for (int k = 0; k < 3; k++) {
						const float v = std::min(std::pow(pixels[src + k] / 255.0f, 2.2f), 0.99f);
						c[k] = v / (1.0f - v);
					}
					map->Pixels[static_cast<size_t>(y) * EmissionMap::kSize + x] = c;
					if (c.x + c.y + c.z > 0.01f) map->Black = false;
				}
			return map;
		}
	}

	glm::vec3 EmissionMap::Sample(glm::vec2 uv) const {
		uv = uv * glm::vec2(UV.x, UV.y) + glm::vec2(UV.z, UV.w);
		uv -= glm::floor(uv);
		const int x = std::clamp(static_cast<int>(uv.x * kSize), 0, kSize - 1), y = std::clamp(static_cast<int>(uv.y * kSize), 0, kSize - 1);
		return Pixels[static_cast<size_t>(y) * kSize + x];
	}

	Ref<const EmissionMap> MaterialEmission::Get(const Ref<MaterialAsset>& asset, const Overrides* overrides) {
		if (!asset || !asset->UsesNodeGraph()) return nullptr;
		if (overrides && overrides->empty()) overrides = nullptr;
		// Materials without their own values share the bake of the asset
		uint64_t key = reinterpret_cast<uint64_t>(asset.get());
		HashValue(key, reinterpret_cast<uint64_t>(overrides));
		auto& slot = Entries()[key];
		if (!slot || slot->Asset.lock() != asset) {
			slot = std::make_shared<Entry>();
			slot->Asset = asset;
		}
		slot->LastUsed = s_Frame;
		uint64_t wanted = asset->GetNodeGraph()->GetVersion() + 1;
		if (overrides) HashValue(wanted, HashOverrides(*overrides));
		const bool due = slot->Animated && std::chrono::steady_clock::now() - slot->BakedAt > std::chrono::milliseconds(150);
		if ((slot->Version != wanted || due) && !slot->Queued && !slot->InFlight) {
			slot->Wanted = wanted;
			slot->Overrides = overrides ? *overrides : Overrides{};
			slot->Queued = true;
			Queue().push_back(slot);
		}
		return slot->Map;
	}

	void MaterialEmission::Process() {
		s_Frame++;
		if ((s_Frame & 1023) == 0)
			std::erase_if(Entries(), [](const auto& e) { return e.second->LastUsed + 4096 < s_Frame && !e.second->InFlight && !e.second->Queued; });

		const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
		for (int budget = 2; budget > 0 && !Queue().empty(); budget--) {
			std::shared_ptr<Entry> entry = Queue().front();
			Queue().pop_front();
			entry->Queued = false;
			entry->Version = entry->Wanted;
			entry->BakedAt = std::chrono::steady_clock::now();
			Ref<MaterialAsset> asset = entry->Asset.lock();
			MaterialGraph::GraphRuntime* runtime = asset ? asset->GetGraphRuntime() : nullptr;
			if (!runtime || !runtime->GetCompiled().IsValid()) continue;
			std::vector<glm::vec4> params;
			std::vector<Ref<Texture2D>> textures;
			runtime->GatherData(*asset->GetNodeGraph(), &entry->Overrides, params, textures);
			const std::string& graph = runtime->GetCompiled().Code;
			const size_t body = graph.rfind("LnxBSDF lnx_evaluate_graph()");
			entry->Animated = body != std::string::npos && graph.find("u_GraphParams[0].x", body) != std::string::npos;

			if (!entry->Renderer) entry->Renderer = std::make_shared<MaterialGraph::NodePreviewRenderer>(EmissionMap::kSize);
			const uint32_t texture = entry->Renderer->RenderSingle(
				graph + "\nvec4 lnx_preview(int target) { LnxBSDF b = lnx_evaluate_graph(); vec3 e = max(b.Emission, vec3(0.0)); return vec4(e / (1.0 + e), 1.0); }\n",
				runtime->GetCompiled().CodeHash ^ 0x9E3779B97F4A7C15ull, std::move(params), std::move(textures));
			if (!texture) continue;   // does not compile outside the scene passes: no light from it

			if (vulkan) {
				entry->InFlight = true;
				std::weak_ptr<Entry> weak = entry;
				if (!VulkanSceneRenderer::Get().ReadNodePreviews(entry->Renderer.get(), [weak](std::vector<uint8_t>&& pixels, uint32_t w, uint32_t h) {
					if (auto e = weak.lock()) { e->InFlight = false; e->Map = Decode(pixels, w, h); }
				})) entry->InFlight = false;
			}
			else {
				std::vector<uint8_t> pixels(static_cast<size_t>(EmissionMap::kSize) * EmissionMap::kSize * 4);
				glGetTextureImage(texture, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
				entry->Map = Decode(pixels, EmissionMap::kSize, EmissionMap::kSize);
			}
		}
	}

	Ref<const EmissionMap> MaterialEmission::ImageMap(const std::string& stored, const glm::vec3& scale, const glm::vec4& uvTilingOffset) {
		const std::string path = Project::ResolveAssetPath(stored).string();
		struct Key {
			std::string Path; glm::vec3 Scale; glm::vec4 UV;
			bool operator==(const Key&) const = default;
		};
		struct Hash {
			size_t operator()(const Key& k) const {
				size_t h = std::hash<std::string>()(k.Path);
				for (int i = 0; i < 3; i++) h = h * 31 + std::hash<float>()(k.Scale[i]);
				for (int i = 0; i < 4; i++) h = h * 31 + std::hash<float>()(k.UV[i]);
				return h;
			}
		};
		// The image of a file once (its maps differ only in color and tiling)
		static std::unordered_map<std::string, std::shared_ptr<std::vector<glm::vec3>>> s_Images;
		static std::unordered_map<Key, Ref<const EmissionMap>, Hash> s_Maps;
		const glm::vec4 uv = (uvTilingOffset.x == 0.0f && uvTilingOffset.y == 0.0f) ? glm::vec4(1.0f, 1.0f, 0.0f, 0.0f) : uvTilingOffset;
		const Key key{ path, scale, uv };
		if (auto it = s_Maps.find(key); it != s_Maps.end()) return it->second;
		if (s_Maps.size() > 256) s_Maps.clear();
		if (s_Images.size() > 64) s_Images.clear();

		auto& image = s_Images[path];
		if (!image) {
			image = std::make_shared<std::vector<glm::vec3>>();
			// Same rows as the GPU texture (flipped on load: row 0 = v 0); 8 bit colors as the shader reads them
			const Texture2D::DecodedImage d = Texture2D::DecodeFromFile(path);
			if (d.IsValid()) {
				constexpr int n = EmissionMap::kSize;
				image->assign(static_cast<size_t>(n) * n, glm::vec3(0.0f));
				std::vector<int> count(static_cast<size_t>(n) * n, 0);
				const int step = std::max(1, std::min(d.Width, d.Height) / (n * 4));
				for (int y = 0; y < d.Height; y += step)
					for (int x = 0; x < d.Width; x += step) {
						const size_t at = static_cast<size_t>(y) * d.Width + x;
						glm::vec3 c;
						if (d.HighDynamicRange) {
							const uint16_t* p = reinterpret_cast<const uint16_t*>(d.Pixels.data()) + at * 4;
							c = glm::vec3(glm::unpackHalf1x16(p[0]), glm::unpackHalf1x16(p[1]), glm::unpackHalf1x16(p[2]));
						}
						else {
							const uint8_t* p = d.Pixels.data() + at * d.Channels;
							c = d.Channels >= 3 ? glm::vec3(p[0], p[1], p[2]) / 255.0f : glm::vec3(p[0] / 255.0f);
							c = glm::pow(c, glm::vec3(2.2f));
						}
						const size_t cell = static_cast<size_t>(y * n / d.Height) * n + static_cast<size_t>(x * n / d.Width);
						(*image)[cell] += c;
						count[cell]++;
					}
				for (size_t i = 0; i < image->size(); i++) if (count[i]) (*image)[i] /= static_cast<float>(count[i]);
			}
		}
		Ref<const EmissionMap> result;
		if (!image->empty()) {
			auto map = CreateRef<EmissionMap>();
			map->ID = NextMapID();
			map->UV = uv;
			map->Pixels.resize(image->size());
			for (size_t i = 0; i < image->size(); i++) {
				map->Pixels[i] = (*image)[i] * scale;
				if (map->Pixels[i].x + map->Pixels[i].y + map->Pixels[i].z > 0.01f) map->Black = false;
			}
			result = map;
		}
		return s_Maps[key] = result;
	}

	// ============================================================================
	// MESH REGION
	// ============================================================================

	EmissiveRegion MaterialEmission::RegionOf(const std::vector<Ref<Mesh>>& meshes, const Ref<const EmissionMap>& map) {
		EmissiveRegion region;
		if (!map || map->Black || meshes.empty()) return region;
		struct Key { const Mesh* M; uint64_t Map; size_t Count; bool operator==(const Key&) const = default; };
		struct Hash { size_t operator()(const Key& k) const { return std::hash<const void*>()(k.M) ^ (k.Map * 0x9E3779B97F4A7C15ull) ^ k.Count; } };
		static std::unordered_map<Key, EmissiveRegion, Hash> s_Cache;
		const Key key{ meshes[0].get(), map->ID, meshes.size() };
		if (auto it = s_Cache.find(key); it != s_Cache.end()) return it->second;
		if (s_Cache.size() > 512) s_Cache.clear();

		size_t triangles = 0;
		for (const auto& m : meshes) triangles += m->GetIndices().size() / 3;
		if (triangles == 0) return region;
		// A few thousand samples over the whole surface
		const int steps = std::clamp(static_cast<int>(std::sqrt(24000.0 / static_cast<double>(triangles))), 1, 24);
		const size_t skip = std::max<size_t>(1, triangles / 60000);

		glm::vec3 peak(0.0f);
		for (const auto& p : map->Pixels) peak = glm::max(peak, p);
		const float threshold = std::max(peak.x, std::max(peak.y, peak.z)) * 0.08f;

		glm::vec3 power(0.0f), mn(1e30f), mx(-1e30f);
		for (const auto& mesh : meshes) {
			const auto& v = mesh->GetVertices();
			const auto& idx = mesh->GetIndices();
			for (size_t t = 0; t + 2 < idx.size(); t += 3 * skip) {
				const Vertex& a = v[idx[t]]; const Vertex& b = v[idx[t + 1]]; const Vertex& c = v[idx[t + 2]];
				const float area = 0.5f * glm::length(glm::cross(b.Position - a.Position, c.Position - a.Position)) * static_cast<float>(skip);
				if (area <= 0.0f) continue;
				const float weight = area / static_cast<float>(steps * steps);
				// Uniform sub-triangles
				for (int i = 0; i < steps; i++)
					for (int j = 0; j < 2 * i + 1; j++) {
						const bool flipped = (j & 1) != 0;
						const float row = (static_cast<float>(i) + (flipped ? 1.0f / 3.0f : 2.0f / 3.0f)) / steps;
						const float col = (static_cast<float>(j / 2) + (flipped ? 2.0f / 3.0f : 1.0f / 3.0f)) / steps;
						const float wc = std::min(col, row), wb = row - wc, wa = 1.0f - row;
						const glm::vec3 e = map->Sample(a.TexCoords * wa + b.TexCoords * wb + c.TexCoords * wc);
						power += e * weight;
						if (std::max(e.x, std::max(e.y, e.z)) < threshold) continue;
						const glm::vec3 p = a.Position * wa + b.Position * wb + c.Position * wc;
						mn = glm::min(mn, p);
						mx = glm::max(mx, p);
					}
			}
		}
		if (mn.x <= mx.x) {
			region.Min = mn;
			region.Max = mx;
			const glm::vec3 h = glm::max((mx - mn) * 0.5f, glm::vec3(1e-3f));
			const float surface = 8.0f * (h.x * h.y + h.y * h.z + h.z * h.x);
			// A flat emitter only has one of the two big faces of its box
			const float thinnest = std::min(h.x, std::min(h.y, h.z)), widest = std::max(h.x, std::max(h.y, h.z));
			region.Radiance = power / std::max(thinnest < widest * 0.03f ? surface * 0.5f : surface, 1e-6f);
			region.Valid = true;
		}
		return s_Cache[key] = region;
	}

}
