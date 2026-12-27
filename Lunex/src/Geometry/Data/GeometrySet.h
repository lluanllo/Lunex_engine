#pragma once

/**
 * @file GeometrySet.h
 * @brief What flows through a Geometry socket: a mesh, a point cloud, curves and instances, each
 * optional (Blender's GeometrySet). Components are shared until written (copy on write), so
 * passing geometry between nodes costs nothing.
 *
 *   PointCloud  points with attributes ("radius" Float)
 *   Curves      poly curves: points (attributes "radius", "tilt") and curves ("cyclic", "upright" Bool)
 *   Instances   transforms + the geometry each one shows (trees, buildings...): drawn by realizing
 *   Emitters    particle emitters (ParticleEmitter.h): run by the entity, not drawn as geometry
 */

#include "GeoMesh.h"
#include "ParticleEmitter.h"

#include <functional>
#include <memory>

namespace Lunex::Geo {

	struct PointCloud {
		std::vector<glm::vec3> Positions;
		AttributeSet Attributes;
		size_t Count() const { return Positions.size(); }
	};

	struct Curves {
		std::vector<glm::vec3> Positions;
		std::vector<int> CurveOffsets{ 0 };   // curve c uses points [CurveOffsets[c], CurveOffsets[c + 1])
		AttributeSet PointAttributes, CurveAttributes;

		size_t PointCount() const { return Positions.size(); }
		size_t CurveCount() const { return CurveOffsets.size() - 1; }
		int CurveStart(size_t c) const { return CurveOffsets[c]; }
		int CurveSize(size_t c) const { return CurveOffsets[c + 1] - CurveOffsets[c]; }
		bool Cyclic(size_t c) const;
		void AddCurve(const std::vector<glm::vec3>& points, bool cyclic);
		// Point tangents (direction along the curve) and normals (minimum twist frame, or level where the curve is "upright")
		std::vector<glm::vec3> Tangents() const;
		std::vector<glm::vec3> Normals() const;
		std::vector<float> Lengths() const;
		Array Adapt(const Array& values, Domain from, Domain to) const;
	};

	class GeometrySet;

	struct Instances {
		std::vector<glm::mat4> Transforms;
		std::vector<int> References;                               // index into Sources per instance
		std::vector<std::shared_ptr<const GeometrySet>> Sources;
		AttributeSet Attributes;
		size_t Count() const { return Transforms.size(); }
		int AddSource(std::shared_ptr<const GeometrySet> source);
	};

	enum class Component : uint8_t { Mesh, Points, Curves, Instances };

	class GeometrySet {
	public:
		bool HasMesh() const { return m_Mesh && (m_Mesh->PointCount() > 0); }
		bool HasPoints() const { return m_Points && m_Points->Count() > 0; }
		bool HasCurves() const { return m_Curves && m_Curves->CurveCount() > 0; }
		bool HasInstances() const { return m_Instances && m_Instances->Count() > 0; }
		bool Empty() const { return !HasMesh() && !HasPoints() && !HasCurves() && !HasInstances() && !HasEmitters(); }
		bool HasEmitters() const { return m_Emitters && !m_Emitters->empty(); }

		const GeoMesh* Mesh() const { return m_Mesh.get(); }
		const PointCloud* Points() const { return m_Points.get(); }
		const Geo::Curves* CurvesData() const { return m_Curves.get(); }
		const Geo::Instances* InstancesData() const { return m_Instances.get(); }
		// The emitters of the set itself (null = none); those inside instances come out when realized
		const std::vector<ParticleEmitter>* Emitters() const { return m_Emitters.get(); }

		// Writable component (copied first when shared); created empty when missing
		GeoMesh& MeshForWrite();
		PointCloud& PointsForWrite();
		Geo::Curves& CurvesForWrite();
		Geo::Instances& InstancesForWrite();
		std::vector<ParticleEmitter>& EmittersForWrite();

		void SetMesh(GeoMesh mesh) { m_Mesh = std::make_shared<GeoMesh>(std::move(mesh)); }
		void SetPoints(PointCloud points) { m_Points = std::make_shared<PointCloud>(std::move(points)); }
		void SetCurves(Geo::Curves curves) { m_Curves = std::make_shared<Geo::Curves>(std::move(curves)); }
		void SetInstances(Geo::Instances instances) { m_Instances = std::make_shared<Geo::Instances>(std::move(instances)); }
		void Remove(Component component);
		void RemoveEmitters() { m_Emitters.reset(); }
		// Only the given component kept
		GeometrySet Only(Component component) const;

		// Number of elements of a domain of a component (0 when missing)
		size_t DomainSize(Component component, Domain domain) const;

	private:
		std::shared_ptr<GeoMesh> m_Mesh;
		std::shared_ptr<PointCloud> m_Points;
		std::shared_ptr<Geo::Curves> m_Curves;
		std::shared_ptr<Geo::Instances> m_Instances;
		std::shared_ptr<std::vector<ParticleEmitter>> m_Emitters;
	};

	// Joins `b` into `a`, component by component (Join Geometry)
	void Join(GeometrySet& a, const GeometrySet& b);
	// Every instance replaced by its geometry, transformed (nested instances too)
	GeometrySet Realize(const GeometrySet& geometry);
	// Its emitters and those of its instances, each one once: born in every place its geometry is shown
	std::vector<ParticleEmitter> RealizeEmitters(const GeometrySet& geometry);
	// Runs `modify` on the geometry and on the geometry inside its instances (each source copied
	// once), like Blender's nodes do: a curve node also changes the curves its instances show
	void ForEachGeometry(GeometrySet& geometry, const std::function<void(GeometrySet&)>& modify);
	// The whole set moved by `transform` (normals are derived, so only positions change)
	void Transform(GeometrySet& geometry, const glm::mat4& transform);

}
