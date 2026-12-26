#include "stpch.h"
#include "FracturePattern.h"
#include "Physics/BodyOwner.h"

#include "Core/JobSystem/JobSystem.h"
#include "Physics/BulletPhysics.h"
#include "Resources/Animation/Animation.h"
#include "Resources/Mesh/Model.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace Lunex {

	// What the worker writes: it does not touch the pattern, which may be gone by then
	struct FracturePattern::Making {
		std::vector<Geo::FracturePart> Input;
		std::vector<uint32_t> PartOf;          // the submesh of the source each part comes from
		glm::vec3 Scale{ 1.0f };
		Geo::FractureSettings Settings;
		Ref<JobCounter> Pending;

		Geo::FractureResult Fracture;
		float Volume = 0.0f;
		double Milliseconds = 0.0;
		std::vector<std::shared_ptr<btConvexHullShape>> Shapes;
		std::vector<glm::vec3> Cracks;
		struct Submesh { std::vector<Vertex> Vertices; std::vector<uint32_t> Indices; std::vector<glm::ivec4> Bones; };
		std::vector<Submesh> Meshes;

		void Run();
	};

	namespace {
		constexpr size_t kHullPoints = 16;

		// The corners that matter for a collision shape: the farthest one in each of some directions
		std::vector<glm::vec3> Simplify(const std::vector<glm::vec3>& points, const glm::vec3& center) {
			if (points.size() <= kHullPoints) return points;
			std::vector<uint8_t> chosen(points.size(), 0);
			std::vector<glm::vec3> out;
			for (size_t i = 0; i < kHullPoints; i++) {
				// Even directions around a sphere
				const float y = 1.0f - 2.0f * (i + 0.5f) / kHullPoints, r = std::sqrt(1.0f - y * y), a = 2.39996323f * i;
				const glm::vec3 direction(std::cos(a) * r, y, std::sin(a) * r);
				size_t best = 0;
				float away = -std::numeric_limits<float>::max();
				for (size_t p = 0; p < points.size(); p++)
					if (const float d = glm::dot(points[p] - center, direction); d > away) { away = d; best = p; }
				if (!chosen[best]) { chosen[best] = 1; out.push_back(points[best]); }
			}
			return out;
		}

		std::shared_ptr<btConvexHullShape> MakeShape(const Geo::FracturePiece& piece) {
			const glm::vec3 size = piece.Max - piece.Min;
			const float margin = glm::clamp(std::min(size.x, std::min(size.y, size.z)) * 0.05f, 0.001f, 0.01f);
			auto shape = std::make_shared<btConvexHullShape>();
			float reach = 0.0f;
			for (const glm::vec3& p : Simplify(piece.Points, piece.Center)) {
				// (a hair smaller: pieces that touch would push each other apart as soon as they are loose)
				const glm::vec3 d = p - piece.Center;
				const float length = glm::length(d);
				const glm::vec3 q = length > 1e-6f ? d * std::max(0.5f, 1.0f - margin * 1.8f / length) : d;
				shape->addPoint(btVector3(q.x, q.y, q.z), false);
				reach = std::max(reach, glm::length(q));
			}
			BodyOwner::SetPieceReach(*shape, reach + margin + 0.02f);   // (Bullet looks for contacts 2 cm away)
			shape->setMargin(margin);
			shape->recalcLocalAabb();
			return shape;
		}

		// Where the cut faces of a piece reach the surface: their edges that no other one of them has
		void AddCracks(const Geo::FracturePart& cuts, std::vector<glm::vec3>& lines) {
			using Point = std::tuple<int64_t, int64_t, int64_t>;
			struct Edge { glm::vec3 A{ 0.0f }, B{ 0.0f }; int Count = 0; };
			std::map<std::pair<Point, Point>, Edge> edges;
			const auto key = [](const glm::vec3& p) { return Point{ std::llround(p.x * 2000.0f), std::llround(p.y * 2000.0f), std::llround(p.z * 2000.0f) }; };
			for (size_t t = 0; t + 2 < cuts.Indices.size(); t += 3)
				for (int k = 0; k < 3; k++) {
					const glm::vec3 &a = cuts.Vertices[cuts.Indices[t + k]].Position, &b = cuts.Vertices[cuts.Indices[t + (k + 1) % 3]].Position;
					const Point pa = key(a), pb = key(b);
					if (pa == pb) continue;
					Edge& edge = edges[pa < pb ? std::pair(pa, pb) : std::pair(pb, pa)];
					edge.A = a;
					edge.B = b;
					edge.Count++;
				}
			for (const auto& [points, edge] : edges) if (edge.Count == 1) { lines.push_back(edge.A); lines.push_back(edge.B); }
		}

		void SkinWholePieces(Mesh& mesh, const std::vector<glm::ivec4>& bones) {
			mesh.SetBoneData(bones, std::vector<glm::vec4>(bones.size(), glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)));
		}
	}

	void FracturePattern::Making::Run() {
		const auto start = std::chrono::steady_clock::now();
		for (auto& part : Input)
			for (Vertex& v : part.Vertices) {
				v.Position *= Scale;
				const glm::vec3 n = v.Normal / Scale, t = v.Tangent * Scale, b = v.Bitangent * Scale;
				if (glm::dot(n, n) > 0.0f) v.Normal = glm::normalize(n);
				if (glm::dot(t, t) > 0.0f) v.Tangent = glm::normalize(t);
				if (glm::dot(b, b) > 0.0f) v.Bitangent = glm::normalize(b);
			}
		Fracture = Geo::Fracture(Input, Settings, kMostPieces);
		Input.clear();

		const size_t parts = Fracture.Pieces.empty() ? 0 : Fracture.Pieces[0].Parts.size();
		Meshes.resize(parts);
		for (size_t i = 0; i < Fracture.Pieces.size(); i++) {
			Geo::FracturePiece& piece = Fracture.Pieces[i];
			Volume += piece.Volume;
			Shapes.push_back(MakeShape(piece));
			AddCracks(piece.Parts.back(), Cracks);
			for (size_t p = 0; p < parts; p++) {
				Submesh& mesh = Meshes[p];
				const uint32_t first = static_cast<uint32_t>(mesh.Vertices.size());
				for (Vertex v : piece.Parts[p].Vertices) {
					// Back in the space of the source: its matrix has the scale, so materials that look at the position of
					// the object see the same as before. Directions go through that matrix as they are
					v.Position /= Scale;
					v.Normal /= Scale;
					v.Tangent /= Scale;
					v.Bitangent /= Scale;
					mesh.Vertices.push_back(v);
				}
				for (uint32_t index : piece.Parts[p].Indices) mesh.Indices.push_back(first + index);
				mesh.Bones.resize(mesh.Vertices.size(), glm::ivec4(static_cast<int>(i), 0, 0, 0));
			}
			piece.Parts.clear();
			piece.Parts.shrink_to_fit();
		}
		Milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	bool FracturePattern::Key::operator==(const Key& o) const {
		return Source == o.Source && Scale == o.Scale && Settings.Pieces == o.Settings.Pieces && Settings.Seed == o.Settings.Seed
			&& Settings.Shape == o.Settings.Shape && Settings.InsideScale == o.Settings.InsideScale;
	}

	FracturePattern::FracturePattern(Key key) : m_Key(std::move(key)), m_Making(std::make_shared<Making>()) {
		m_Making->Scale = glm::max(glm::abs(m_Key.Scale), glm::vec3(1e-4f));
		m_Making->Settings = m_Key.Settings;
		if (m_Key.Source) {
			const auto& meshes = m_Key.Source->GetMeshes();
			for (const auto& mesh : meshes) m_Making->Input.push_back({ mesh->GetVertices(), mesh->GetIndices() });
		}
		if (!JobSystem::IsInitialized()) { m_Making->Run(); return; }
		m_Making->Pending = JobSystem::Get().CreateCounter(1);
		JobSystem::Get().ScheduleIO([making = m_Making] { making->Run(); }, m_Making->Pending);
	}

	FracturePattern::~FracturePattern() = default;

	bool FracturePattern::Ready() const { return !m_Making->Pending || JobSystem::Get().Poll(m_Making->Pending); }
	void FracturePattern::Wait() const { if (!Ready()) JobSystem::Get().Wait(m_Making->Pending); }

	const Geo::FractureResult& FracturePattern::Fracture() const { return m_Making->Fracture; }
	float FracturePattern::Volume() const { return m_Making->Volume; }
	double FracturePattern::Milliseconds() const { return m_Making->Milliseconds; }
	const std::vector<std::shared_ptr<btConvexHullShape>>& FracturePattern::Shapes() const { return m_Making->Shapes; }
	const std::vector<glm::vec3>& FracturePattern::Cracks() const { return m_Making->Cracks; }

	const Ref<Model>& FracturePattern::PiecesModel() {
		if (m_Model) return m_Model;
		std::vector<Ref<Mesh>> meshes;
		std::vector<uint32_t> slots;
		for (size_t p = 0; p < m_Making->Meshes.size(); p++) {
			auto& data = m_Making->Meshes[p];
			if (data.Indices.empty()) continue;
			auto mesh = CreateRef<Mesh>(data.Vertices, data.Indices);
			SkinWholePieces(*mesh, data.Bones);
			meshes.push_back(std::move(mesh));
			slots.push_back(static_cast<uint32_t>(p));   // the submesh of the source, or the one after the last: cut faces
		}
		m_Making->Meshes.clear();
		m_Model = Model::CreateFromMeshes(std::move(meshes), std::move(slots));
		// (renderers skin the models that have a skeleton)
		auto skeleton = CreateRef<Skeleton>();
		for (size_t i = 0; i < m_Making->Fracture.Pieces.size(); i++) skeleton->AddBone("Piece " + std::to_string(i), glm::mat4(1.0f));
		m_Model->SetSkeleton(skeleton);
		return m_Model;
	}

}
