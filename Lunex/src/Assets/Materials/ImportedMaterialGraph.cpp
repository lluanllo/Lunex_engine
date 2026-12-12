#include "stpch.h"
#include "ImportedMaterialGraph.h"
#include "MaterialGraph.h"
#include "Resources/Mesh/ModelMaterialData.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <map>
#include <tuple>
#include <unordered_map>

namespace Lunex::MaterialGraph {

	using namespace Graph;

	namespace {

		// Columns of the layout, right to left
		constexpr float kOutputX = 380.0f, kShaderX = 60.0f, kMathX = -260.0f, kSeparateX = -460.0f;
		constexpr float kImageX = -760.0f, kMappingX = -1000.0f, kCoordX = -1200.0f;

		enum Channel { RGB = -1, R = 0, G = 1, B = 2, A = 3 };

		// A node output, or a constant when nothing feeds the input
		struct Value {
			ID Node = 0;
			std::string Output;
			glm::vec4 Constant{ 0.0f };
			bool Linked() const { return Node != 0; }
		};

		Value Constant(const glm::vec4& v) { Value value; value.Constant = v; return value; }
		Value Constant(float v) { return Constant(glm::vec4(v)); }

		class Builder {
		public:
			Builder() : m_Graph(std::make_shared<NodeGraph>(&GetRegistry())) {}

			std::shared_ptr<NodeGraph> Result() { return m_Graph; }

			ID Add(const char* type, float x, float y) {
				Node* node = m_Graph->AddNode(type, { x, y });
				return node ? node->NodeID : 0;
			}
			Node& Get(ID id) { return *m_Graph->FindNode(id); }
			void Link(ID from, const std::string& output, ID to, const char* input) {
				m_Graph->Connect(Get(from).FindOutput(output)->PinID, Get(to).FindInput(input)->PinID);
			}
			void SetInput(ID node, const char* input, const glm::vec4& v) { Get(node).FindInput(input)->DefaultValue = v; }
			void Feed(ID node, const char* input, const Value& v) {
				if (v.Linked()) Link(v.Node, v.Output, node, input);
				else SetInput(node, input, v.Constant);
			}

			// ----- Images -----

			// One Image Texture per file + sampling + transform (an ORM file used for occlusion,
			// roughness and metallic is one node)
			ID Image(const ModelTexture& t, bool color) {
				const auto key = std::make_tuple(t.Path, color, t.Closest, Extension(t), t.Offset.x, t.Offset.y, t.Scale.x, t.Scale.y, t.Rotation, UVSet(t));
				if (auto it = m_Images.find(key); it != m_Images.end()) return it->second;

				const float y = m_ImageY;
				m_ImageY += 300.0f;
				const ID image = Add(ImageTexture, kImageX, y);
				Node& n = Get(image);
				n.Properties["Path"] = t.Path;
				n.Properties["Color Space"] = color ? "sRGB" : "Non-Color";
				n.Properties["Interpolation"] = t.Closest ? "Closest" : "Linear";
				n.Properties["Extension"] = Extension(t);
				if (t.HasTransform()) Link(Mapping(t, y), "Vector", image, "Vector");
				else if (UVSet(t) == 1) { const auto [coords, output] = Coordinates(1, y); Link(coords, output, image, "Vector"); }
				m_Images[key] = image;
				return image;
			}

			// A channel of an image (Separate Color shared by its channels)
			Value Channel(ID image, int channel) {
				if (channel == RGB) return { image, "Color" };
				if (channel == A) return { image, "Alpha" };
				auto it = m_Separate.find(image);
				if (it == m_Separate.end()) {
					const ID sep = Add(SeparateColor, kSeparateX, Get(image).Position.y);
					Link(image, "Color", sep, "Color");
					it = m_Separate.emplace(image, sep).first;
				}
				static const char* kNames[] = { "Red", "Green", "Blue" };
				return { it->second, kNames[channel] };
			}

			// ----- Values -----

