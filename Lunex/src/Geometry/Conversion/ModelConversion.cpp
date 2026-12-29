#include "stpch.h"
#include "ModelConversion.h"
#include "ModelNormals.h"

#include "Animation/Skin/VertexGroups.h"
#include "Geometry/Data/GeoMath.h"
#include "Resources/Mesh/Model.h"

#include <map>
#include <tuple>

namespace Lunex::Geo::ModelConversion {

	namespace {
		// Vertices and triangles of one material slot
		struct Submesh {
			std::vector<Vertex> Vertices;
			std::vector<uint32_t> Indices;
			std::map<std::tuple<int, float, float, float, float, float, float, float, float, int, int, int>, uint32_t> Shared;   // smooth vertices: point + UVs + color + normal
		};

		void ComputeTangents(Submesh& s) {
			std::vector<glm::vec3> tan(s.Vertices.size(), glm::vec3(0.0f)), bit(s.Vertices.size(), glm::vec3(0.0f));
			for (size_t i = 0; i + 2 < s.Indices.size(); i += 3) {
				const uint32_t a = s.Indices[i], b = s.Indices[i + 1], c = s.Indices[i + 2];
				const Vertex &va = s.Vertices[a], &vb = s.Vertices[b], &vc = s.Vertices[c];
				const glm::vec3 e1 = vb.Position - va.Position, e2 = vc.Position - va.Position;
				const glm::vec2 d1 = vb.TexCoords - va.TexCoords, d2 = vc.TexCoords - va.TexCoords;
				const float det = d1.x * d2.y - d2.x * d1.y;
				if (std::abs(det) < 1e-12f) continue;
				const float r = 1.0f / det;
				const glm::vec3 t = (e1 * d2.y - e2 * d1.y) * r, bt = (e2 * d1.x - e1 * d2.x) * r;
				for (uint32_t k : { a, b, c }) { tan[k] += t; bit[k] += bt; }
			}
			for (size_t i = 0; i < s.Vertices.size(); i++) {
				Vertex& v = s.Vertices[i];
				glm::vec3 t = tan[i] - v.Normal * glm::dot(v.Normal, tan[i]);
				if (glm::dot(t, t) < 1e-16f) {   // no UVs here: any direction across the normal
					t = glm::cross(v.Normal, std::abs(v.Normal.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0));
				}
				t = glm::normalize(t);
				const float handedness = glm::dot(glm::cross(v.Normal, t), bit[i]) < 0.0f ? -1.0f : 1.0f;
				v.Tangent = t;
				v.Bitangent = glm::cross(v.Normal, t) * handedness;
			}
		}
	}

	ModelResult ToModel(const GeometrySet& geometry) { return CreateModel(BuildModelData(geometry)); }

	ModelResult CreateModel(ModelData&& data) {
		ModelResult result;
		result.Triangles = data.Triangles;
		result.Materials = std::move(data.Materials);
		if (data.Meshes.empty()) return result;
		std::vector<Ref<Mesh>> meshes;
		std::vector<uint32_t> slotOfMesh;
		for (ModelData::MeshData& m : data.Meshes) {
			meshes.push_back(CreateRef<Mesh>(m.Vertices, m.Indices));
			slotOfMesh.push_back(m.Slot);
		}
		result.Model = Model::CreateFromMeshes(std::move(meshes), std::move(slotOfMesh));
		return result;
	}

