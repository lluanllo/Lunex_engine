#include "stpch.h"
#include "TerrainPresets.h"

#include "Geometry/Asset/GeometryNodesAsset.h"
#include "Geometry/Evaluation/GeometryEvaluator.h"
#include "Geometry/Nodes/NodeDefinitions.h"

#include <functional>

namespace Lunex::Terrain {

	namespace {
		using Graph::ID;
		using Graph::PinType;

		// An output to read from, or a constant
		struct Src {
			ID Node = 0;
			std::string Pin;
			float Constant = 0.0f;
		};
		Src C(float v) { return { 0, {}, v }; }

		// Builds a graph by type and socket names (node pointers move as nodes are added: only IDs are kept)
		class Builder {
		public:
			explicit Builder(Graph::NodeGraph& graph) : m_Graph(graph) {}

			ID Node(const char* type, glm::vec2 position, std::initializer_list<std::pair<const char*, const char*>> properties = {}) {
				Graph::Node* node = m_Graph.AddNode(type, position);
				if (!node) { LNX_LOG_ERROR("Terrain presets: no node type {0}", type); return 0; }
				for (const auto& [key, value] : properties) node->Properties[key] = value;
				return node->NodeID;
			}

			void Feed(ID node, const char* input, const Src& src) {
				Graph::Node* n = m_Graph.FindNode(node);
				Graph::Pin* pin = n ? n->FindInput(input) : nullptr;
				if (!pin) { LNX_LOG_ERROR("Terrain presets: no input {0}", input); return; }
				if (!src.Node) { pin->DefaultValue = glm::vec4(src.Constant); return; }
				Graph::Node* from = m_Graph.FindNode(src.Node);
				Graph::Pin* out = from ? from->FindOutput(src.Pin) : nullptr;
				if (!out) { LNX_LOG_ERROR("Terrain presets: no output {0}", src.Pin); return; }
				m_Graph.Connect(out->PinID, pin->PinID);
			}

			void Vector(ID node, const char* input, const glm::vec3& v) {
				if (Graph::Node* n = m_Graph.FindNode(node))
					if (Graph::Pin* pin = n->FindInput(input)) pin->DefaultValue = glm::vec4(v, 0.0f);
			}

			Src Math(const char* operation, const Src& a, const Src& b, glm::vec2 position, const Src& c = C(0.0f)) {
				const ID node = Node("Geo.Math", position, { { "Operation", operation } });
				Feed(node, "A", a);
				Feed(node, "B", b);
				Feed(node, "C", c);
				return { node, "Value" };
			}

			Src MapRange(const Src& value, const Src& fromMin, const Src& fromMax, const Src& toMin, const Src& toMax, glm::vec2 position,
				const char* interpolation = "Linear", bool clamp = true, const Src& steps = C(4.0f)) {
				const ID node = Node("Geo.MapRange", position, { { "Interpolation", interpolation }, { "Clamp", clamp ? "1" : "0" } });
				Feed(node, "Value", value);
				Feed(node, "From Min", fromMin);
				Feed(node, "From Max", fromMax);
				Feed(node, "To Min", toMin);
				Feed(node, "To Max", toMax);
				Feed(node, "Steps", steps);
				return { node, "Result" };
			}

		private:
			Graph::NodeGraph& m_Graph;
		};

		struct Defaults {
			float Height, Size, Detail, Roughness;
			float Radius = 0.0f;     // > 0: the preset has a Radius input
			float Terraces = 0.0f;   // > 0: the preset has a Terraces input
		};

		// What a preset's shape reads
		struct ShapeInputs {
			ID In;            // Group Input
			Src Noise;        // fractal noise of the ground, 0..1
			Src Coordinates;  // flat position (X, 0, Z) moved by the seed, for other textures
			Src Distance;     // distance from the centre (XZ)
			Src Frequency;    // 1 / Size
		};
		Src In(const ShapeInputs& s, const char* socket) { return { s.In, socket }; }

		using Shape = std::function<Src(Builder&, const ShapeInputs&)>;

		struct Entry {
			TerrainPreset Info;
			Defaults Values;
			Shape Build;
		};

		const glm::vec2 kShape(-150.0f, 0.0f);   // where a shape's nodes go
		glm::vec2 At(float dx, float dy) { return kShape + glm::vec2(dx, dy); }

