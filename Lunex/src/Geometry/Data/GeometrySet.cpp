#include "stpch.h"
#include "GeometrySet.h"

#include <glm/gtc/matrix_inverse.hpp>

namespace Lunex::Geo {

	// ============================================================================
	// CURVES
	// ============================================================================

	bool Curves::Cyclic(size_t c) const {
		const Array* cyclic = CurveAttributes.Find("cyclic");
		return cyclic && ValueAt(*cyclic, c).AsBool();
	}

	void Curves::AddCurve(const std::vector<glm::vec3>& points, bool cyclic) {
		Positions.insert(Positions.end(), points.begin(), points.end());
		CurveOffsets.push_back(static_cast<int>(Positions.size()));
		if (!CurveAttributes.Has("cyclic")) CurveAttributes.Set("cyclic", MakeArray(DataType::Bool, CurveCount() - 1));
		AppendArray(*CurveAttributes.Find("cyclic"), FilledArray(Scalar::Bool(cyclic), 1));
		PointAttributes.Resize(PointCount());
		CurveAttributes.Resize(CurveCount());
	}

	std::vector<glm::vec3> Curves::Tangents() const {
		std::vector<glm::vec3> t(PointCount(), glm::vec3(0.0f, 0.0f, 1.0f));
		for (size_t c = 0; c < CurveCount(); c++) {
			const int start = CurveStart(c), n = CurveSize(c);
			const bool cyclic = Cyclic(c);
			for (int i = 0; i < n; i++) {
				const int prev = i > 0 ? i - 1 : (cyclic ? n - 1 : 0);
				const int next = i + 1 < n ? i + 1 : (cyclic ? 0 : n - 1);
				const glm::vec3 d = Positions[start + next] - Positions[start + prev];
				if (glm::dot(d, d) > 1e-20f) t[start + i] = glm::normalize(d);
			}
		}
		return t;
	}

	std::vector<glm::vec3> Curves::Normals() const {
		// Minimum twist: the first normal is perpendicular to the first tangent, then carried along
		const std::vector<glm::vec3> tangents = Tangents();
		std::vector<glm::vec3> normals(PointCount(), glm::vec3(0.0f, 0.0f, 1.0f));
		const Array* upright = CurveAttributes.Find("upright");
		const Array uprights = upright ? Convert(*upright, DataType::Bool) : MakeArray(DataType::Bool, CurveCount());
		const auto& uprightAt = Values<DataType::Bool>(uprights);
		for (size_t c = 0; c < CurveCount(); c++) {
			const int start = CurveStart(c), n = CurveSize(c);
			if (n == 0) continue;
			const glm::vec3 t0 = tangents[start];
			glm::vec3 ref = std::abs(t0.z) < 0.9f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
			glm::vec3 normal = glm::normalize(ref - t0 * glm::dot(ref, t0));
			if (uprightAt[c]) {
				for (int i = 0; i < n; i++) {
					const glm::vec3 side = glm::cross(tangents[start + i], glm::vec3(0.0f, 1.0f, 0.0f));
					const float length = glm::length(side);
					if (length > 1e-4f) normal = side / length;   // (straight up: as the one before)
					normals[start + i] = normal;
				}
				continue;
			}
			normals[start] = normal;
			for (int i = 1; i < n; i++) {
				const glm::vec3 a = tangents[start + i - 1], b = tangents[start + i];
				const glm::vec3 axis = glm::cross(a, b);
				const float s = glm::length(axis), cosine = glm::clamp(glm::dot(a, b), -1.0f, 1.0f);
				if (s > 1e-6f) {   // rotate the normal by the turn between the tangents (Rodrigues)
					const glm::vec3 k = axis / s;
					normal = normal * cosine + glm::cross(k, normal) * s + k * glm::dot(k, normal) * (1.0f - cosine);
				}
				normal = glm::normalize(normal - b * glm::dot(normal, b));
				normals[start + i] = normal;
			}
		}
		// Tilt turns the normal around the tangent
		if (const Array* tilt = PointAttributes.Find("tilt")) {
			const Array t = Convert(*tilt, DataType::Float);
			const auto& values = Values<DataType::Float>(t);
			for (size_t i = 0; i < normals.size(); i++) {
				if (values[i] == 0.0f) continue;
				const glm::vec3 k = tangents[i];
				const float cs = std::cos(values[i]), sn = std::sin(values[i]);
				normals[i] = normals[i] * cs + glm::cross(k, normals[i]) * sn;
			}
		}
		return normals;
	}