			// factor x texture channel (glTF multiplies every factor by its texture)
			Value Scalar(const ModelTexture& t, int channel, float factor) {
				if (!t.IsSet()) return Constant(factor);
				const Value texel = Channel(Image(t, false), channel);
				if (factor == 1.0f) return texel;
				return Math("Multiply", texel, Constant(factor));
			}

			Value Color(const ModelTexture& t, const glm::vec3& factor, bool srgb = true) {
				if (!t.IsSet()) return Constant(glm::vec4(factor, 1.0f));
				const ID image = Image(t, srgb);
				if (factor == glm::vec3(1.0f)) return { image, "Color" };
				const ID mix = Add(MixNode, kMathX, Get(image).Position.y);
				Get(mix).Properties["Blending"] = "Multiply";
				SetInput(mix, "Factor", glm::vec4(1.0f));
				Link(image, "Color", mix, "A");
				SetInput(mix, "B", glm::vec4(factor, 1.0f));
				return { mix, "Result" };
			}

			// a x b, colors (Mix set to Multiply)
			Value MultiplyColors(const Value& a, const Value& b) {
				const Value& from = a.Linked() ? a : b;
				const glm::vec2 at = from.Linked() ? Get(from.Node).Position : glm::vec2(kMathX, m_ImageY);
				const ID mix = Add(MixNode, std::max(kMathX, at.x + 200.0f), at.y);
				Get(mix).Properties["Blending"] = "Multiply";
				SetInput(mix, "Factor", glm::vec4(1.0f));
				Feed(mix, "A", a);
				Feed(mix, "B", b);
				return { mix, "Result" };
			}

			// The mesh's vertex colors (one Color Attribute node)
			Value VertexColor(const char* output) {
				if (!m_VertexColor) m_VertexColor = Add(ColorAttributeNode, kImageX, m_ImageY + 300.0f);
				return { m_VertexColor, output };
			}

			// Placed right of what feeds it (Arrange moves the inputs left if a chain reaches the shader)
			Value Math(const char* operation, const Value& a, const Value& b, const Value& c = Constant(0.0f)) {
				const Value& from = a.Linked() ? a : b;
				const glm::vec2 at = from.Linked() ? Get(from.Node).Position : glm::vec2(kMathX, m_ImageY);
				const ID math = Add(MathNode, std::max(kMathX, at.x + 200.0f), at.y);
				Get(math).Properties["Operation"] = operation;
				Feed(math, "A", a);
				Feed(math, "B", b);
				Feed(math, "C", c);
				return { math, "Value" };
			}

			Value NormalMap(const ModelTexture& t, float strength) {
				const ID image = Image(t, false);
				const ID map = Add(NormalMapNode, kMathX, Get(image).Position.y);
				SetInput(map, "Strength", glm::vec4(strength));
				Link(image, "Color", map, "Color");
				return { map, "Normal" };
			}

			// The inputs end left of the shaders, and nodes of a column never overlap
			void Arrange() {
				float right = kShaderX - 60.0f;
				for (const Node& n : m_Graph->GetNodes())
					if (!IsShaderSide(n)) right = std::max(right, n.Position.x + 180.0f);
				const float shift = right - (kShaderX - 60.0f);
				std::map<float, std::vector<Node*>> columns;
				for (Node& n : m_Graph->GetNodes()) {
					if (!IsShaderSide(n)) n.Position.x -= shift;
					columns[n.Position.x].push_back(&n);
				}
				for (auto& [x, nodes] : columns) {
					std::stable_sort(nodes.begin(), nodes.end(), [](const Node* a, const Node* b) { return a->Position.y < b->Position.y; });
					float bottom = -1e9f;
					for (Node* n : nodes) {
						n->Position.y = std::max(n->Position.y, bottom);
						bottom = n->Position.y + Height(*n) + 24.0f;
					}
				}
			}