		const std::vector<Entry>& Table() {
			static const std::vector<Entry> table = {
				{ { "Rolling Hills", "Soft hills and meadows" }, { 8.0f, 40.0f, 3.0f, 0.45f },
					[](Builder& b, const ShapeInputs& s) { return b.MapRange(s.Noise, C(0.3f), C(0.7f), C(0.0f), In(s, "Height"), At(0, 0), "Linear", false); } },
				{ { "Mountains", "Ridged peaks with sharp crests" }, { 35.0f, 60.0f, 6.0f, 0.55f },
					[](Builder& b, const ShapeInputs& s) {
						const Src centred = b.Math("Multiply Add", s.Noise, C(2.0f), At(0, 0), C(-1.0f));
						const Src ridge = b.Math("Subtract", C(1.0f), b.Math("Absolute", centred, C(0.0f), At(0, 120)), At(180, 0));
						return b.Math("Multiply", b.Math("Power", ridge, C(2.2f), At(360, 0)), In(s, "Height"), At(540, 0));
					} },
				{ { "Dunes", "Long wind-blown waves of sand" }, { 4.0f, 18.0f, 2.0f, 0.5f },
					[](Builder& b, const ShapeInputs& s) {
						const ID wave = b.Node("Geo.WaveTexture", At(0, 0), { { "Wave Type", "Bands" }, { "Direction", "Diagonal" }, { "Profile", "Sine" } });
						b.Feed(wave, "Vector", s.Coordinates);
						b.Feed(wave, "Scale", s.Frequency);
						b.Feed(wave, "Distortion", C(3.0f));
						b.Feed(wave, "Detail", In(s, "Detail"));
						b.Feed(wave, "Detail Roughness", In(s, "Roughness"));
						return b.Math("Multiply", b.Math("Power", { wave, "Fac" }, C(1.5f), At(200, 0)), In(s, "Height"), At(380, 0));
					} },
				{ { "Canyons", "Terraced mesas cut by flat valleys" }, { 20.0f, 45.0f, 4.0f, 0.5f, 0.0f, 5.0f },
					[](Builder& b, const ShapeInputs& s) { return b.MapRange(s.Noise, C(0.3f), C(0.7f), C(0.0f), In(s, "Height"), At(0, 0), "Stepped Linear", true, In(s, "Terraces")); } },
				{ { "Island", "Land in the middle that sinks into the sea at the edges" }, { 18.0f, 35.0f, 5.0f, 0.5f, 45.0f },
					[](Builder& b, const ShapeInputs& s) {
						const Src shore = b.Math("Multiply", In(s, "Radius"), C(0.35f), At(0, 160));
						const Src falloff = b.MapRange(s.Distance, shore, In(s, "Radius"), C(1.0f), C(0.0f), At(180, 160), "Smooth Step");
						const Src land = b.Math("Multiply", b.Math("Multiply", s.Noise, falloff, At(360, 0)), C(1.6f), At(540, 0));
						return b.MapRange(land, C(0.25f), C(0.8f), C(0.0f), In(s, "Height"), At(720, 0), "Linear", false);
					} },
				{ { "Volcano", "A cone with a crater on top" }, { 40.0f, 30.0f, 4.0f, 0.5f, 45.0f },
					[](Builder& b, const ShapeInputs& s) {
						const Src cone = b.MapRange(s.Distance, C(0.0f), In(s, "Radius"), C(1.0f), C(0.0f), At(0, 0), "Smooth Step");
						const Src mouth = b.Math("Multiply", In(s, "Radius"), C(0.18f), At(0, 220));
						const Src crater = b.MapRange(s.Distance, C(0.0f), mouth, C(1.0f), C(0.0f), At(180, 220), "Smooth Step");
						const Src bumps = b.MapRange(s.Noise, C(0.0f), C(1.0f), C(-0.08f), C(0.08f), At(180, -220));
						const Src shape = b.Math("Add", b.Math("Multiply Add", crater, C(-0.7f), At(360, 0), cone), bumps, At(540, 0));
						return b.Math("Multiply", shape, In(s, "Height"), At(720, 0));
					} },
				{ { "Craters", "Pitted ground, like the Moon" }, { 6.0f, 25.0f, 3.0f, 0.5f },
					[](Builder& b, const ShapeInputs& s) {
						const ID cells = b.Node("Geo.VoronoiTexture", At(0, 0), { { "Feature", "F1" }, { "Distance", "Euclidean" } });
						b.Feed(cells, "Vector", s.Coordinates);
						b.Feed(cells, "Scale", s.Frequency);
						const Src bowl = b.MapRange({ cells, "Distance" }, C(0.0f), C(0.5f), C(-1.0f), C(0.0f), At(200, 0), "Smooth Step");
						const Src rough = b.Math("Multiply Add", s.Noise, C(0.6f), At(200, 200), C(-0.3f));
						return b.Math("Multiply", b.Math("Add", bowl, rough, At(400, 0)), In(s, "Height"), At(580, 0));
					} },
				{ { "Plateau", "Flat high ground with steep cliffs" }, { 15.0f, 50.0f, 4.0f, 0.5f },
					[](Builder& b, const ShapeInputs& s) { return b.MapRange(s.Noise, C(0.42f), C(0.55f), C(0.0f), In(s, "Height"), At(0, 0), "Smoother Step"); } },
			};
			return table;
		}

