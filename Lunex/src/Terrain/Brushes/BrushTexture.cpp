#include "stpch.h"
#include "BrushTexture.h"

#include "Assets/Materials/MaterialGraph.h"
#include "Assets/Materials/MaterialGraphSampler.h"
#include "Graph/ImageSampler.h"
#include "Graph/NodeGraph.h"
#include "Graph/Procedural.h"
#include "Project/Project.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <mutex>

namespace Lunex::Terrain::BrushTextures {

	namespace {
		float Luma(const glm::vec4& c) { return c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f; }

		// Material graphs by file, loaded again when the file changes
		struct CachedGraph {
			std::filesystem::file_time_type Time{};
			std::shared_ptr<const MaterialGraph::GraphSampler> Sampler;
			std::string Problem;
		};

		const CachedGraph& LoadGraph(const std::string& stored) {
			static std::mutex mutex;
			static std::map<std::string, CachedGraph> cache;
			std::lock_guard lock(mutex);
			CachedGraph& entry = cache[stored];
			const std::filesystem::path path = Project::ResolveAssetPath(stored);
			std::error_code error;
			const auto time = std::filesystem::last_write_time(path, error);
			if (error) {
				entry = {};
				entry.Problem = "Can't find the material " + stored;
				return entry;
			}
			if (entry.Time == time && (entry.Sampler || !entry.Problem.empty())) return entry;
			entry = {};
			entry.Time = time;
			// Only its node graph (the material itself is not built: no shader to compile)
			Graph::NodeGraph graph(&MaterialGraph::GetRegistry());
			try {
				const YAML::Node data = YAML::LoadFile(path.string());
				if (!data["NodeGraph"] || !graph.Deserialize(data["NodeGraph"])) {
					entry.Problem = "The material has no node graph: open it in the shading nodes";
					return entry;
				}
			}
			catch (const YAML::Exception&) {
				entry.Problem = "Can't read the material " + stored;
				return entry;
			}
			auto sampler = std::make_shared<const MaterialGraph::GraphSampler>(graph);
			if (!sampler->IsValid()) entry.Problem = "Nothing is linked into the material output";
			else if (!sampler->Unsupported().empty()) {
				entry.Problem = "Not used by the brush:";
				for (const std::string& node : sampler->Unsupported()) entry.Problem += " " + node;
			}
			entry.Sampler = sampler->IsValid() ? sampler : nullptr;
			return entry;
		}

		class TextureSampler final : public Sampler {
		public:
			explicit TextureSampler(const BrushTexture& texture) : m_Texture(texture) {
				const float a = glm::radians(texture.Angle), c = std::cos(a), s = std::sin(a);
				m_Rotation = glm::mat2(c, s, -s, c);
				if (texture.Type == BrushTextureType::Image) {
					m_Image = texture.Path.empty() ? nullptr : Graph::ImageSampler::Load(texture.Path);
					if (!m_Image) m_Problem = texture.Path.empty() ? "Pick an image" : "Can't read the image " + texture.Path;
				}
				else if (texture.Type == BrushTextureType::Material) {
					if (texture.Path.empty()) m_Problem = "Pick a material (its node graph is the mask)";
					else {
						const CachedGraph& graph = LoadGraph(texture.Path);
						m_Graph = graph.Sampler;
						m_Problem = graph.Problem;
					}
				}
			}

			const std::string& Problem() const override { return m_Problem; }

			float At(const glm::vec2& local, const glm::vec2& center, float radius) const override {
				const BrushTexture& t = m_Texture;
				// Pattern coordinates: one copy across [0, 1)
				glm::vec2 q;
				if (t.Mapping == BrushTextureMapping::Brush) q = m_Rotation * ((local - center) / std::max(radius, 1e-3f)) * 0.5f + 0.5f;
				else q = m_Rotation * (local / std::max(t.TileSize, 1e-3f));
				q += t.Offset;

				float v = 1.0f;
				switch (t.Type) {
					case BrushTextureType::Noise:
						v = Graph::Procedural::Fbm(glm::vec3(q.x * t.Scale, 0.37f, q.y * t.Scale), t.Detail, t.Roughness, 2.0f);
						break;
					case BrushTextureType::Voronoi: {
						const auto feature = t.VoronoiFeature == 1 ? Graph::Procedural::VoronoiFeature::DistanceToEdge :
							t.VoronoiFeature == 2 ? Graph::Procedural::VoronoiFeature::F2 : Graph::Procedural::VoronoiFeature::F1;
						const auto s = Graph::Procedural::Voronoi(glm::vec3(q * t.Scale, 0.0f), t.Randomness, feature, Graph::Procedural::VoronoiMetric::Euclidean);
						v = t.VoronoiFeature == 1 ? std::min(s.Distance * 2.0f, 1.0f) : std::min(s.Distance, 1.0f);
						break;
					}
					case BrushTextureType::Image:
						if (!m_Image) return 1.0f;
						v = Luma(Graph::ImageSampler::Sample(*m_Image, q, Graph::ImageSampler::Interpolation::Linear,
							t.Mapping == BrushTextureMapping::Brush ? Graph::ImageSampler::Extension::Clip : Graph::ImageSampler::Extension::Repeat));
						break;
					case BrushTextureType::Material: {
						if (!m_Graph) return 1.0f;
						MaterialGraph::SamplePoint point;
						point.Object = glm::vec3(q.x, 0.0f, q.y);
						point.Generated = glm::vec3(q, 0.0f);
						point.UV = q;
						v = m_Graph->SampleValue(point);
						break;
					}
					default:
						return 1.0f;
				}
				v = std::clamp((v - 0.5f) * t.Contrast + 0.5f, 0.0f, 1.0f);
				if (t.Invert) v = 1.0f - v;
				return glm::mix(1.0f, v, std::clamp(t.Amount, 0.0f, 1.0f));
			}

		private:
			BrushTexture m_Texture;
			glm::mat2 m_Rotation{ 1.0f };
			std::shared_ptr<const Graph::ImageSampler::Image> m_Image;
			std::shared_ptr<const MaterialGraph::GraphSampler> m_Graph;
			std::string m_Problem;
		};
	}

	const char* TypeName(BrushTextureType type) {
		switch (type) {
			case BrushTextureType::None: return "None";
			case BrushTextureType::Noise: return "Noise";
			case BrushTextureType::Voronoi: return "Voronoi";
			case BrushTextureType::Image: return "Image";
			case BrushTextureType::Material: return "Shading Nodes";
			default: return "?";
		}
	}

	const char* MappingName(BrushTextureMapping mapping) {
		return mapping == BrushTextureMapping::Brush ? "Brush" : "World";
	}

	std::shared_ptr<const Sampler> Prepare(const BrushTexture& texture) {
		if (texture.Type == BrushTextureType::None || texture.Type >= BrushTextureType::Count) return nullptr;
		return std::make_shared<const TextureSampler>(texture);
	}

}