	ModelData BuildModelData(const GeometrySet& geometry) {
		ModelData result;
		const GeometrySet realized = Realize(geometry);
		const GeoMesh* mesh = realized.Mesh();
		if (!mesh || mesh->FaceCount() == 0) return result;

		const size_t faces = mesh->FaceCount();
		auto faceValues = [&](const char* name, DataType type) {
			const Array* a = mesh->FaceAttributes.Find(name);
			return a ? Convert(*a, type) : MakeArray(type, faces);
		};
		const Array smoothArray = faceValues("smooth", DataType::Bool);
		const Array materialArray = faceValues("material_index", DataType::Int);
		const auto& smooth = Values<DataType::Bool>(smoothArray);
		const auto& material = Values<DataType::Int>(materialArray);
		const Array* uvStored = mesh->CornerAttributes.Find("uv_map");
		const Array uvArray = uvStored ? Convert(*uvStored, DataType::Vector) : MakeArray(DataType::Vector, mesh->CornerCount());
		const auto& uvs = Values<DataType::Vector>(uvArray);
		// Second UV set and vertex colors, when the geometry has them (FromModel keeps them)
		const Array* uv1Stored = mesh->CornerAttributes.Find("uv_map_1");
		const Array uv1Array = uv1Stored ? Convert(*uv1Stored, DataType::Vector) : MakeArray(DataType::Vector, mesh->CornerCount());
		const auto& uvs1 = Values<DataType::Vector>(uv1Array);
		const Array* colorStored = mesh->CornerAttributes.Find("color");
		const Array colorArray = colorStored ? Convert(*colorStored, DataType::Color) : Array(std::vector<glm::vec4>(mesh->CornerCount(), glm::vec4(1.0f)));
		const auto& colors = Values<DataType::Color>(colorArray);

		const std::vector<glm::vec3> normals = ModelNormals::Corners(*mesh, smooth);

		const int slots = std::max<int>(1, static_cast<int>(mesh->Materials.size()));
		std::vector<Submesh> submeshes(slots);
		for (size_t f = 0; f < faces; f++) {
			const int start = mesh->FaceStart(f), size = mesh->FaceSize(f);
			if (size < 3) continue;
			Submesh& s = submeshes[std::clamp(material[f], 0, slots - 1)];
			std::vector<uint32_t> corner(size);
			for (int i = 0; i < size; i++) {
				const int c = start + i, p = mesh->CornerPoints[c];
				const glm::vec2 uv(uvs[c]), uv1(uvs1[c]);
				const glm::vec4& color = colors[c];
				const glm::vec3& normal = normals[c];
				if (smooth[f]) {
					const glm::ivec3 rounded(glm::round(normal * 1000.0f));   // (worked out from each face: never the same to the last bit)
					auto [it, added] = s.Shared.try_emplace({ p, uv.x, uv.y, uv1.x, uv1.y, color.r, color.g, color.b, color.a, rounded.x, rounded.y, rounded.z }, static_cast<uint32_t>(s.Vertices.size()));
					if (!added) { corner[i] = it->second; continue; }
				}
				Vertex v{};
				v.Position = mesh->Positions[p];
				v.Normal = normal;
				v.TexCoords = uv;
				v.TexCoords1 = uv1;
				v.Color = color;
				corner[i] = static_cast<uint32_t>(s.Vertices.size());
				s.Vertices.push_back(v);
			}
			auto triangle = [&](int a, int b, int c) { s.Indices.insert(s.Indices.end(), { corner[a], corner[b], corner[c] }); };
			if (size == 3) triangle(0, 1, 2);
			else if (size == 4) {
				auto pos = [&](int i) { return mesh->Positions[mesh->CornerPoints[start + i]]; };
				if (glm::distance(pos(0), pos(2)) <= glm::distance(pos(1), pos(3))) { triangle(0, 1, 2); triangle(0, 2, 3); }
				else { triangle(1, 2, 3); triangle(1, 3, 0); }
			}
			else {
				std::vector<glm::vec3> polygon;
				for (int i = 0; i < size; i++) polygon.push_back(mesh->Positions[mesh->CornerPoints[start + i]]);
				for (const auto& t : GeoMath::TriangulatePolygon(polygon)) triangle(t[0], t[1], t[2]);
			}
		}

		for (int slot = 0; slot < slots; slot++) {
			Submesh& s = submeshes[slot];
			if (s.Indices.empty()) continue;
			ComputeTangents(s);
			result.Triangles += s.Indices.size() / 3;
			ModelData::MeshData m;
			m.Slot = static_cast<uint32_t>(result.Materials.size());
			m.Vertices = std::move(s.Vertices);
			m.Indices = std::move(s.Indices);
			result.Meshes.push_back(std::move(m));
			result.Materials.push_back(slot < static_cast<int>(mesh->Materials.size()) ? mesh->Materials[slot] : std::string());
		}
		return result;
	}