		void BuildGraph(Graph::NodeGraph& graph, const Entry& preset) {
			GeometryNodes::InitializeGraph(graph);   // Group Input -> Group Output, a Geometry socket each
			const Defaults& d = preset.Values;
			graph.AddInterfaceSocket(true, "Height", PinType::Float, glm::vec4(d.Height), { -500.0f, 500.0f });
			graph.AddInterfaceSocket(true, "Size", PinType::Float, glm::vec4(d.Size), { 0.1f, 1000.0f });
			graph.AddInterfaceSocket(true, "Detail", PinType::Float, glm::vec4(d.Detail), { 0.0f, 15.0f });
			graph.AddInterfaceSocket(true, "Roughness", PinType::Float, glm::vec4(d.Roughness), { 0.0f, 1.0f });
			graph.AddInterfaceSocket(true, "Seed", PinType::Float, glm::vec4(0.0f), { 0.0f, 100.0f });
			if (d.Radius > 0.0f) graph.AddInterfaceSocket(true, "Radius", PinType::Float, glm::vec4(d.Radius), { 0.1f, 1000.0f });
			if (d.Terraces > 0.0f) graph.AddInterfaceSocket(true, "Terraces", PinType::Float, glm::vec4(d.Terraces), { 1.0f, 20.0f });
			graph.AddInterfaceSocket(true, "Subdivisions", PinType::Int, glm::vec4(0.0f), { 0.0f, 4.0f });
			graph.AddInterfaceSocket(true, "Decimate", PinType::Float, glm::vec4(1.0f), { 0.0f, 1.0f });
			graph.AddInterfaceSocket(true, "Triangulate", PinType::Bool, glm::vec4(0.0f));

			Builder b(graph);
			const Graph::Node* input = graph.FindNodeByType(Graph::GroupInputType);
			const Graph::Node* output = graph.FindNodeByType(Graph::GroupOutputType);
			if (!input || !output) return;
			const ID in = input->NodeID, out = output->NodeID;
			// The pass-through link of a new graph goes: the chain below replaces it
			if (const Graph::Link* link = graph.GetLinkInto(graph.FindNode(out)->FindInput("Geometry")->PinID)) graph.RemoveLink(link->LinkID);
			graph.FindNode(in)->Position = { -1200.0f, 0.0f };

			// Coordinates: the flat position, moved by the seed
			const ID position = b.Node("Geo.Position", { -1000.0f, -300.0f });
			const ID separate = b.Node("Geo.SeparateXYZ", { -820.0f, -300.0f });
			b.Feed(separate, "Vector", { position, "Position" });
			const ID flat = b.Node("Geo.CombineXYZ", { -640.0f, -300.0f });
			b.Feed(flat, "X", { separate, "X" });
			b.Feed(flat, "Z", { separate, "Z" });
			const ID seed = b.Node("Geo.VectorMath", { -640.0f, -480.0f }, { { "Operation", "Scale" } });
			b.Vector(seed, "A", glm::vec3(13.7f, 0.0f, 7.3f));
			b.Feed(seed, "Scale", { in, "Seed" });
			const ID moved = b.Node("Geo.VectorMath", { -460.0f, -380.0f }, { { "Operation", "Add" } });
			b.Feed(moved, "A", { flat, "Vector" });
			b.Feed(moved, "B", { seed, "Vector" });
			const ID distance = b.Node("Geo.VectorMath", { -460.0f, -220.0f }, { { "Operation", "Length" } });
			b.Feed(distance, "A", { flat, "Vector" });
			const Src frequency = b.Math("Divide", C(1.0f), { in, "Size" }, { -640.0f, -120.0f });
			const ID noise = b.Node("Geo.NoiseTexture", { -300.0f, -300.0f });
			b.Feed(noise, "Vector", { moved, "Vector" });
			b.Feed(noise, "Scale", frequency);
			b.Feed(noise, "Detail", { in, "Detail" });
			b.Feed(noise, "Roughness", { in, "Roughness" });

			const ShapeInputs shapeInputs{ in, { noise, "Fac" }, { moved, "Vector" }, { distance, "Value" }, frequency };
			const Src height = preset.Build(b, shapeInputs);

			// Subdivide -> raise by the shape -> decimate -> triangulate (optional) -> smooth shading
			const ID subdivide = b.Node("Geo.SubdivideMesh", { -300.0f, 300.0f });
			b.Feed(subdivide, "Mesh", { in, "Geometry" });
			b.Feed(subdivide, "Level", { in, "Subdivisions" });
			const ID offset = b.Node("Geo.CombineXYZ", { 900.0f, 100.0f });
			b.Feed(offset, "Y", height);
			const ID setPosition = b.Node("Geo.SetPosition", { 1080.0f, 300.0f });
			b.Feed(setPosition, "Geometry", { subdivide, "Mesh" });
			b.Feed(setPosition, "Offset", { offset, "Vector" });
			const ID decimate = b.Node("Geo.Decimate", { 1260.0f, 300.0f });
			b.Feed(decimate, "Mesh", { setPosition, "Geometry" });
			b.Feed(decimate, "Ratio", { in, "Decimate" });
			const ID triangulate = b.Node("Geo.Triangulate", { 1440.0f, 420.0f });
			b.Feed(triangulate, "Mesh", { decimate, "Mesh" });
			const ID choose = b.Node("Geo.Switch", { 1620.0f, 300.0f }, { { "Type", "Geometry" } });
			b.Feed(choose, "Switch", { in, "Triangulate" });
			b.Feed(choose, "False Geometry", { decimate, "Mesh" });
			b.Feed(choose, "True Geometry", { triangulate, "Mesh" });
			// A flat source has no smooth faces of its own: a raised one would show every facet
			const ID smooth = b.Node("Geo.SetShadeSmooth", { 1800.0f, 300.0f });
			b.Feed(smooth, "Geometry", { choose, "Output Geometry" });
			graph.FindNode(out)->Position = { 2000.0f, 300.0f };
			b.Feed(out, "Geometry", { smooth, "Geometry" });
		}
	}

	namespace Presets {

		const std::vector<TerrainPreset>& All() {
			static const std::vector<TerrainPreset> list = [] {
				std::vector<TerrainPreset> presets;
				for (const Entry& e : Table()) presets.push_back(e.Info);
				return presets;
			}();
			return list;
		}

		std::string FileName(const std::string& preset) {
			std::string name = "Terrain_";
			for (const char ch : preset) name += ch == ' ' ? '_' : ch;
			return name + GeometryNodes::kAssetExtension;
		}

		Ref<GeometryNodes::GeometryNodesAsset> Create(const std::string& preset, const std::filesystem::path& path) {
			for (const Entry& e : Table()) {
				if (preset != e.Info.Name) continue;
				auto asset = GeometryNodes::GeometryNodesAsset::CreateNew(path);
				if (!asset || !asset->Graph) return nullptr;
				*asset->Graph = Graph::NodeGraph(&GeometryNodes::Registry());
				BuildGraph(*asset->Graph, e);
				asset->Name = std::string("Terrain ") + e.Info.Name;
				asset->Save();
				return asset;
			}
			return nullptr;
		}

	}

}