		private:
			static std::string Extension(const ModelTexture& t) {
				using W = ModelTexture::Wrap;
				if (t.WrapU == W::Mirror || t.WrapV == W::Mirror) return "Mirror";
				if (t.WrapU == W::Clamp && t.WrapV == W::Clamp) return "Extend";
				return "Repeat";
			}

			// The UV set a texture reads: the first two are kept (more: the first, see AssimpMaterialReader)
			static int UVSet(const ModelTexture& t) { return t.UVSet == 1 ? 1 : 0; }

			// Node and output of a UV set: Texture Coordinate for the first, UV Map "UVMap.001" for the second
			std::pair<ID, const char*> Coordinates(int set, float y) {
				ID& node = m_Coords[set];
				if (!node) {
					node = Add(set == 0 ? TexCoordNode : UVMapNode, kCoordX, y);
					if (set == 1) Get(node).Properties["UV Map"] = "UVMap.001";
				}
				return { node, "UV" };
			}

			// uv' = Offset + Rotate(Rotation) * (Scale * uv): a Mapping of type Point fed by the UVs
			ID Mapping(const ModelTexture& t, float y) {
				const auto key = std::make_tuple(t.Offset.x, t.Offset.y, t.Scale.x, t.Scale.y, t.Rotation, UVSet(t));
				if (auto it = m_Mappings.find(key); it != m_Mappings.end()) return it->second;
				const auto [coords, output] = Coordinates(UVSet(t), y);
				const ID mapping = Add(MappingNode, kMappingX, y);
				SetInput(mapping, "Location", glm::vec4(t.Offset, 0.0f, 0.0f));
				SetInput(mapping, "Rotation", glm::vec4(0.0f, 0.0f, t.Rotation, 0.0f));
				SetInput(mapping, "Scale", glm::vec4(t.Scale, 1.0f, 0.0f));
				Link(coords, output, mapping, "Vector");
				m_Mappings[key] = mapping;
				return mapping;
			}

			static bool IsShaderSide(const Node& n) {
				const std::string& t = n.TypeName;
				return t == MaterialOutput || t == PrincipledBSDF || t == EmissionShader || t == TransparentBSDF || t == MixShader || t == VolumeAbsorption;
			}

			static float Height(const Node& n) {
				const std::string& t = n.TypeName;
				if (t == ImageTexture) return 270.0f;
				if (t == MappingNode) return 250.0f;
				if (t == TexCoordNode) return 200.0f;
				if (t == UVMapNode || t == ColorAttributeNode) return 110.0f;
				if (t == MixNode) return 170.0f;
				if (t == SeparateColor) return 140.0f;
				if (t == PrincipledBSDF) return 720.0f;
				return 120.0f;
			}

			std::shared_ptr<NodeGraph> m_Graph;
			float m_ImageY = 0.0f;
			ID m_Coords[2] = {};
			ID m_VertexColor = 0;
			std::map<std::tuple<std::string, bool, bool, std::string, float, float, float, float, float, int>, ID> m_Images;
			std::map<std::tuple<float, float, float, float, float, int>, ID> m_Mappings;
			std::unordered_map<ID, ID> m_Separate;
		};

		bool Any(const glm::vec3& v) { return v.x > 0.0f || v.y > 0.0f || v.z > 0.0f; }

		// Opacity: base color alpha x texture alpha; a cutout is 0 or 1 at the cutoff
		Value Alpha(Builder& b, const ModelMaterialData& m) {
			if (m.AlphaMode == ModelAlphaMode::Opaque) return Constant(1.0f);
			Value alpha = m.BaseColorTexture.IsSet()
				? (m.BaseColor.a == 1.0f ? b.Channel(b.Image(m.BaseColorTexture, true), A) : b.Math("Multiply", b.Channel(b.Image(m.BaseColorTexture, true), A), Constant(m.BaseColor.a)))
				: Constant(m.BaseColor.a);
			if (m.AlphaMode == ModelAlphaMode::Mask)
				alpha = alpha.Linked() ? b.Math("Greater Than", alpha, Constant(m.AlphaCutoff)) : Constant(m.BaseColor.a >= m.AlphaCutoff ? 1.0f : 0.0f);
			return alpha;
		}

