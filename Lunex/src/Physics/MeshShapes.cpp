#include "stpch.h"
#include "MeshShapes.h"

#include "Physics/Components/ColliderComponent.h"
#include "Resources/Mesh/Model.h"

#include <map>
#include <tuple>

namespace Lunex::MeshShapes {

	namespace {
		using Known = std::tuple<const Model*, float, float, float, bool>;
		// The model is kept with its shape: its address cannot be another model's while the shape is known
		struct Entry { std::shared_ptr<btCollisionShape> Shape; Ref<Model> Source; };
		std::map<Known, std::weak_ptr<Entry>> s_Known;

		std::shared_ptr<btCollisionShape> Find(const Key& key) {
			const auto known = s_Known.find({ key.Source.get(), key.Scale.x, key.Scale.y, key.Scale.z, key.Convex });
			if (known == s_Known.end()) return nullptr;
			const auto entry = known->second.lock();
			return entry ? std::shared_ptr<btCollisionShape>(entry, entry->Shape.get()) : nullptr;
		}
	}

	std::shared_ptr<btCollisionShape> Get(const Key& key) {
		if (!key.Source) return nullptr;
		if (auto known = Find(key)) return known;
		return Add(key, Make(key));
	}

	std::shared_ptr<btCollisionShape> Make(const Key& key) {
		std::vector<glm::vec3> vertices;
		std::vector<uint32_t> indices;
		for (const auto& submesh : key.Source->GetMeshes()) {
			const uint32_t offset = static_cast<uint32_t>(vertices.size());
			for (const auto& v : submesh->GetVertices()) vertices.push_back(v.Position * key.Scale);
			for (const uint32_t index : submesh->GetIndices()) indices.push_back(index + offset);
		}
		if (vertices.empty()) return nullptr;
		return key.Convex ? ColliderComponent::MakeConvexHull(vertices) : ColliderComponent::MakeTriangleMesh(vertices, indices);
	}

	std::shared_ptr<btCollisionShape> Add(const Key& key, std::shared_ptr<btCollisionShape> shape) {
		if (!shape) return nullptr;
		if (auto known = Find(key)) return known;
		std::erase_if(s_Known, [](const auto& known) { return known.second.expired(); });
		auto entry = std::make_shared<Entry>(Entry{ std::move(shape), key.Source });
		s_Known[{ key.Source.get(), key.Scale.x, key.Scale.y, key.Scale.z, key.Convex }] = entry;
		return { entry, entry->Shape.get() };
	}

}