	std::vector<float> Curves::Lengths() const {
		std::vector<float> lengths(CurveCount(), 0.0f);
		for (size_t c = 0; c < CurveCount(); c++) {
			const int start = CurveStart(c), n = CurveSize(c);
			for (int i = 1; i < n; i++) lengths[c] += glm::distance(Positions[start + i - 1], Positions[start + i]);
			if (Cyclic(c) && n > 1) lengths[c] += glm::distance(Positions[start + n - 1], Positions[start]);
		}
		return lengths;
	}

	Array Curves::Adapt(const Array& values, Domain from, Domain to) const {
		if (from == to) return values;
		const DataType type = TypeOf(values);
		if (from == Domain::Curve && to == Domain::Point) {
			std::vector<int> index(PointCount());
			for (size_t c = 0; c < CurveCount(); c++)
				for (int p = CurveOffsets[c]; p < CurveOffsets[c + 1]; p++) index[p] = static_cast<int>(c);
			return Gather(values, index);
		}
		if (from == Domain::Point && to == Domain::Curve) {
			const Array src = Convert(values, type == DataType::Int || type == DataType::Bool ? DataType::Float : type);
			Array out = std::visit([&](const auto& v) -> Array {
				using T = typename std::decay_t<decltype(v)>::value_type;
				std::vector<T> r(CurveCount(), T(0));
				for (size_t c = 0; c < CurveCount(); c++) {
					const int n = CurveSize(c);
					for (int p = CurveOffsets[c]; p < CurveOffsets[c + 1]; p++) r[c] += v[p];
					if (n > 0) r[c] /= static_cast<float>(n);
				}
				return r;
			}, src);
			return Convert(out, type);
		}
		return MakeArray(type, to == Domain::Point ? PointCount() : CurveCount());
	}

	// ============================================================================
	// INSTANCES / SET
	// ============================================================================

	int Instances::AddSource(std::shared_ptr<const GeometrySet> source) {
		for (size_t i = 0; i < Sources.size(); i++) if (Sources[i] == source) return static_cast<int>(i);
		Sources.push_back(std::move(source));
		return static_cast<int>(Sources.size()) - 1;
	}

	namespace {
		template<typename T>
		T& ForWrite(std::shared_ptr<T>& component) {
			if (!component) component = std::make_shared<T>();
			else if (component.use_count() > 1) component = std::make_shared<T>(*component);
			return *component;
		}
	}

	GeoMesh& GeometrySet::MeshForWrite() { return ForWrite(m_Mesh); }
	PointCloud& GeometrySet::PointsForWrite() { return ForWrite(m_Points); }
	Curves& GeometrySet::CurvesForWrite() { return ForWrite(m_Curves); }
	Instances& GeometrySet::InstancesForWrite() { return ForWrite(m_Instances); }
	std::vector<ParticleEmitter>& GeometrySet::EmittersForWrite() { return ForWrite(m_Emitters); }

	void GeometrySet::Remove(Component component) {
		switch (component) {
			case Component::Mesh: m_Mesh.reset(); break;
			case Component::Points: m_Points.reset(); break;
			case Component::Curves: m_Curves.reset(); break;
			case Component::Instances: m_Instances.reset(); break;
		}
	}

	GeometrySet GeometrySet::Only(Component component) const {
		GeometrySet out;
		switch (component) {
			case Component::Mesh: out.m_Mesh = m_Mesh; break;
			case Component::Points: out.m_Points = m_Points; break;
			case Component::Curves: out.m_Curves = m_Curves; break;
			case Component::Instances: out.m_Instances = m_Instances; break;
		}
		return out;
	}

	size_t GeometrySet::DomainSize(Component component, Domain domain) const {
		switch (component) {
			case Component::Mesh: return m_Mesh ? m_Mesh->DomainSize(domain) : 0;
			case Component::Points: return m_Points && domain == Domain::Point ? m_Points->Count() : 0;
			case Component::Curves:
				if (!m_Curves) return 0;
				return domain == Domain::Point ? m_Curves->PointCount() : domain == Domain::Curve ? m_Curves->CurveCount() : 0;
			case Component::Instances: return m_Instances && domain == Domain::Instance ? m_Instances->Count() : 0;
		}
		return 0;
	}