		ID Unlit(Builder& b, const Value& base, const Value& alpha) {
			const ID emission = b.Add(EmissionShader, kShaderX, 0.0f);
			b.Feed(emission, "Color", base);
			b.SetInput(emission, "Strength", glm::vec4(1.0f));
			if (!alpha.Linked() && alpha.Constant.x >= 1.0f) return emission;
			const ID transparent = b.Add(TransparentBSDF, kShaderX, 160.0f);
			const ID mix = b.Add(MixShader, kShaderX + 180.0f, 60.0f);
			b.Feed(mix, "Fac", alpha);
			b.Link(transparent, "BSDF", mix, "Shader A");
			b.Link(emission, "Emission", mix, "Shader B");
			return mix;
		}

		ID Principled(Builder& b, const ModelMaterialData& m, const Value& base, const Value& alpha) {
			const ID bsdf = b.Add(PrincipledBSDF, kShaderX, 0.0f);
			b.Feed(bsdf, "Base Color", base);
			b.Feed(bsdf, "Alpha", alpha);

			if (m.MetallicRoughnessTexture.IsSet()) {
				b.Feed(bsdf, "Metallic", b.Scalar(m.MetallicRoughnessTexture, B, m.Metallic));
				b.Feed(bsdf, "Roughness", b.Scalar(m.MetallicRoughnessTexture, G, m.Roughness));
			}
			else {
				b.Feed(bsdf, "Metallic", b.Scalar(m.MetallicTexture, R, m.Metallic));
				if (m.RoughnessFromGlossiness)   // roughness = 1 - glossiness x factor
					b.Feed(bsdf, "Roughness", b.Math("Subtract", Constant(1.0f), b.Scalar(m.RoughnessTexture, A, 1.0f - m.Roughness)));
				else b.Feed(bsdf, "Roughness", b.Scalar(m.RoughnessTexture, R, m.Roughness));
			}

			if (m.NormalTexture.IsSet()) b.Feed(bsdf, "Normal", b.NormalMap(m.NormalTexture, m.NormalScale));
			if (m.OcclusionTexture.IsSet()) {   // 1 + strength x (occlusion - 1)
				const Value occlusion = b.Channel(b.Image(m.OcclusionTexture, false), R);
				b.Feed(bsdf, "Ambient Occlusion", m.OcclusionStrength == 1.0f ? occlusion
					: b.Math("Multiply Add", occlusion, Constant(m.OcclusionStrength), Constant(1.0f - m.OcclusionStrength)));
			}

			if (Any(m.Emissive) && m.EmissiveStrength > 0.0f) {
				b.Feed(bsdf, "Emission Color", b.Color(m.EmissiveTexture, m.Emissive));
				b.SetInput(bsdf, "Emission Strength", glm::vec4(m.EmissiveStrength));
			}

			b.SetInput(bsdf, "IOR", glm::vec4(m.IOR));
			// KHR_materials_specular: factor 1 = the F0 of the IOR, which is IOR Level 0.5
			if (m.SpecularFactor != 1.0f || m.SpecularTexture.IsSet())
				b.Feed(bsdf, "Specular", b.Scalar(m.SpecularTexture, A, 0.5f * m.SpecularFactor));
			if (m.SpecularColor != glm::vec3(1.0f) || m.SpecularColorTexture.IsSet())
				b.Feed(bsdf, "Specular Tint", b.Color(m.SpecularColorTexture, m.SpecularColor));

			if (m.Transmission > 0.0f) b.Feed(bsdf, "Transmission Weight", b.Scalar(m.TransmissionTexture, R, m.Transmission));

			if (m.Clearcoat > 0.0f) {
				b.Feed(bsdf, "Coat Weight", b.Scalar(m.ClearcoatTexture, R, m.Clearcoat));
				b.Feed(bsdf, "Coat Roughness", b.Scalar(m.ClearcoatRoughnessTexture, G, m.ClearcoatRoughness));
				if (m.ClearcoatNormalTexture.IsSet()) b.Feed(bsdf, "Coat Normal", b.NormalMap(m.ClearcoatNormalTexture, 1.0f));
			}

			if (Any(m.SheenColor) || m.SheenColorTexture.IsSet()) {
				b.SetInput(bsdf, "Sheen Weight", glm::vec4(1.0f));
				b.Feed(bsdf, "Sheen Tint", b.Color(m.SheenColorTexture, m.SheenColor));
				b.Feed(bsdf, "Sheen Roughness", b.Scalar(m.SheenRoughnessTexture, A, m.SheenRoughness));
			}

			if (m.Anisotropy > 0.0f) {
				constexpr float kTurn = glm::two_pi<float>();
				if (m.AnisotropyTexture.IsSet()) {
					// rg: direction in tangent space ([0,1] -> [-1,1]), b: strength
					const ID image = b.Image(m.AnisotropyTexture, false);
					b.Feed(bsdf, "Anisotropic", b.Math("Multiply", b.Channel(image, B), Constant(m.Anisotropy)));
					const Value x = b.Math("Multiply Add", b.Channel(image, R), Constant(2.0f), Constant(-1.0f));
					const Value y = b.Math("Multiply Add", b.Channel(image, G), Constant(2.0f), Constant(-1.0f));
					const Value angle = b.Math("Add", b.Math("Arctan2", y, x), Constant(m.AnisotropyRotation));
					b.Feed(bsdf, "Anisotropic Rotation", b.Math("Divide", angle, Constant(kTurn)));
				}
				else {
					b.SetInput(bsdf, "Anisotropic", glm::vec4(m.Anisotropy));
					b.SetInput(bsdf, "Anisotropic Rotation", glm::vec4(m.AnisotropyRotation / kTurn));
				}
			}
			return bsdf;
		}

	}

