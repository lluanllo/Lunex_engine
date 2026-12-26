#include "stpch.h"
#include "SoftShape.h"

#include "Core/JobSystem/JobSystem.h"
#include "Resources/Mesh/Model.h"

#include <chrono>
#include <limits>
#include <map>
#include <tuple>

namespace Lunex {

	namespace {
		constexpr size_t kHullTriangles = 1200;
	}

	// What the worker writes: it does not touch the shape, which may be gone by then
	struct SoftShape::Making {
		struct Part { std::vector<Vertex> Vertices; std::vector<uint32_t> Indices; std::vector<SoftBinding> Bindings; uint32_t Slot = 0; };
		std::vector<Part> Parts;
		glm::vec3 Scale{ 1.0f };
		int Detail = 7;
		Ref<JobCounter> Pending;

		std::shared_ptr<const SoftLattice> Lattice;
		std::vector<SoftBinding> Hull;
		std::vector<uint32_t> HullTriangles;
		double Milliseconds = 0.0;

		void Run();
	};

	void SoftShape::Making::Run() {
		const auto start = std::chrono::steady_clock::now();
		std::vector<glm::vec3> positions;
		std::vector<uint32_t> indices;
		for (const Part& part : Parts) {
			const uint32_t first = static_cast<uint32_t>(positions.size());
			for (const Vertex& v : part.Vertices) positions.push_back(v.Position * Scale);
			for (uint32_t i : part.Indices) indices.push_back(first + i);
		}
		auto lattice = std::make_shared<SoftLattice>(positions, indices, Detail);
		if (!lattice->Empty()) {
			for (Part& part : Parts) {
				part.Bindings.reserve(part.Vertices.size());
				for (const Vertex& v : part.Vertices) part.Bindings.push_back(lattice->Bind(v.Position * Scale));
			}
			// Vertices in the same place, or in the same corner when there are too many, are one
			for (float cell = 1e-4f; ; cell = std::max(cell * 1.5f, lattice->SkinSpacing * 0.5f)) {
				std::map<std::tuple<int, int, int>, uint32_t> welded;
				std::vector<glm::vec3> points;
				HullTriangles.clear();
				const auto pointOf = [&](const glm::vec3& p) {
					const glm::ivec3 c(glm::round(p / cell));
					const auto [it, added] = welded.try_emplace({ c.x, c.y, c.z }, static_cast<uint32_t>(points.size()));
					if (added) points.push_back(p);
					return it->second;
				};
				for (size_t t = 0; t + 2 < indices.size(); t += 3) {
					const uint32_t a = pointOf(positions[indices[t]]), b = pointOf(positions[indices[t + 1]]), c = pointOf(positions[indices[t + 2]]);
					if (a != b && b != c && a != c) HullTriangles.insert(HullTriangles.end(), { a, b, c });
				}
				if (HullTriangles.size() / 3 > kHullTriangles) continue;
				for (const glm::vec3& p : points) Hull.push_back(lattice->Bind(p));
				break;
			}
		}
		Lattice = std::move(lattice);
		Milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	SoftShape::SoftShape(Key key) : m_Key(std::move(key)), m_Making(std::make_shared<Making>()) {
		m_Making->Scale = m_Key.Scale;
		m_Making->Detail = m_Key.Detail;
		if (m_Key.Source) {
			const auto& meshes = m_Key.Source->GetMeshes();
			const auto& slots = m_Key.Source->GetSubmeshMaterialIndices();
			for (size_t i = 0; i < meshes.size(); i++) m_Making->Parts.push_back({ meshes[i]->GetVertices(), meshes[i]->GetIndices(), {}, i < slots.size() ? slots[i] : 0u });
		}
		if (!JobSystem::IsInitialized()) { m_Making->Run(); return; }
		m_Making->Pending = JobSystem::Get().CreateCounter(1);
		JobSystem::Get().ScheduleIO([making = m_Making] { making->Run(); }, m_Making->Pending);
	}

	bool SoftShape::Ready() const { return !m_Making->Pending || JobSystem::Get().Poll(m_Making->Pending); }
	std::shared_ptr<const SoftLattice> SoftShape::Lattice() const { return m_Making->Lattice; }
	double SoftShape::Milliseconds() const { return m_Making->Milliseconds; }
	const std::vector<SoftBinding>& SoftShape::Hull() const { return m_Making->Hull; }
	const std::vector<uint32_t>& SoftShape::HullTriangles() const { return m_Making->HullTriangles; }
	size_t SoftShape::VertexCount() const { size_t n = 0; for (const auto& part : m_Making->Parts) n += part.Vertices.size(); return n; }

	Ref<Model> SoftShape::MakeModel() const {
		std::vector<Ref<Mesh>> meshes;
		std::vector<uint32_t> slots;
		for (const auto& part : m_Making->Parts) {
			auto mesh = CreateRef<Mesh>(part.Vertices, part.Indices);
			mesh->SetDynamic();
			meshes.push_back(std::move(mesh));
			slots.push_back(part.Slot);
		}
		if (m_Key.Source->GetSubmeshMaterialIndices().empty()) return Model::CreateFromMeshes(std::move(meshes));
		return Model::CreateFromMeshes(std::move(meshes), std::move(slots));
	}

	void SoftShape::Deform(const std::vector<glm::vec3>& positions, const glm::mat4& world, std::vector<std::vector<Vertex>>& out) const {
		const SoftLattice& lattice = *m_Making->Lattice;
		const glm::mat4 back = glm::inverse(world);
		const glm::mat3 toLocal(back), normalToLocal = glm::transpose(glm::mat3(world));
		const glm::vec3 scale = m_Making->Scale, perMetre = 1.0f / lattice.CellSize;
		out.resize(m_Making->Parts.size());
		for (size_t p = 0; p < out.size(); p++) {
			const auto& part = m_Making->Parts[p];
			out[p] = part.Vertices;
			for (size_t i = 0; i < out[p].size(); i++) {
				Vertex& v = out[p][i];
				const SoftBinding& at = part.Bindings[i];
				const auto& cell = lattice.Cells[at.Cell];
				const glm::vec3 t = at.At, s = 1.0f - t;
				glm::vec3 c[8];
				for (int k = 0; k < 8; k++) c[k] = positions[cell[k]];
				// The point, and how its surroundings are stretched and turned: the slopes of the same blend
				const glm::vec3 x00 = c[0] * s.x + c[1] * t.x, x10 = c[2] * s.x + c[3] * t.x, x01 = c[4] * s.x + c[5] * t.x, x11 = c[6] * s.x + c[7] * t.x;
				const glm::vec3 y0 = x00 * s.y + x10 * t.y, y1 = x01 * s.y + x11 * t.y;
				const glm::vec3 dx = ((c[1] - c[0]) * s.y + (c[3] - c[2]) * t.y) * s.z + ((c[5] - c[4]) * s.y + (c[7] - c[6]) * t.y) * t.z;
				const glm::vec3 dy = (x10 - x00) * s.z + (x11 - x01) * t.z;
				const glm::mat3 f(dx * perMetre.x, dy * perMetre.y, (y1 - y0) * perMetre.z);
				v.Position = glm::vec3(back * glm::vec4(y0 * s.z + y1 * t.z, 1.0f));
				const glm::vec3 n = v.Normal / scale;
				const glm::vec3 normal = normalToLocal * (glm::cross(f[1], f[2]) * n.x + glm::cross(f[2], f[0]) * n.y + glm::cross(f[0], f[1]) * n.z);
				const glm::vec3 tangent = toLocal * (f * (v.Tangent * scale)), bitangent = toLocal * (f * (v.Bitangent * scale));
				if (const float l = glm::dot(normal, normal); l > 1e-20f) v.Normal = normal / std::sqrt(l);
				if (const float l = glm::dot(tangent, tangent); l > 1e-20f) v.Tangent = tangent / std::sqrt(l);
				if (const float l = glm::dot(bitangent, bitangent); l > 1e-20f) v.Bitangent = bitangent / std::sqrt(l);
			}
		}
	}

}
