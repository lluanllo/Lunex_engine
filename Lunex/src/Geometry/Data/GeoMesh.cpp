#include "stpch.h"
#include "GeoMesh.h"

#include <algorithm>
#include <functional>

namespace Lunex::Geo {

	size_t GeoMesh::DomainSize(Domain domain) const {
		switch (domain) {
			case Domain::Point: return PointCount();
			case Domain::Face: return FaceCount();
			case Domain::Corner: return CornerCount();
			default: return 0;
		}
	}

	AttributeSet* GeoMesh::Attributes(Domain domain) {
		switch (domain) {
			case Domain::Point: return &PointAttributes;
			case Domain::Face: return &FaceAttributes;
			case Domain::Corner: return &CornerAttributes;
			default: return nullptr;
		}
	}

	const AttributeSet* GeoMesh::Attributes(Domain domain) const {
		return const_cast<GeoMesh*>(this)->Attributes(domain);
	}

	void GeoMesh::AddFace(const int* points, size_t count) {
		CornerPoints.insert(CornerPoints.end(), points, points + count);
		FaceOffsets.push_back(static_cast<int>(CornerPoints.size()));
	}

	void GeoMesh::SyncAttributeSizes() {
		PointAttributes.Resize(PointCount());
		FaceAttributes.Resize(FaceCount());
		CornerAttributes.Resize(CornerCount());
	}

	std::vector<glm::vec3> GeoMesh::FaceNormals() const {
		std::vector<glm::vec3> normals(FaceCount(), glm::vec3(0.0f, 1.0f, 0.0f));
		for (size_t f = 0; f < FaceCount(); f++) {
			// Newell's method: robust for any polygon
			glm::vec3 n(0.0f);
			const int start = FaceStart(f), size = FaceSize(f);
			for (int i = 0; i < size; i++) {
				const glm::vec3& a = Positions[CornerPoints[start + i]];
				const glm::vec3& b = Positions[CornerPoints[start + (i + 1) % size]];
				n += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
			}
			const float len = glm::length(n);
			if (len > 1e-12f) normals[f] = n / len;
		}
		return normals;
	}

	std::vector<glm::vec3> GeoMesh::PointNormals() const {
		std::vector<glm::vec3> normals(PointCount(), glm::vec3(0.0f));
		for (size_t f = 0; f < FaceCount(); f++) {
			glm::vec3 n(0.0f);   // unnormalized: weighted by area
			const int start = FaceStart(f), size = FaceSize(f);
			for (int i = 0; i < size; i++) {
				const glm::vec3& a = Positions[CornerPoints[start + i]];
				const glm::vec3& b = Positions[CornerPoints[start + (i + 1) % size]];
				n += glm::vec3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
			}
			for (int i = 0; i < size; i++) normals[CornerPoints[start + i]] += n;
		}
		for (glm::vec3& n : normals) {
			const float len = glm::length(n);
			n = len > 1e-12f ? n / len : glm::vec3(0.0f, 1.0f, 0.0f);
		}
		return normals;
	}

	std::vector<glm::vec3> GeoMesh::FaceCenters() const {
		std::vector<glm::vec3> centers(FaceCount(), glm::vec3(0.0f));
		for (size_t f = 0; f < FaceCount(); f++) {
			const int start = FaceStart(f), size = FaceSize(f);
			for (int i = 0; i < size; i++) centers[f] += Positions[CornerPoints[start + i]];
			if (size > 0) centers[f] /= static_cast<float>(size);
		}
		return centers;
	}

	std::vector<float> GeoMesh::FaceAreas() const {
		std::vector<float> areas(FaceCount(), 0.0f);
		for (size_t f = 0; f < FaceCount(); f++) {
			const int start = FaceStart(f), size = FaceSize(f);
			glm::vec3 n(0.0f);
			const glm::vec3& o = Positions[CornerPoints[start]];
			for (int i = 1; i + 1 < size; i++)
				n += glm::cross(Positions[CornerPoints[start + i]] - o, Positions[CornerPoints[start + i + 1]] - o);
			areas[f] = 0.5f * glm::length(n);
		}
		return areas;
	}

	namespace {
		// Average of the source values feeding every target element
		template<typename T>
		std::vector<T> Average(const std::vector<T>& src, size_t targets, const std::function<void(const std::function<void(size_t target, size_t source)>&)>& pairs) {
			std::vector<T> sum(targets, T(0));
			std::vector<int> count(targets, 0);
			pairs([&](size_t t, size_t s) { sum[t] += src[s]; count[t]++; });
			for (size_t i = 0; i < targets; i++) if (count[i] > 0) sum[i] /= static_cast<float>(count[i]);
			return sum;
		}
	}

