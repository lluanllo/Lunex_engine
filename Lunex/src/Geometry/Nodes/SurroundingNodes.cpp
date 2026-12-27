#include "stpch.h"
#include "NodeDefinitions.h"
#include "NodeHelpers.h"
#include "TypedSockets.h"
#include "Geometry/Data/GeoMath.h"
#include "Geometry/Data/MeshSearch.h"
#include "Geometry/Evaluation/ExecContext.h"
#include "Geometry/Operations/MeshFracture.h"
#include "Terrain/Heightfield.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

// What is around: Raycast, Geometry Proximity and Sample Nearest Surface ask another geometry, Sample Terrain asks a
// terrain of the scene. Also Fracture Mesh, which gives the pieces of a mesh as instances

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;
	namespace TS = TypedSockets;

	namespace {
		using Search = std::shared_ptr<const MeshSearch>;
		using Hits = std::vector<MeshSearch::Hit>;

		Search SearchOf(const GeometrySet& geometry) {
			const GeometrySet real = Realize(geometry);
			return std::make_shared<const MeshSearch>(real.Mesh() ? *real.Mesh() : GeoMesh{});
		}

		// The faces, and the curves as lines; or only the points
		Search ProximityOf(const GeometrySet& geometry, bool onlyPoints) {
			const GeometrySet real = Realize(geometry);
			GeoMesh all;
			if (const GeoMesh* mesh = real.Mesh()) {
				if (onlyPoints || mesh->FaceCount() == 0) for (const glm::vec3& p : mesh->Positions) { const int i = all.AddPoint(p); all.AddFace({ i, i, i }); }
				else {
					all.Positions = mesh->Positions;
					all.FaceOffsets = mesh->FaceOffsets;
					all.CornerPoints = mesh->CornerPoints;
				}
			}
			if (const PointCloud* points = real.Points()) for (const glm::vec3& p : points->Positions) { const int i = all.AddPoint(p); all.AddFace({ i, i, i }); }
			if (const Curves* curves = real.CurvesData())
				for (size_t k = 0; k < curves->CurveCount(); k++) {
					const int start = curves->CurveStart(k), size = curves->CurveSize(k), first = static_cast<int>(all.PointCount());
					for (int i = 0; i < size; i++) all.AddPoint(curves->Positions[start + i]);
					for (int i = 0; i < size; i++) {
						const int next = i + 1 < size ? i + 1 : curves->Cyclic(k) ? 0 : i;
						if (onlyPoints || size == 1) all.AddFace({ first + i, first + i, first + i });
						else if (next != i) all.AddFace({ first + i, first + next, first + next });
					}
				}
			return std::make_shared<const MeshSearch>(all);
		}

		// A function field of the hits that `find` gives for each element
		template<DT Out, typename Find, typename Read>
		FieldPtr FromHits(const std::vector<FieldPtr>& inputs, const std::vector<DT>& types, Find find, Read read) {
			return MakeFunction(Out, inputs, types, [find, read](const std::vector<Array>& in, Array& out, size_t n) {
				auto& o = Values<Out>(out);
				for (size_t i = 0; i < n; i++) o[i] = read(find(in, i), Values<DT::Vector>(in[0])[i]);
			});
		}

		void Raycast(ExecContext& c) {
			const Search target = SearchOf(c.Geometry("Target Geometry"));
			if (target->Empty()) c.Error("Target Geometry has no faces");
			const std::vector<FieldPtr> inputs = { c.FieldOr("Source Position", PositionField()), c.Field("Ray Direction"), c.Field("Ray Length") };
			const std::vector<DT> types = { DT::Vector, DT::Vector, DT::Float };
			const auto find = [target](const std::vector<Array>& in, size_t i) {
				return target->Raycast(Values<DT::Vector>(in[0])[i], Values<DT::Vector>(in[1])[i], Values<DT::Float>(in[2])[i]);
			};
			using Hit = MeshSearch::Hit;
			c.Output("Is Hit", FromHits<DT::Bool>(inputs, types, find, [](const Hit& h, const glm::vec3&) { return static_cast<uint8_t>(h.Found); }));
			c.Output("Hit Position", FromHits<DT::Vector>(inputs, types, find, [](const Hit& h, const glm::vec3& from) { return h.Found ? h.Position : from; }));
			c.Output("Hit Normal", FromHits<DT::Vector>(inputs, types, find, [](const Hit& h, const glm::vec3&) { return h.Normal; }));
			c.Output("Hit Distance", FromHits<DT::Float>(inputs, types, find, [](const Hit& h, const glm::vec3&) { return h.Distance; }));
		}

		void Proximity(ExecContext& c) {
			const Search target = ProximityOf(c.Geometry("Target"), c.Prop("Closest", "Surface") == "Points");
			if (target->Empty()) c.Error("Target has nothing to be close to");
			const std::vector<FieldPtr> inputs = { c.FieldOr("Source Position", PositionField()) };
			const auto find = [target](const std::vector<Array>& in, size_t i) { return target->Closest(Values<DT::Vector>(in[0])[i]); };
			using Hit = MeshSearch::Hit;
			c.Output("Position", FromHits<DT::Vector>(inputs, { DT::Vector }, find, [](const Hit& h, const glm::vec3& from) { return h.Found ? h.Position : from; }));
			c.Output("Distance", FromHits<DT::Float>(inputs, { DT::Vector }, find, [](const Hit& h, const glm::vec3&) { return h.Distance; }));
		}

		void SampleNearest(ExecContext& c) {
			const TS::SocketType& type = TS::Find(c.Prop("Data Type", "Float"));
			const std::string value = TS::Typed("Value", type);
			const GeometrySet geometry = Realize(c.Geometry("Mesh"));
			const Search target = std::make_shared<const MeshSearch>(geometry.Mesh() ? *geometry.Mesh() : GeoMesh{});
			if (target->Empty()) { c.Error("Mesh has no faces"); c.Output(value.c_str(), Constant(Scalar{ type.Data })); return; }
			const auto values = std::make_shared<const Array>(EvaluateAs(c.Field(value.c_str()), FieldContext::Of(geometry, Component::Mesh, Domain::Point), type.Data));
			c.Output(value.c_str(), MakeFunction(type.Data, { c.FieldOr("Source Position", PositionField()) }, { DT::Vector },
				[target, values](const std::vector<Array>& in, Array& out, size_t n) {
					std::visit([&](auto& o) {
						using T = typename std::decay_t<decltype(o)>::value_type;
						const auto& v = std::get<std::decay_t<decltype(o)>>(*values);
						for (size_t i = 0; i < n; i++) {
							const MeshSearch::Hit h = target->Closest(Values<DT::Vector>(in[0])[i]);
							if constexpr (std::is_integral_v<T>) o[i] = v[h.Points[h.Weights.x >= h.Weights.y && h.Weights.x >= h.Weights.z ? 0 : h.Weights.y >= h.Weights.z ? 1 : 2]];
							else o[i] = v[h.Points[0]] * h.Weights.x + v[h.Points[1]] * h.Weights.y + v[h.Points[2]] * h.Weights.z;
						}
					}, out);
				}));
		}

		// The surface of a terrain under (or over) a point, in the space of the entity of the graph
		struct Ground {
			glm::vec3 Position, Normal;
			float Slope = 0.0f;
			bool Inside = false;
		};
		Ground GroundAt(const TerrainOfScene& terrain, const glm::mat4& toTerrain, const glm::mat3& normals, const glm::vec3& point) {
			const Terrain::Heightfield& heights = *terrain.Heights;
			const glm::vec3 p = glm::vec3(toTerrain * glm::vec4(point, 1.0f));
			const glm::vec2 xz(p.x, p.z);
			const float step = heights.GetSpacing(), half = heights.GetSize() * 0.5f;
			const glm::vec3 up = glm::normalize(glm::vec3(heights.HeightAt(xz - glm::vec2(step, 0.0f)) - heights.HeightAt(xz + glm::vec2(step, 0.0f)), 2.0f * step,
				heights.HeightAt(xz - glm::vec2(0.0f, step)) - heights.HeightAt(xz + glm::vec2(0.0f, step))));
			Ground g;
			g.Position = glm::vec3(terrain.Transform * glm::vec4(p.x, heights.HeightAt(xz), p.z, 1.0f));
			g.Normal = glm::normalize(normals * up);
			g.Slope = glm::degrees(std::acos(glm::clamp(up.y, -1.0f, 1.0f)));
			g.Inside = std::abs(p.x) <= half && std::abs(p.z) <= half;
			return g;
		}

		void SampleTerrain(ExecContext& c) {
			TerrainOfScene terrain;
			const std::string name = c.Text("Object");
			if (!c.Settings().ObjectTerrain || !c.Settings().ObjectTerrain(name, terrain) || !terrain.Heights) {
				c.Error(name.empty() ? "This entity is not a terrain: choose one in Object" : "No terrain named '" + name + "'");
				return;
			}
			const glm::mat4 toTerrain = glm::inverse(terrain.Transform);
			const glm::mat3 normals = glm::transpose(glm::mat3(toTerrain));
			const auto at = [terrain, toTerrain, normals](const glm::vec3& p) { return GroundAt(terrain, toTerrain, normals, p); };
			const FieldPtr from = c.FieldOr("Position", PositionField());
			c.Output("Ground", Map1<DT::Vector, DT::Vector>(from, [at](const glm::vec3& p) { return at(p).Position; }));
			c.Output("Height", Map1<DT::Float, DT::Vector>(from, [at](const glm::vec3& p) { return at(p).Position.y; }));
			c.Output("Normal", Map1<DT::Vector, DT::Vector>(from, [at](const glm::vec3& p) { return at(p).Normal; }));
			c.Output("Slope", Map1<DT::Float, DT::Vector>(from, [at](const glm::vec3& p) { return at(p).Slope; }));
			c.Output("Inside", Map1<DT::Bool, DT::Vector>(from, [at](const glm::vec3& p) { return static_cast<uint8_t>(at(p).Inside); }));
		}

		// The faces of the mesh as triangles, a part per material slot
		std::vector<FracturePart> PartsOf(const GeoMesh& mesh) {
			std::vector<FracturePart> parts(std::max<size_t>(mesh.Materials.size(), 1));
			const Array* storedUv = mesh.CornerAttributes.Find("uv_map");
			const Array* storedSlot = mesh.FaceAttributes.Find("material_index");
			const Array uv = storedUv ? Convert(*storedUv, DT::Vector) : MakeArray(DT::Vector, mesh.CornerCount());
			const Array slot = storedSlot ? Convert(*storedSlot, DT::Int) : MakeArray(DT::Int, mesh.FaceCount());
			for (size_t f = 0; f < mesh.FaceCount(); f++) {
				const int start = mesh.FaceStart(f), size = mesh.FaceSize(f);
				std::vector<glm::vec3> polygon(size);
				for (int i = 0; i < size; i++) polygon[i] = mesh.Positions[mesh.CornerPoints[start + i]];
				if (size < 3) continue;
				FracturePart& part = parts[std::clamp<int>(Values<DT::Int>(slot)[f], 0, static_cast<int>(parts.size()) - 1)];
				const uint32_t first = static_cast<uint32_t>(part.Vertices.size());
				const glm::vec3 normal = GeoMath::PolygonNormal(polygon.data(), polygon.size());
				const float length = glm::length(normal);
				for (int i = 0; i < size; i++) {
					Vertex v{};
					v.Position = polygon[i];
					v.Normal = length > 0.0f ? normal / length : glm::vec3(0.0f, 1.0f, 0.0f);
					v.TexCoords = glm::vec2(Values<DT::Vector>(uv)[start + i]);
					part.Vertices.push_back(v);
				}
				const auto add = [&](int a, int b, int d) { part.Indices.insert(part.Indices.end(), { first + a, first + b, first + d }); };
				if (size == 3) add(0, 1, 2);
				else for (const auto& t : GeoMath::TriangulatePolygon(polygon)) add(t[0], t[1], t[2]);
			}
			return parts;
		}

		GeoMesh PieceMesh(const FracturePiece& piece, const std::vector<std::string>& materials) {
			GeoMesh mesh;
			mesh.Materials = materials;
			std::map<std::tuple<float, float, float>, int> welded;
			std::vector<glm::vec3> uvs;
			std::vector<int32_t> slots;
			std::vector<uint8_t> inside;
			for (size_t p = 0; p < piece.Parts.size(); p++) {
				const FracturePart& part = piece.Parts[p];
				const auto point = [&](uint32_t i) {
					const glm::vec3 at = part.Vertices[i].Position - piece.Center;
					const auto [it, added] = welded.try_emplace({ at.x, at.y, at.z }, 0);
					if (added) it->second = mesh.AddPoint(at);
					return it->second;
				};
				for (size_t i = 0; i + 2 < part.Indices.size(); i += 3) {
					const uint32_t* v = part.Indices.data() + i;
					const int a = point(v[0]), b = point(v[1]), d = point(v[2]);
					if (a == b || b == d || a == d) continue;
					mesh.AddFace({ a, b, d });
					for (int k = 0; k < 3; k++) uvs.emplace_back(part.Vertices[v[k]].TexCoords, 0.0f);
					slots.push_back(static_cast<int32_t>(p));
					inside.push_back(p + 1 == piece.Parts.size() ? 1 : 0);
				}
			}
			mesh.CornerAttributes.Set("uv_map", std::move(uvs));
			mesh.FaceAttributes.Set("material_index", std::move(slots));
			mesh.FaceAttributes.Set("inside", std::move(inside));
			mesh.SyncAttributeSizes();
			return mesh;
		}

		void FractureMesh(ExecContext& c) {
			const GeometrySet geometry = Realize(c.Geometry("Mesh"));
			GeometrySet out;
			if (geometry.HasMesh()) {
				const std::string pattern = c.Prop("Pattern", "Even");
				FractureSettings settings;
				settings.Pieces = std::clamp(c.Int("Pieces"), 1, 500);
				settings.Seed = static_cast<uint32_t>(c.Int("Seed"));
				settings.InsideScale = std::max(c.Float("Inside Scale"), 0.01f);
				settings.Shape = pattern == "Clustered" ? FractureSettings::Pattern::Clustered : pattern == "Splinters" ? FractureSettings::Pattern::Splinters : FractureSettings::Pattern::Even;
				const FractureResult result = Fracture(PartsOf(*geometry.Mesh()), settings);
				if (!result.Closed) c.Error("The mesh has holes: some cuts may be missing");
				std::vector<std::string> materials = geometry.Mesh()->Materials;
				if (materials.empty()) materials.emplace_back();
				materials.push_back(c.Text("Inside Material").empty() ? materials.front() : c.Text("Inside Material"));
				Instances instances;
				for (const FracturePiece& piece : result.Pieces) {
					GeometrySet one;
					one.SetMesh(PieceMesh(piece, materials));
					glm::mat4 at(1.0f);
					at[3] = glm::vec4(piece.Center, 1.0f);
					instances.Transforms.push_back(at);
					instances.References.push_back(instances.AddSource(std::make_shared<const GeometrySet>(std::move(one))));
				}
				out.SetInstances(std::move(instances));
			}
			c.Output("Instances", std::move(out));
		}
	}

	void RegisterSurroundingNodes(NodeDefinitions& defs) {
		const char* category = "Surroundings";

		defs.Add("Geo.Raycast", "Raycast", category, kGeometryColor, 190.0f, [](Node& n) {
			n.Inputs = { Implicit("Target Geometry", PinType::Geometry), Implicit("Source Position", PinType::Vec3), V("Ray Direction", glm::vec3(0.0f, -1.0f, 0.0f)), F("Ray Length", 100.0f, 0.0f, 100000.0f) };
			n.Outputs = { Out("Is Hit", PinType::Bool), Out("Hit Position", PinType::Vec3), Out("Hit Normal", PinType::Vec3), Out("Hit Distance", PinType::Float) };
		}, Raycast).Description = "A ray from each element to the faces of another geometry (an entity's, through Object Info set to Relative). Without a hit, Hit Position is where it started";

		auto& proximity = defs.Add("Geo.Proximity", "Geometry Proximity", category, kGeometryColor, 190.0f, [](Node& n) {
			n.Inputs = { Implicit("Target", PinType::Geometry), Implicit("Source Position", PinType::Vec3) };
			n.Outputs = { Out("Position", PinType::Vec3), Out("Distance", PinType::Float) };
			n.Properties["Closest"] = "Surface";
		}, Proximity);
		proximity.Enums = { { "Closest", { "Surface", "Points" } } };
		proximity.Description = "The place of another geometry closest to each element, and how far it is. Surface: its faces and its curves. Use it to keep grass off a road";

		auto& nearest = defs.Add("Geo.SampleNearestSurface", "Sample Nearest Surface", category, kAttributeColor, 200.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry) };
			TS::AddInputs(n.Inputs, "Value", TS::FieldTypes());
			n.Inputs.push_back(Implicit("Source Position", PinType::Vec3));
			TS::AddOutputs(n.Outputs, "Value", TS::FieldTypes());
			n.Properties["Data Type"] = "Float";
		}, SampleNearest);
		nearest.Enums = { { "Data Type", TS::Names(TS::FieldTypes()) } };
		nearest.PinVisible = [](const Node& n, const Pin& p) { return TS::Visible(n, p); };
		nearest.Description = "The value of the field at the place of the mesh closest to each element: its color, its normal, an attribute";

		defs.Add("Geo.SampleTerrain", "Sample Terrain", category, kGeometryColor, 180.0f, [](Node& n) {
			n.Inputs = { In("Object", PinType::String), Implicit("Position", PinType::Vec3) };
			n.Outputs = { Out("Ground", PinType::Vec3), Out("Height", PinType::Float), Out("Normal", PinType::Vec3), Out("Slope", PinType::Float), Out("Inside", PinType::Bool) };
		}, SampleTerrain).Description = "The ground of a terrain under each element: link Ground to Set Position to lay something on it. Slope in degrees. Object empty: the terrain of this entity";

		auto& fracture = defs.Add("Geo.FractureMesh", "Fracture Mesh", category, kGeometryColor, 190.0f, [](Node& n) {
			n.Inputs = { Implicit("Mesh", PinType::Geometry), I("Pieces", 20, 1, 500), I("Seed", 1), In("Inside Material", PinType::Material), F("Inside Scale", 1.0f, 0.01f, 100.0f) };
			n.Outputs = { Out("Instances", PinType::Geometry) };
			n.Properties["Pattern"] = "Even";
		}, FractureMesh);
		fracture.Enums = { { "Pattern", { "Even", "Clustered", "Splinters" } } };
		fracture.Description = "Breaks a closed mesh. Each piece is an instance placed at its middle: move, turn or scale them with the instance nodes. The cut faces have the attribute \"inside\"";
	}

}