	void Join(GeometrySet& a, const GeometrySet& b) {
		if (b.HasEmitters()) {
			std::vector<ParticleEmitter>& emitters = a.EmittersForWrite();
			emitters.insert(emitters.end(), b.Emitters()->begin(), b.Emitters()->end());
		}
		if (b.HasMesh()) {
			if (!a.HasMesh()) a.SetMesh(*b.Mesh());
			else a.MeshForWrite().Append(*b.Mesh());
		}
		if (b.HasPoints()) {
			PointCloud& p = a.PointsForWrite();
			const size_t n = p.Count();
			p.Positions.insert(p.Positions.end(), b.Points()->Positions.begin(), b.Points()->Positions.end());
			p.Attributes.Append(b.Points()->Attributes, n, b.Points()->Count());
		}
		if (b.HasCurves()) {
			Curves& c = a.CurvesForWrite();
			const Curves& o = *b.CurvesData();
			const size_t points = c.PointCount(), curves = c.CurveCount();
			c.Positions.insert(c.Positions.end(), o.Positions.begin(), o.Positions.end());
			for (size_t i = 1; i < o.CurveOffsets.size(); i++) c.CurveOffsets.push_back(o.CurveOffsets[i] + static_cast<int>(points));
			c.PointAttributes.Append(o.PointAttributes, points, o.PointCount());
			c.CurveAttributes.Append(o.CurveAttributes, curves, o.CurveCount());
		}
		if (b.HasInstances()) {
			Instances& i = a.InstancesForWrite();
			const Instances& o = *b.InstancesData();
			const size_t n = i.Count();
			for (size_t k = 0; k < o.Count(); k++) {
				i.Transforms.push_back(o.Transforms[k]);
				i.References.push_back(i.AddSource(o.Sources[static_cast<size_t>(o.References[k])]));
			}
			i.Attributes.Append(o.Attributes, n, o.Count());
		}
	}

	void Transform(GeometrySet& g, const glm::mat4& m) {
		auto apply = [&](std::vector<glm::vec3>& positions) { for (glm::vec3& p : positions) p = glm::vec3(m * glm::vec4(p, 1.0f)); };
		if (g.HasMesh()) apply(g.MeshForWrite().Positions);
		if (g.HasPoints()) apply(g.PointsForWrite().Positions);
		if (g.HasCurves()) apply(g.CurvesForWrite().Positions);
		if (g.HasInstances()) for (glm::mat4& t : g.InstancesForWrite().Transforms) t = m * t;
		if (g.HasEmitters()) for (ParticleEmitter& e : g.EmittersForWrite()) e.Transform(m);
	}

	std::vector<ParticleEmitter> RealizeEmitters(const GeometrySet& geometry) {
		std::vector<ParticleEmitter> out;
		if (geometry.HasEmitters()) out = *geometry.Emitters();
		if (!geometry.HasInstances()) return out;
		const Instances& instances = *geometry.InstancesData();
		for (size_t s = 0; s < instances.Sources.size(); s++) {
			std::vector<ParticleEmitter> inside = RealizeEmitters(*instances.Sources[s]);
			if (inside.empty()) continue;
			std::vector<glm::mat4> places;
			for (size_t k = 0; k < instances.Count(); k++)
				if (instances.References[k] == static_cast<int>(s)) places.push_back(instances.Transforms[k]);
			if (places.empty()) continue;
			for (ParticleEmitter& e : inside) {
				e.Repeat(places);
				out.push_back(std::move(e));
			}
		}
		return out;
	}

	GeometrySet Realize(const GeometrySet& geometry) {
		if (!geometry.HasInstances()) return geometry;
		GeometrySet out = geometry;
		out.Remove(Component::Instances);
		std::vector<ParticleEmitter> emitters = RealizeEmitters(geometry);
		const Instances& inst = *geometry.InstancesData();
		// Instance attributes become attributes of what each instance brings (Blender does the same)
		for (size_t k = 0; k < inst.Count(); k++) {
			GeometrySet part = Realize(*inst.Sources[static_cast<size_t>(inst.References[k])]);
			part.RemoveEmitters();
			Transform(part, inst.Transforms[k]);
			for (const auto& [name, array] : inst.Attributes.All()) {
				const Scalar value = ValueAt(array, k);
				if (part.HasMesh()) part.MeshForWrite().PointAttributes.Set(name, FilledArray(value, part.Mesh()->PointCount()));
				if (part.HasPoints()) part.PointsForWrite().Attributes.Set(name, FilledArray(value, part.Points()->Count()));
				if (part.HasCurves()) part.CurvesForWrite().PointAttributes.Set(name, FilledArray(value, part.CurvesData()->PointCount()));
			}
			Join(out, part);
		}
		out.RemoveEmitters();
		if (!emitters.empty()) out.EmittersForWrite() = std::move(emitters);
		return out;
	}

	void ForEachGeometry(GeometrySet& geometry, const std::function<void(GeometrySet&)>& modify) {
		modify(geometry);
		if (!geometry.HasInstances()) return;
		for (auto& source : geometry.InstancesForWrite().Sources) {
			GeometrySet copy = *source;
			ForEachGeometry(copy, modify);
			source = std::make_shared<const GeometrySet>(std::move(copy));
		}
	}

}