	std::shared_ptr<NodeGraph> CreateFromImport(const ModelMaterialData& m) {
		Builder b;
		const ID output = b.Add(MaterialOutput, kOutputX, 0.0f);
		const char* method = m.AlphaMode == ModelAlphaMode::Mask ? "Dithered" : m.AlphaMode == ModelAlphaMode::Blend ? "Blended" : "Auto";
		b.Get(output).Properties["Render Method"] = method;

		// Base color x texture (glTF: the texture is sRGB, the factor linear)
		Value base = b.Color(m.BaseColorTexture, glm::vec3(m.BaseColor));
		Value alpha = Alpha(b, m);
		// Vertex colors multiply the base color and its alpha (glTF COLOR_0; white on meshes without them)
		if (m.VertexColors) {
			base = b.MultiplyColors(base, b.VertexColor("Color"));
			if (m.AlphaMode == ModelAlphaMode::Blend) alpha = b.Math("Multiply", alpha, b.VertexColor("Alpha"));
		}

		const ID surface = m.Unlit ? Unlit(b, base, alpha) : Principled(b, m, base, alpha);
		const char* surfaceOut = b.Get(surface).TypeName == PrincipledBSDF ? "BSDF" : b.Get(surface).TypeName == EmissionShader ? "Emission" : "Shader";
		b.Link(surface, surfaceOut, output, "Surface");

		// KHR_materials_volume: light absorbed on its way through (thin-walled when there is no thickness)
		if (m.Thickness > 0.0f && m.AttenuationDistance > 0.0f) {
			const ID volume = b.Add(VolumeAbsorption, kShaderX, 780.0f);
			b.SetInput(volume, "Color", glm::vec4(m.AttenuationColor, 1.0f));
			b.SetInput(volume, "Density", glm::vec4(1.0f / m.AttenuationDistance));
			b.Link(volume, "Volume", output, "Volume");
		}

		b.Arrange();
		return b.Result();
	}

}
