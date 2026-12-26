#include "stpch.h"
#include "JointSetup.h"

#include "Resources/Mesh/Model.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Lunex::JointSetup {

	namespace {
		using Type = JointComponent::JointType;

		glm::vec3 Direction(const glm::mat4& world, const glm::vec3& local) {
			glm::vec3 d(0.0f);
			for (int i = 0; i < 3; i++) d += glm::normalize(glm::vec3(world[i])) * local[i];
			return glm::length(d) > 1e-5f ? glm::normalize(d) : glm::vec3(0.0f, 1.0f, 0.0f);
		}

		glm::vec3 Unit(int axis) { glm::vec3 v(0.0f); v[axis] = 1.0f; return v; }
	}

	LocalBox BoxOf(Entity entity) {
		LocalBox box;
		if (!entity || !entity.HasComponent<MeshComponent>()) return box;
		const Ref<Model> model = entity.GetComponent<MeshComponent>().MeshModel;
		if (!model) return box;
		glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
		for (const auto& mesh : model->GetMeshes())
			for (const Vertex& v : mesh->GetVertices()) { lo = glm::min(lo, v.Position); hi = glm::max(hi, v.Position); }
		if (lo.x <= hi.x) box = { lo, hi };
		return box;
	}

	const std::vector<Kind>& Kinds() {
		static const std::vector<Kind> kinds = {
			{ "Hinge", "Turns around an edge: doors, lids, wheels", Type::Hinge },
			{ "Slider", "Moves along a line: drawers, lifts, pistons", Type::Slider },
			{ "Ball Socket", "Hangs from a point and turns to every side", Type::BallSocket },
			{ "Rope", "Free up to a length: lamps, wrecking balls", Type::Rope },
			{ "Spring", "Pulls back to where it was", Type::Spring },
			{ "Fixed", "Stuck together, until something breaks it", Type::Fixed },
		};
		return kinds;
	}

	void EnsureBody(Entity entity, bool moves) {
		const LocalBox box = BoxOf(entity);
		if (!entity.HasComponent<Rigidbody3DComponent>()) {
			auto& body = entity.AddComponent<Rigidbody3DComponent>();
			body.Type = moves ? Rigidbody3DComponent::BodyType::Dynamic : Rigidbody3DComponent::BodyType::Static;
			if (moves) {
				// As if it was of wood
				const glm::mat4 world = entity.GetScene()->GetWorldTransform(entity);
				const glm::vec3 size = box.Size() * glm::vec3(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));
				body.Mass = std::clamp(std::round(size.x * size.y * size.z * 600.0f), 1.0f, 2000.0f);
			}
		}
		else if (moves) entity.GetComponent<Rigidbody3DComponent>().Type = Rigidbody3DComponent::BodyType::Dynamic;
		if (entity.HasComponent<BoxCollider3DComponent>() || entity.HasComponent<SphereCollider3DComponent>() || entity.HasComponent<CapsuleCollider3DComponent>()
			|| entity.HasComponent<CylinderCollider3DComponent>() || entity.HasComponent<ConeCollider3DComponent>() || entity.HasComponent<MeshCollider3DComponent>()) return;
		const bool mesh = entity.HasComponent<MeshComponent>();
		if (!mesh || entity.GetComponent<MeshComponent>().Type == ModelType::Cube) {
			auto& collider = entity.AddComponent<BoxCollider3DComponent>();
			if (mesh) { collider.HalfExtents = 0.5f * box.Size(); collider.Offset = box.Middle(); }
		}
		else entity.AddComponent<MeshCollider3DComponent>().Type = moves ? MeshCollider3DComponent::CollisionType::Convex : MeshCollider3DComponent::CollisionType::Concave;
	}

	void Join(Scene& scene, Entity entity, Entity to, Type type) {
		if (!entity || entity == to) return;
		EnsureBody(entity, true);
		if (to) EnsureBody(to, false);

		auto& joint = entity.AddOrReplaceComponent<JointComponent>();
		joint.Type = type;
		joint.ConnectedEntity = to ? static_cast<uint64_t>(to.GetUUID()) : 0;

		const LocalBox box = BoxOf(entity);
		const glm::mat4 world = scene.GetWorldTransform(entity);
		const glm::vec3 middle = box.Middle(), size = box.Size();
		glm::vec3 metres;
		int upright = 0, thin = 0, wide = -1;
		float up = -1.0f;
		for (int i = 0; i < 3; i++) {
			metres[i] = size[i] * glm::length(glm::vec3(world[i]));
			const float along = std::abs(glm::normalize(glm::vec3(world[i])).y);
			if (along > up) { up = along; upright = i; }
			if (metres[i] < metres[thin]) thin = i;
		}
		for (int i = 0; i < 3; i++) if (i != upright && (wide < 0 || metres[i] > metres[wide])) wide = i;
		const glm::vec3 other = to ? glm::vec3(scene.GetWorldTransform(to) * glm::vec4(BoxOf(to).Middle(), 1.0f)) : glm::vec3(0.0f);
		// The side of the box along `axis` that is nearest to the other one
		const auto side = [&](int axis, bool top) {
			glm::vec3 a = middle, b = middle;
			a[axis] = box.Min[axis]; b[axis] = box.Max[axis];
			const glm::vec3 wa(world * glm::vec4(a, 1.0f)), wb(world * glm::vec4(b, 1.0f));
			if (!to || std::abs(glm::distance(wa, other) - glm::distance(wb, other)) < 1e-3f) return top ? (wa.y > wb.y ? a : b) : a;
			return glm::distance(wa, other) < glm::distance(wb, other) ? a : b;
		};

		joint.Anchor = middle;
		switch (type) {
			case Type::Hinge:
				if (thin == upright) {
					// Lying: a lid. It turns about the side that is nearest
					const int across = 3 - upright - wide;
					int edge = across;
					if (to) {
						const auto reach = [&](int axis) { return glm::distance(glm::vec3(world * glm::vec4(side(axis, false), 1.0f)), other); };
						edge = reach(wide) < reach(across) ? wide : across;
					}
					joint.Anchor = side(edge, false);
					joint.Axis = Unit(3 - upright - edge);
				}
				else { joint.Anchor = side(wide, false); joint.Axis = Unit(upright); }
				joint.UseLimits = true;
				joint.LowerLimit = -100.0f;
				joint.UpperLimit = 100.0f;
				break;
			case Type::Slider:
				joint.Axis = Unit(wide);
				joint.UseLimits = true;
				joint.LowerLimit = 0.0f;
				joint.UpperLimit = std::max(std::round(metres[wide] * 10.0f) * 0.1f, 0.1f);
				break;
			case Type::BallSocket: case Type::Rope: case Type::Spring:
				joint.Anchor = side(upright, true);
				joint.Axis = Unit(upright);
				if (type == Type::Rope && !to) joint.RopeLength = 1.5f;   // (it hangs from there above)
				if (type == Type::Spring) { joint.Stiffness = entity.GetComponent<Rigidbody3DComponent>().Mass * 60.0f; joint.SpringDamping = entity.GetComponent<Rigidbody3DComponent>().Mass * 1.5f; }
				break;
			case Type::Fixed:
				if (to) {
					// In between, where they touch
					const glm::vec3 half = 0.5f * (glm::vec3(world * glm::vec4(middle, 1.0f)) + other);
					joint.Anchor = glm::clamp(glm::vec3(glm::inverse(world) * glm::vec4(half, 1.0f)), box.Min, box.Max);
				}
				break;
		}
	}

	void Chain(Scene& scene, std::vector<Entity> links, Entity first) {
		const auto at = [&](Entity e) { return glm::vec3(scene.GetWorldTransform(e) * glm::vec4(BoxOf(e).Middle(), 1.0f)); };
		links.erase(std::remove(links.begin(), links.end(), first), links.end());
		Entity last = first;
		while (!links.empty()) {
			const glm::vec3 from = at(last);
			const auto next = std::min_element(links.begin(), links.end(), [&](Entity a, Entity b) { return glm::distance(at(a), from) < glm::distance(at(b), from); });
			const Entity link = *next;
			links.erase(next);
			Join(scene, link, last, Type::BallSocket);
			// Between both of them, whichever way they are laid
			Entity tied = link;
			const glm::vec3 half = 0.5f * (at(link) + from);
			tied.GetComponent<JointComponent>().Anchor = glm::vec3(glm::inverse(scene.GetWorldTransform(link)) * glm::vec4(half, 1.0f));
			last = link;
		}
	}

	glm::vec3 AnchorOf(Scene& scene, Entity entity) {
		return glm::vec3(scene.GetWorldTransform(entity) * glm::vec4(entity.GetComponent<JointComponent>().Anchor, 1.0f));
	}

	glm::vec3 AxisOf(Scene& scene, Entity entity) { return Direction(scene.GetWorldTransform(entity), entity.GetComponent<JointComponent>().Axis); }

}