	Array GeoMesh::Adapt(const Array& values, Domain from, Domain to) const {
		if (from == to) return values;
		// Integers and booleans are averaged as floats, then converted back
		const DataType type = TypeOf(values);
		const DataType work = (type == DataType::Int || type == DataType::Bool) ? DataType::Float : type;
		const Array src = Convert(values, work);
		const size_t faces = FaceCount();

		// corner -> point / face -> corner are gathers; the rest average
		auto eachCorner = [&](const std::function<void(size_t face, size_t corner)>& fn) {
			for (size_t f = 0; f < faces; f++)
				for (int c = FaceOffsets[f]; c < FaceOffsets[f + 1]; c++) fn(f, static_cast<size_t>(c));
		};
		Array out = std::visit([&](const auto& v) -> Array {
			using T = typename std::decay_t<decltype(v)>::value_type;
			if (from == Domain::Point && to == Domain::Corner) {
				std::vector<T> r(CornerCount());
				for (size_t c = 0; c < r.size(); c++) r[c] = v[CornerPoints[c]];
				return r;
			}
			if (from == Domain::Face && to == Domain::Corner) {
				std::vector<T> r(CornerCount());
				eachCorner([&](size_t f, size_t c) { r[c] = v[f]; });
				return r;
			}
			if (from == Domain::Point && to == Domain::Face)
				return Average<T>(v, faces, [&](const auto& add) { eachCorner([&](size_t f, size_t c) { add(f, CornerPoints[c]); }); });
			if (from == Domain::Corner && to == Domain::Face)
				return Average<T>(v, faces, [&](const auto& add) { eachCorner([&](size_t f, size_t c) { add(f, c); }); });
			if (from == Domain::Face && to == Domain::Point)
				return Average<T>(v, PointCount(), [&](const auto& add) { eachCorner([&](size_t f, size_t c) { add(CornerPoints[c], f); }); });
			if (from == Domain::Corner && to == Domain::Point)
				return Average<T>(v, PointCount(), [&](const auto& add) { eachCorner([&](size_t, size_t c) { add(CornerPoints[c], c); }); });
			return std::vector<T>(DomainSize(to), T(0));
		}, src);
		return Convert(out, type);
	}

	void GeoMesh::Append(const GeoMesh& other) {
		const size_t points = PointCount(), faces = FaceCount(), corners = CornerCount();
		// Material slots of the other mesh mapped onto this one's (added when new). A mesh without
		// slots uses the default material: slot "" once the other mesh brings materials
		if (Materials.empty() && faces > 0 && !other.Materials.empty()) Materials.push_back("");
		std::vector<std::string> otherSlots = other.Materials;
		if (otherSlots.empty() && !Materials.empty() && other.FaceCount() > 0) otherSlots.push_back("");
		std::vector<int> slotMap(otherSlots.size());
		for (size_t s = 0; s < otherSlots.size(); s++) {
			auto it = std::find(Materials.begin(), Materials.end(), otherSlots[s]);
			if (it == Materials.end()) { Materials.push_back(otherSlots[s]); it = Materials.end() - 1; }
			slotMap[s] = static_cast<int>(it - Materials.begin());
		}

		Positions.insert(Positions.end(), other.Positions.begin(), other.Positions.end());
		for (int c : other.CornerPoints) CornerPoints.push_back(c + static_cast<int>(points));
		for (size_t f = 1; f < other.FaceOffsets.size(); f++) FaceOffsets.push_back(other.FaceOffsets[f] + static_cast<int>(corners));

		PointAttributes.Append(other.PointAttributes, points, other.PointCount());
		CornerAttributes.Append(other.CornerAttributes, corners, other.CornerCount());
		AttributeSet otherFaces = other.FaceAttributes;
		if (Array* indices = otherFaces.Find("material_index"); indices && !slotMap.empty()) {
			Array remapped = Convert(*indices, DataType::Int);
			for (int32_t& i : Values<DataType::Int>(remapped)) i = slotMap[static_cast<size_t>(std::clamp(i, 0, static_cast<int>(slotMap.size()) - 1))];
			otherFaces.Set("material_index", std::move(remapped));
		}
		else if (!slotMap.empty()) {
			otherFaces.Set("material_index", FilledArray(Scalar::Int(slotMap[0]), other.FaceCount()));
		}
		FaceAttributes.Append(otherFaces, faces, other.FaceCount());
	}

}