	GeoMesh FromModel(const Model& model, const std::vector<std::string>& materials, const Anim::SkinWeights* groups) {
		std::vector<Triangles> parts;
		const auto& slots = model.GetSubmeshMaterialIndices();
		for (size_t m = 0; m < model.GetMeshes().size(); m++) {
			const Mesh& source = *model.GetMeshes()[m];
			parts.push_back({ source.GetVertices().data(), source.GetVertices().size(), &source.GetIndices(), m < slots.size() ? slots[m] : 0 });
		}
		GeoMesh mesh = FromTriangles(parts, materials);
		if (!groups || groups->Groups.empty() || !Anim::Fits(*groups, model)) return mesh;

		// The points were welded by position: the largest weight of the vertices of each
		std::map<std::tuple<float, float, float>, size_t> at;
		for (size_t i = 0; i < mesh.Positions.size(); i++) at.try_emplace({ mesh.Positions[i].x, mesh.Positions[i].y, mesh.Positions[i].z }, i);
		std::vector<std::vector<float>> values(groups->Groups.size(), std::vector<float>(mesh.Positions.size(), 0.0f));
		for (size_t m = 0; m < model.GetMeshes().size(); m++) {
			const auto& vertices = model.GetMeshes()[m]->GetVertices();
			for (size_t v = 0; v < vertices.size(); v++) {
				const auto found = at.find({ vertices[v].Position.x, vertices[v].Position.y, vertices[v].Position.z });
				if (found == at.end()) continue;
				for (const Anim::Influence& i : groups->Meshes[m][v])
					if (i.Group >= 0 && i.Group < static_cast<int>(values.size())) values[i.Group][found->second] = std::max(values[i.Group][found->second], i.Weight);
			}
		}
		for (size_t g = 0; g < values.size(); g++) mesh.PointAttributes.Set(groups->Groups[g], std::move(values[g]));
		return mesh;
	}

	GeoMesh FromTriangles(const std::vector<Triangles>& parts, const std::vector<std::string>& materials) {
		GeoMesh mesh;
		std::vector<glm::vec3> normals;
		std::map<std::tuple<float, float, float>, int> welded;
		std::vector<glm::vec3> uvs, uvs1;
		std::vector<glm::vec4> colors;
		bool hasUV1 = false, hasColor = false;
		std::vector<uint8_t> smooth;
		std::vector<int32_t> materialIndex;
		for (const Triangles& part : parts) {
			const Vertex* vertices = part.Vertices;
			const auto& indices = *part.Indices;
			std::vector<int> point(part.VertexCount);
			for (size_t v = 0; v < part.VertexCount; v++) {
				const glm::vec3& p = vertices[v].Position;
				auto [it, added] = welded.try_emplace({ p.x, p.y, p.z }, 0);
				if (added) it->second = mesh.AddPoint(p);
				point[v] = it->second;
			}
			for (size_t i = 0; i + 2 < indices.size(); i += 3) {
				const uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2];
				if (point[a] == point[b] || point[b] == point[c] || point[a] == point[c]) continue;
				mesh.AddFace({ point[a], point[b], point[c] });
				const glm::vec3 n = glm::cross(vertices[b].Position - vertices[a].Position, vertices[c].Position - vertices[a].Position);
				const float l = glm::length(n);
				bool isSmooth = false;
				for (uint32_t k : { a, b, c }) {
					uvs.emplace_back(vertices[k].TexCoords, 0.0f);
					uvs1.emplace_back(vertices[k].TexCoords1, 0.0f);
					colors.push_back(vertices[k].Color);
					const float length = glm::length(vertices[k].Normal);
					normals.push_back(length > 1e-8f ? vertices[k].Normal / length : l > 1e-20f ? n / l : glm::vec3(0, 1, 0));
					hasUV1 = hasUV1 || vertices[k].TexCoords1 != glm::vec2(0.0f);
					hasColor = hasColor || vertices[k].Color != glm::vec4(1.0f);
					if (l > 1e-20f && glm::dot(vertices[k].Normal, n / l) < 0.9998f) isSmooth = true;
				}
				smooth.push_back(isSmooth ? 1 : 0);
				materialIndex.push_back(static_cast<int32_t>(part.Slot));
			}
		}
		ModelNormals::Keep(mesh, normals, smooth);
		mesh.Materials = materials;
		if (mesh.Materials.empty()) mesh.Materials.push_back("");
		for (int32_t& index : materialIndex) index = std::min<int32_t>(index, static_cast<int32_t>(mesh.Materials.size()) - 1);
		mesh.CornerAttributes.Set("uv_map", std::move(uvs));
		if (hasUV1) mesh.CornerAttributes.Set("uv_map_1", std::move(uvs1));
		if (hasColor) mesh.CornerAttributes.Set("color", std::move(colors));
		mesh.FaceAttributes.Set("smooth", std::move(smooth));
		mesh.FaceAttributes.Set("material_index", std::move(materialIndex));
		mesh.SyncAttributeSizes();
		return mesh;
	}

}
