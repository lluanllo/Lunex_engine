#include "stpch.h"
#include "NodeDefinitions.h"
#include "Geometry/Evaluation/ExecContext.h"
#include "Graph/ImageSampler.h"
#include "Graph/Procedural.h"

#include <glm/gtc/constants.hpp>

// Textures evaluated per element on the CPU: Noise, Voronoi, White Noise, Gradient, Wave,
// Checker and Image. Vector defaults to the position (the image: to the "uv_map" attribute).

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;

	namespace {
		FieldPtr UVField() {
			static FieldPtr f = std::make_shared<InputField>(InputField::Kind::Named, DT::Vector, "uv_map");
			return f;
		}

		float Gradient(const std::string& type, const glm::vec3& p) {
			if (type == "Quadratic") { const float r = std::max(p.x, 0.0f); return r * r; }
			if (type == "Easing") { const float r = std::clamp(p.x, 0.0f, 1.0f), t = r * r; return 3.0f * t - 2.0f * t * r; }
			if (type == "Diagonal") return (p.x + p.y) * 0.5f;
			if (type == "Radial") return std::atan2(p.y, p.x) / glm::two_pi<float>() + 0.5f;
			if (type == "Quadratic Sphere") { const float r = std::max(0.999999f - glm::length(p), 0.0f); return r * r; }
			if (type == "Spherical") return std::max(0.999999f - glm::length(p), 0.0f);
			return p.x;
		}

		float Wave(const glm::vec3& p, bool rings, const std::string& direction, const std::string& profile,
			float distortion, float detail, float detailScale, float detailRoughness, float phase) {
			float n;
			if (rings) {
				glm::vec3 r = p;
				if (direction == "X") r.x = 0.0f;
				else if (direction == "Y") r.y = 0.0f;
				else if (direction == "Z") r.z = 0.0f;
				n = glm::length(r) * 20.0f;
			}
			else if (direction == "Y") n = p.y * 20.0f;
			else if (direction == "Z") n = p.z * 20.0f;
			else if (direction == "Diagonal") n = (p.x + p.y + p.z) * 10.0f;
			else n = p.x * 20.0f;
			n += phase;
			if (distortion != 0.0f) n += distortion * (Procedural::Fbm(p * detailScale, detail, detailRoughness, 2.0f) * 2.0f - 1.0f);
			if (profile == "Saw") { n /= glm::two_pi<float>(); return n - std::floor(n); }
			if (profile == "Triangle") { n /= glm::two_pi<float>(); return std::abs(n - std::floor(n + 0.5f)) * 2.0f; }
			return 0.5f + 0.5f * std::sin(n - glm::half_pi<float>());
		}
	}

	void RegisterTextureNodes(NodeDefinitions& defs) {
		auto& noise = defs.Add("Geo.NoiseTexture", "Noise Texture", "Texture", kTextureColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Scale", 5.0f), F("Detail", 2.0f, 0.0f, 15.0f), F("Roughness", 0.5f, 0.0f, 1.0f),
				F("Lacunarity", 2.0f, 0.0f), F("Distortion", 0.0f) };
			n.Outputs = { Out("Fac", PinType::Float), Out("Color", PinType::Color) };
		}, [](ExecContext& c) {
			const bool color = c.OutputUsed("Color");
			auto field = [&](bool wantColor) {
				return MakeFunction(wantColor ? DT::Color : DT::Float,
					{ c.FieldOr("Vector", PositionField()), c.Field("Scale"), c.Field("Detail"), c.Field("Roughness"), c.Field("Lacunarity"), c.Field("Distortion") },
					{ DT::Vector, DT::Float, DT::Float, DT::Float, DT::Float, DT::Float }, [wantColor](const std::vector<Array>& in, Array& out, size_t n) {
						for (size_t i = 0; i < n; i++) {
							const auto s = Procedural::Noise(Values<DT::Vector>(in[0])[i] * Values<DT::Float>(in[1])[i], Values<DT::Float>(in[2])[i],
								Values<DT::Float>(in[3])[i], Values<DT::Float>(in[4])[i], Values<DT::Float>(in[5])[i]);
							if (wantColor) Values<DT::Color>(out)[i] = glm::vec4(s.Color, 1.0f);
							else Values<DT::Float>(out)[i] = s.Fac;
						}
					});
			};
			if (c.OutputUsed("Fac") || !color) c.Output("Fac", field(false));
			if (color) c.Output("Color", field(true));
		});
		noise.Description = "Fractal Perlin noise: terrain heights, organic offsets";

		auto& voronoi = defs.Add("Geo.VoronoiTexture", "Voronoi Texture", "Texture", kTextureColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Scale", 5.0f), F("Smoothness", 1.0f, 0.0f, 1.0f), F("Randomness", 1.0f, 0.0f, 1.0f) };
			n.Outputs = { Out("Distance", PinType::Float), Out("Color", PinType::Color), Out("Position", PinType::Vec3) };
			n.Properties["Feature"] = "F1";
			n.Properties["Distance"] = "Euclidean";
		}, [](ExecContext& c) {
			const std::string featureName = c.Prop("Feature", "F1"), metricName = c.Prop("Distance", "Euclidean");
			const Procedural::VoronoiFeature feature = featureName == "F2" ? Procedural::VoronoiFeature::F2 : featureName == "Smooth F1" ? Procedural::VoronoiFeature::SmoothF1 :
				featureName == "Distance to Edge" ? Procedural::VoronoiFeature::DistanceToEdge : Procedural::VoronoiFeature::F1;
			const Procedural::VoronoiMetric metric = metricName == "Manhattan" ? Procedural::VoronoiMetric::Manhattan :
				metricName == "Chebyshev" ? Procedural::VoronoiMetric::Chebyshev : Procedural::VoronoiMetric::Euclidean;
			const std::vector<FieldPtr> inputs = { c.FieldOr("Vector", PositionField()), c.Field("Scale"), c.Field("Smoothness"), c.Field("Randomness") };
			const std::vector<DT> types = { DT::Vector, DT::Float, DT::Float, DT::Float };
			// 0 distance, 1 color, 2 position
			auto field = [&](int what) {
				return MakeFunction(what == 0 ? DT::Float : what == 1 ? DT::Color : DT::Vector, inputs, types, [what, feature, metric](const std::vector<Array>& in, Array& out, size_t n) {
					for (size_t i = 0; i < n; i++) {
						const float scale = Values<DT::Float>(in[1])[i];
						const auto s = Procedural::Voronoi(Values<DT::Vector>(in[0])[i] * scale, Values<DT::Float>(in[3])[i], feature, metric, Values<DT::Float>(in[2])[i]);
						if (what == 0) Values<DT::Float>(out)[i] = s.Distance;
						else if (what == 1) Values<DT::Color>(out)[i] = glm::vec4(s.Color, 1.0f);
						else Values<DT::Vector>(out)[i] = scale != 0.0f ? s.Position / scale : s.Position;
					}
				});
			};
			if (c.OutputUsed("Distance") || (!c.OutputUsed("Color") && !c.OutputUsed("Position"))) c.Output("Distance", field(0));
			if (c.OutputUsed("Color")) c.Output("Color", field(1));
			if (c.OutputUsed("Position")) c.Output("Position", field(2));
		});
		voronoi.Enums = { { "Feature", { "F1", "F2", "Smooth F1", "Distance to Edge" } }, { "Distance", { "Euclidean", "Manhattan", "Chebyshev" } } };
		voronoi.PinVisible = [](const Node& n, const Pin& p) {
			const std::string feature = Prop(n, "Feature", "F1");
			if (p.Name == "Smoothness") return feature == "Smooth F1";
			if (p.Name == "Color" || p.Name == "Position") return feature != "Distance to Edge";
			return true;
		};
		voronoi.Description = "Cells: stones, plots of a city, cracks";

		defs.Add("Geo.WhiteNoiseTexture", "White Noise Texture", "Texture", kTextureColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Vector", PinType::Vec3) };
			n.Outputs = { Out("Value", PinType::Float), Out("Color", PinType::Color) };
		}, [](ExecContext& c) {
			const FieldPtr v = c.FieldOr("Vector", PositionField());
			c.Output("Value", Map1<DT::Float, DT::Vector>(v, [](const glm::vec3& p) { return Procedural::WhiteNoise(p); }));
			if (c.OutputUsed("Color")) c.Output("Color", Map1<DT::Color, DT::Vector>(v, [](const glm::vec3& p) { return glm::vec4(Procedural::WhiteNoiseColor(p), 1.0f); }));
		});

		auto& gradient = defs.Add("Geo.GradientTexture", "Gradient Texture", "Texture", kTextureColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Vector", PinType::Vec3) };
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
			n.Properties["Gradient Type"] = "Linear";
		}, [](ExecContext& c) {
			const std::string type = c.Prop("Gradient Type", "Linear");
			const FieldPtr fac = Map1<DT::Float, DT::Vector>(c.FieldOr("Vector", PositionField()), [type](const glm::vec3& p) { return std::clamp(Gradient(type, p), 0.0f, 1.0f); });
			c.Output("Fac", fac);
			c.Output("Color", Map1<DT::Color, DT::Float>(fac, [](float f) { return glm::vec4(f, f, f, 1.0f); }));
		});
		gradient.Enums = { { "Gradient Type", { "Linear", "Quadratic", "Easing", "Diagonal", "Spherical", "Quadratic Sphere", "Radial" } } };

		auto& wave = defs.Add("Geo.WaveTexture", "Wave Texture", "Texture", kTextureColor, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Vector", PinType::Vec3), F("Scale", 5.0f), F("Distortion", 0.0f), F("Detail", 2.0f, 0.0f, 15.0f),
				F("Detail Scale", 1.0f), F("Detail Roughness", 0.5f, 0.0f, 1.0f), F("Phase Offset", 0.0f) };
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
			n.Properties["Wave Type"] = "Bands";
			n.Properties["Direction"] = "X";
			n.Properties["Profile"] = "Sine";
		}, [](ExecContext& c) {
			const bool rings = c.Prop("Wave Type", "Bands") == "Rings";
			const std::string direction = c.Prop("Direction", "X"), profile = c.Prop("Profile", "Sine");
			const FieldPtr fac = MakeFunction(DT::Float, { c.FieldOr("Vector", PositionField()), c.Field("Scale"), c.Field("Distortion"), c.Field("Detail"),
				c.Field("Detail Scale"), c.Field("Detail Roughness"), c.Field("Phase Offset") }, { DT::Vector, DT::Float, DT::Float, DT::Float, DT::Float, DT::Float, DT::Float },
				[rings, direction, profile](const std::vector<Array>& in, Array& out, size_t n) {
					auto f = [&](int k, size_t i) { return Values<DT::Float>(in[k])[i]; };
					for (size_t i = 0; i < n; i++)
						Values<DT::Float>(out)[i] = Wave(Values<DT::Vector>(in[0])[i] * f(1, i), rings, direction, profile, f(2, i), f(3, i), f(4, i), f(5, i), f(6, i));
				});
			c.Output("Fac", fac);
			c.Output("Color", Map1<DT::Color, DT::Float>(fac, [](float v) { return glm::vec4(v, v, v, 1.0f); }));
		});
		wave.Enums = { { "Wave Type", { "Bands", "Rings" } }, { "Direction", { "X", "Y", "Z", "Diagonal" } }, { "Profile", { "Sine", "Saw", "Triangle" } } };

		defs.Add("Geo.CheckerTexture", "Checker Texture", "Texture", kTextureColor, 160.0f, [](Node& n) {
			n.Inputs = { Implicit("Vector", PinType::Vec3), C("Color1", glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)), C("Color2", glm::vec4(0.2f, 0.2f, 0.2f, 1.0f)), F("Scale", 5.0f) };
			n.Outputs = { Out("Color", PinType::Color), Out("Fac", PinType::Float) };
		}, [](ExecContext& c) {
			const FieldPtr fac = Map2<DT::Float, DT::Vector, DT::Float>(c.FieldOr("Vector", PositionField()), c.Field("Scale"), [](const glm::vec3& v, float scale) {
				const glm::vec3 p = (v * scale + 0.000001f) * 0.999999f;
				const int x = std::abs(static_cast<int>(std::floor(p.x))) % 2, y = std::abs(static_cast<int>(std::floor(p.y))) % 2, z = std::abs(static_cast<int>(std::floor(p.z))) % 2;
				return ((x == y) == (z == 1)) ? 0.0f : 1.0f;
			});
			c.Output("Fac", fac);
			c.Output("Color", Map3<DT::Color, DT::Float, DT::Color, DT::Color>(fac, c.Field("Color1"), c.Field("Color2"),
				[](float f, const glm::vec4& a, const glm::vec4& b) { return f > 0.5f ? a : b; }));
		});

		auto& image = defs.Add("Geo.ImageTexture", "Image Texture", "Texture", kTextureColor, 180.0f, [](Node& n) {
			n.Inputs = { In("Image", PinType::String), Implicit("Vector", PinType::Vec3) };
			n.Outputs = { Out("Color", PinType::Color), Out("Alpha", PinType::Float) };
			n.Properties["Interpolation"] = "Linear";
			n.Properties["Extension"] = "Repeat";
		}, [](ExecContext& c) {
			const std::string path = c.Text("Image");
			auto picture = ImageSampler::Load(path);
			if (!picture) {
				if (!path.empty()) c.Error("Can't read the image " + path);
				c.Output("Color", Constant(Scalar::Color(glm::vec4(1.0f, 0.0f, 1.0f, 1.0f))));
				c.Output("Alpha", Constant(1.0f));
				return;
			}
			const auto interpolation = c.Prop("Interpolation", "Linear") == "Closest" ? ImageSampler::Interpolation::Closest : ImageSampler::Interpolation::Linear;
			const std::string ext = c.Prop("Extension", "Repeat");
			const auto extension = ext == "Extend" ? ImageSampler::Extension::Extend : ext == "Clip" ? ImageSampler::Extension::Clip :
				ext == "Mirror" ? ImageSampler::Extension::Mirror : ImageSampler::Extension::Repeat;
			const FieldPtr color = Map1<DT::Color, DT::Vector>(c.FieldOr("Vector", UVField()), [picture, interpolation, extension](const glm::vec3& uv) {
				return ImageSampler::Sample(*picture, glm::vec2(uv), interpolation, extension);
			});
			c.Output("Color", color);
			if (c.OutputUsed("Alpha")) c.Output("Alpha", Map1<DT::Float, DT::Color>(color, [](const glm::vec4& v) { return v.a; }));
		});
		image.Enums = { { "Interpolation", { "Linear", "Closest" } }, { "Extension", { "Repeat", "Extend", "Clip", "Mirror" } } };
		image.Description = "Reads an image per element at the UV (heightmaps, masks); Vector defaults to the uv_map attribute";
	}

}
