#include "stpch.h"
#include "DebugGizmos.h"

#include "Editor/Entities/JointSetup.h"
#include "Scene/Systems/ForceFieldSystem.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Systems/BoneAttachmentSystem.h"
#include "Scene/Components.h"
#include "Scene/Systems/DestructionSystem.h"
#include "Renderer/Renderer2D.h"
#include "Physics/Debug/ColliderWireframe.h"
#include "Scene/Systems/NavigationSystem.h"
#include "Scene/Systems/SoftBodySystem.h"
#include "Scene/Systems/WaterSystem.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/component_wise.hpp>

namespace Lunex::DebugGizmos {

	namespace {
		glm::mat4 TRS(const glm::vec3& translation, const glm::vec3& rotation, const glm::vec3& scale) {
			return glm::translate(glm::mat4(1.0f), translation) * glm::toMat4(glm::quat(rotation)) * glm::scale(glm::mat4(1.0f), scale);
		}
		// Where the body is created (PhysicsSystem3D::CreateBodyFor)
		glm::vec3 Center(const TransformComponent& tc, const glm::vec3& offset) { return tc.Translation + glm::quat(tc.Rotation) * (tc.Scale * offset); }
	}

	void DrawColliders2D(Scene& scene, const glm::vec4& color) {
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, BoxCollider2DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& box = e.GetComponent<BoxCollider2DComponent>();
			const glm::mat4 transform = glm::translate(glm::mat4(1.0f), tc.Translation + glm::vec3(box.Offset, 0.001f))
				* glm::rotate(glm::mat4(1.0f), tc.Rotation.z, glm::vec3(0.0f, 0.0f, 1.0f))
				* glm::scale(glm::mat4(1.0f), tc.Scale * glm::vec3(box.Size * 2.0f, 1.0f));
			Renderer2D::DrawRect(transform, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CircleCollider2DComponent>()) {
			Entity e{ id, &scene };
			const auto& tc = e.GetComponent<TransformComponent>();
			const auto& circle = e.GetComponent<CircleCollider2DComponent>();
			const glm::mat4 transform = glm::translate(glm::mat4(1.0f), tc.Translation + glm::vec3(circle.Offset, 0.001f))
				* glm::scale(glm::mat4(1.0f), tc.Scale * glm::vec3(circle.Radius * 2.0f));
			Renderer2D::DrawCircle(transform, color, 0.01f);
		}
	}

	void DrawColliders3D(Scene& scene, const glm::vec4& color) {
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, BoxCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& box = e.GetComponent<BoxCollider3DComponent>();
			Renderer2D::DrawWireBox(TRS(Center(tc, box.Offset), tc.Rotation, tc.Scale * (box.HalfExtents * 2.0f)), color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, SphereCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& sphere = e.GetComponent<SphereCollider3DComponent>();
			const glm::mat4 transform = glm::translate(glm::mat4(1.0f), Center(tc, sphere.Offset))
				* glm::scale(glm::mat4(1.0f), tc.Scale * glm::vec3(sphere.Radius * 2.0f));
			Renderer2D::DrawWireSphere(transform, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CapsuleCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& capsule = e.GetComponent<CapsuleCollider3DComponent>();
			Renderer2D::DrawWireCapsule(TRS(Center(tc, capsule.Offset), tc.Rotation, tc.Scale), capsule.Radius, capsule.Height, color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CylinderCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& cylinder = e.GetComponent<CylinderCollider3DComponent>();
			Renderer2D::DrawWireCylinder(TRS(Center(tc, cylinder.Offset), tc.Rotation, tc.Scale * (cylinder.HalfExtents * 2.0f)), color);
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, ConeCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& cone = e.GetComponent<ConeCollider3DComponent>();
			const float radius = cone.Radius * std::max(tc.Scale.x, tc.Scale.z);
			Renderer2D::DrawWireCone(TRS(Center(tc, cone.Offset), tc.Rotation, glm::vec3(1.0f)), radius, cone.Height * tc.Scale.y, color);
		}
		// Mesh colliders: hull (convex) or triangle edges (concave) of the actual collision shape
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, MeshCollider3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& mesh = e.GetComponent<MeshCollider3DComponent>();
			const bool convex = mesh.Type == MeshCollider3DComponent::CollisionType::Convex;

			const std::vector<glm::vec3>* edges = nullptr;
			if (mesh.UseEntityMesh && e.HasComponent<MeshComponent>())
				edges = &ColliderWireframe::GetModelEdges(e.GetComponent<MeshComponent>().MeshModel, convex);
			else if (!mesh.Vertices.empty())
				edges = &ColliderWireframe::GetCustomEdges(mesh.Vertices, mesh.Indices, convex);
			if (!edges || edges->empty()) continue;

			// Same transform the physics body uses
			const glm::mat4 transform = TRS(tc.Translation, tc.Rotation, tc.Scale);
			for (size_t i = 0; i + 1 < edges->size(); i += 2) {
				const glm::vec3 a = glm::vec3(transform * glm::vec4((*edges)[i], 1.0f));
				glm::vec3 b = glm::vec3(transform * glm::vec4((*edges)[i + 1], 1.0f));
				Renderer2D::DrawLine(a, b, color);
			}
		}
		for (auto id : scene.GetAllEntitiesWith<TransformComponent, CharacterController3DComponent>()) {
			Entity e{ id, &scene };
			const TransformComponent tc = scene.GetWorldPose(e);
			const auto& controller = e.GetComponent<CharacterController3DComponent>();
			Renderer2D::DrawWireCapsule(TRS(tc.Translation, tc.Rotation, tc.Scale), controller.Radius, controller.Height, color);
		}
	}

	void DrawGas(Scene& scene, Entity active) {
		const auto related = [&](Entity e) {   // it, its parent or one of its children
			return active && (e == active || scene.GetParent(e) == active || scene.GetParent(active) == e);
		};
		for (auto id : scene.GetAllEntitiesWith<GasDomainComponent>()) {
			Entity e{ id, &scene };
			if (!scene.IsHidden(id)) Renderer2D::DrawWireBox(scene.GetWorldTransform(e), { 1.0f, 0.62f, 0.25f, related(e) ? 0.9f : 0.18f });
		}
		for (auto id : scene.GetAllEntitiesWith<GasSourceComponent>()) {
			Entity e{ id, &scene };
			if (scene.IsHidden(id) || !related(e)) continue;
			const auto& s = e.GetComponent<GasSourceComponent>();
			if (s.Shape == GasSourceComponent::SourceShape::Particles) continue;   // (the emitter's own gizmo shows where)
			const glm::mat4 world = scene.GetWorldTransform(e);
			const glm::vec4 color = s.IsFeeding() ? glm::vec4(1.0f, 0.35f, 0.1f, 1.0f) : glm::vec4(0.75f, 0.5f, 0.4f, 0.7f);
			if (s.Shape == GasSourceComponent::SourceShape::Sphere) Renderer2D::DrawWireSphere(world, color);
			else if (s.Shape == GasSourceComponent::SourceShape::Box) Renderer2D::DrawWireBox(world, color);
			else Renderer2D::DrawWireCylinder(world, color);
			// Where it blows
			if (glm::length(s.Velocity) > 0.05f) {
				const glm::vec3 from(world[3]);
				glm::vec3 to = from + glm::mat3(glm::normalize(world[0]), glm::normalize(world[1]), glm::normalize(world[2])) * s.Velocity * 0.25f;
				Renderer2D::DrawLine(from, to, color);
			}
		}
	}

	void DrawJoints(Scene& scene, Entity active) {
		for (auto id : scene.GetAllEntitiesWith<JointComponent>()) {
			Entity e{ id, &scene };
			if (scene.IsHidden(id)) continue;
			const auto& joint = e.GetComponent<JointComponent>();
			if (joint.Broken) continue;
			glm::vec3 anchor = JointSetup::AnchorOf(scene, e);
			const glm::vec4 color(1.0f, 0.69f, 0.28f, 0.75f);
			for (int i = 0; i < 3; i++) {
				glm::vec3 a = anchor, b = anchor;
				a[i] -= 0.06f; b[i] += 0.06f;
				Renderer2D::DrawLine(a, b, color);
			}
			const bool rope = joint.Type == JointComponent::JointType::Rope;
			if (Entity other = joint.ConnectedEntity ? scene.GetEntityByUUID(joint.ConnectedEntity) : Entity{}) {
				glm::vec3 to = rope ? glm::vec3(scene.GetWorldTransform(other)[3]) : glm::vec3(scene.GetWorldTransform(other) * glm::vec4(JointSetup::BoxOf(other).Middle(), 1.0f));
				if (e != active) Renderer2D::DrawLine(anchor, to, glm::vec4(glm::vec3(color), rope ? 0.75f : 0.3f));
			}
			else if (rope) {
				glm::vec3 to = joint.Created ? joint.RuntimeAnchorB : anchor + glm::vec3(0.0f, joint.RopeLength, 0.0f);
				Renderer2D::DrawLine(anchor, to, color);
			}
		}
	}

	void DrawPostProcessZones(Scene& scene, Entity active) {
		using Area = PostProcessZones::Area;
		for (auto id : scene.GetAllEntitiesWith<PostProcessZoneComponent>()) {
			Entity e{ id, &scene };
			const auto& zone = e.GetComponent<PostProcessZoneComponent>();
			if (scene.IsHidden(id) || zone.Area == Area::Everywhere) continue;
			const auto draw = [&](const glm::mat4& world, const glm::vec4& color) {
				if (zone.Area == Area::Box) Renderer2D::DrawWireBox(world, color);
				else Renderer2D::DrawWireSphere(world, color);
			};
			const glm::vec4 color = zone.Enabled ? glm::vec4(1.0f, 0.62f, 0.25f, e == active ? 0.95f : 0.3f) : glm::vec4(0.6f, 0.6f, 0.6f, 0.35f);
			const glm::mat4 world = scene.GetWorldTransform(e);
			draw(world, color);
			if (e != active || zone.FadeDistance <= 0.0f) continue;
			const glm::vec3 size(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])));
			if (glm::compMin(size) > 1e-4f) draw(world * glm::scale(glm::mat4(1.0f), 1.0f + 2.0f * zone.FadeDistance / size), glm::vec4(glm::vec3(color), 0.35f));
		}
	}

	void DrawForceFields(Scene& scene, Entity active) {
		using Kind = ForceFieldComponent::FieldKind;
		using Area = ForceFieldComponent::FieldArea;
		const auto arrow = [](const glm::vec3& from, const glm::vec3& way, float length, const glm::vec4& color) {
			glm::vec3 to = from + way * length;
			Renderer2D::DrawLine(from, to, color);
			const glm::vec3 side = glm::normalize(glm::cross(way, std::abs(way.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
			for (float s : { -1.0f, 1.0f }) { glm::vec3 barb = to + (side * s * 0.45f - way) * (length * 0.3f); Renderer2D::DrawLine(to, barb, color); }
		};
		for (auto id : scene.GetAllEntitiesWith<ForceFieldComponent>()) {
			Entity e{ id, &scene };
			if (scene.IsHidden(id)) continue;
			const auto& c = e.GetComponent<ForceFieldComponent>();
			const bool chosen = e == active;
			const glm::vec4 color = c.Enabled ? glm::vec4(0.45f, 0.85f, 1.0f, chosen ? 0.95f : 0.3f) : glm::vec4(0.6f, 0.6f, 0.6f, 0.35f);
			const glm::mat4 world = scene.GetWorldTransform(e);
			const glm::vec3 middle(world[3]);
			if (c.Area == Area::Box) Renderer2D::DrawWireBox(world, color);
			else if (c.Area == Area::Sphere) Renderer2D::DrawWireSphere(world, color);
			else if (c.Area == Area::Cone) {
				// (as wide as at its back, a third, up to all of it)
				glm::vec3 last[2];
				for (int i = 0; i <= 24; i++) {
					const float a = glm::two_pi<float>() * static_cast<float>(i) / 24.0f;
					const glm::vec2 round = 0.5f * glm::vec2(std::cos(a), std::sin(a));
					glm::vec3 at[2] = { glm::vec3(world * glm::vec4(round * 0.34f, 0.5f, 1.0f)), glm::vec3(world * glm::vec4(round, -0.5f, 1.0f)) };
					for (int k = 0; k < 2 && i > 0; k++) Renderer2D::DrawLine(last[k], at[k], color);
					if (i % 6 == 0) Renderer2D::DrawLine(at[0], at[1], color);
					last[0] = at[0]; last[1] = at[1];
				}
			}
			if (!chosen) {
				const glm::vec3 way = c.Kind == Kind::Vortex ? glm::normalize(glm::vec3(world[1])) : -glm::normalize(glm::vec3(world[2]));
				if (c.Kind == Kind::Wind || c.Kind == Kind::Push || c.Kind == Kind::Vortex) arrow(middle, way, 0.8f, color);
				continue;
			}
			// Bits of air that go the way it takes them, some steps ahead of each point of a grid. They come and go with its time
			const ForceFields fields = [&] {
				ForceFields all = ForceFieldSystem::Gather(scene, ForceField::All), own;
				for (const ForceField& f : all.Items) if (glm::distance(glm::vec3(f.Data.Middle), middle) < 1e-4f && f.Data.Axis.w == static_cast<float>(c.Kind)) { own.Items.push_back(f); break; }
				return own;
			}();
			if (fields.Empty() || c.Kind == Kind::Thick) continue;
			const glm::mat4 room = c.Area == Area::Everywhere ? glm::translate(glm::mat4(1.0f), middle) * glm::scale(glm::mat4(1.0f), glm::vec3(8.0f, 4.0f, 8.0f)) : world;
			const float size = std::max(glm::length(glm::vec3(room[0])), std::max(glm::length(glm::vec3(room[1])), glm::length(glm::vec3(room[2]))));
			constexpr int kAcross = 5, kSteps = 6;
			for (int i = 0; i < kAcross * kAcross * kAcross; i++) {
				const glm::ivec3 cell(i % kAcross, i / kAcross % kAcross, i / (kAcross * kAcross));
				const float chance = glm::fract(std::sin(static_cast<float>(i) * 12.9898f) * 43758.547f);
				const float moment = glm::fract(static_cast<float>(std::fmod(c.Time, 3600.0)) * 0.6f + chance);
				glm::vec3 p(room * glm::vec4((glm::vec3(cell) + 0.5f) / static_cast<float>(kAcross) - 0.5f, 1.0f));
				const glm::vec4 fade(glm::vec3(color), color.a * std::sin(moment * glm::pi<float>()));
				const auto wayAt = [&](const glm::vec3& at) {
					const FieldEffect f = fields.At(at);
					const glm::vec3 v = f.Blow > 0.0f ? f.Air : f.Push * 0.4f;
					const float l = glm::length(v);
					return l > 0.05f ? v / l * std::min(0.35f + l * 0.05f, 1.4f) : glm::vec3(0.0f);
				};
				const float step = size * 0.035f;
				for (int k = 0; k < static_cast<int>(moment * 5.0f); k++) p += wayAt(p) * step;
				for (int k = 0; k < kSteps; k++) {
					const glm::vec3 v = wayAt(p);
					if (v == glm::vec3(0.0f)) break;
					glm::vec3 to = p + v * step * 0.6f;
					if (k + 1 == kSteps) arrow(p, glm::normalize(v), glm::length(v) * step * 0.6f, fade);
					else Renderer2D::DrawLine(p, to, fade);
					p = to;
				}
			}
		}
	}

	void DrawDecal(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<DecalComponent>() || scene.IsHidden(active)) return;
		const glm::mat4 world = scene.GetWorldTransform(active);
		const glm::vec4 color(0.47f, 0.84f, 0.75f, 0.55f);
		Renderer2D::DrawWireBox(world, color);
		glm::vec3 from(world * glm::vec4(0.0f, 0.5f, 0.0f, 1.0f)), to(world[3]);
		Renderer2D::DrawLine(from, to, color);
	}

	void DrawCracks(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<DestructibleComponent>() || scene.IsHidden(active)) return;
		auto& destructible = active.GetComponent<DestructibleComponent>();
		destructible.Inspected = true;
		const std::vector<glm::vec3>* cracks = DestructionSystem::CracksOf(destructible);
		if (!cracks || destructible.Explode > 0.0f || cracks->size() > 60000) return;
		const TransformComponent pose = scene.GetWorldPose(active);
		const glm::mat4 world = TRS(pose.Translation, pose.Rotation, glm::vec3(1.0f));
		for (size_t i = 0; i + 1 < cracks->size(); i += 2) {
			glm::vec3 to = glm::vec3(world * glm::vec4((*cracks)[i + 1], 1.0f));
			Renderer2D::DrawLine(glm::vec3(world * glm::vec4((*cracks)[i], 1.0f)), to, { 1.0f, 0.75f, 0.35f, 0.85f });
		}
	}

	void DrawWater(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<WaterComponent>() || scene.IsHidden(active)) return;
		std::vector<glm::vec3> outline, current;
		WaterSystem::LinesOf(active.GetComponent<WaterComponent>(), outline, current);
		for (size_t i = 0; i + 1 < outline.size(); i += 2) {
			glm::vec3 to = outline[i + 1];
			Renderer2D::DrawLine(outline[i], to, { 0.3f, 0.75f, 1.0f, 0.9f });
		}
		for (size_t i = 0; i + 1 < current.size(); i += 2) {
			glm::vec3 to = current[i + 1];
			Renderer2D::DrawLine(current[i], to, { 0.75f, 0.95f, 1.0f, 0.55f });
		}
	}

	void DrawLooseGround(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<LooseGroundComponent>() || scene.IsHidden(active)) return;
		// The rectangle that it covers, and how far over and under it the ground is looked for
		const auto& c = active.GetComponent<LooseGroundComponent>();
		const TransformComponent pose = scene.GetWorldPose(active);
		const glm::vec3 ahead = glm::quat(pose.Rotation) * glm::vec3(0.0f, 0.0f, 1.0f);
		const glm::mat4 place = glm::translate(glm::mat4(1.0f), pose.Translation) * glm::rotate(glm::mat4(1.0f), std::atan2(ahead.x, ahead.z), glm::vec3(0.0f, 1.0f, 0.0f));
		Renderer2D::DrawWireBox(place * glm::scale(glm::mat4(1.0f), glm::vec3(c.Size.x, 0.001f, c.Size.y)), { 0.95f, 0.85f, 0.55f, 0.95f });
		Renderer2D::DrawWireBox(place * glm::scale(glm::mat4(1.0f), glm::vec3(c.Size.x, 2.0f * c.Reach, c.Size.y)), { 0.95f, 0.85f, 0.55f, 0.25f });
	}

	namespace {
		// The mask as few flat squares: large ones where it is the same all over, small ones at its edges
		struct MaskVeil {
			struct Square { int X, Z, Side; float Value, Lift; };   // Lift: how far the ground bulges over it
			uint64_t Of = 0, Revision = 0, Ground = 0;
			std::vector<Square> Squares;

			void Build(const Terrain::Heightfield& heights, const std::vector<float>& mask, int smallest) {
				Squares.clear();
				const int cells = static_cast<int>(heights.GetResolution()) - 1;
				int side = smallest;
				while (side < cells) side *= 2;
				Split(heights, mask, 0, 0, std::min(side, 1 << 12), smallest, cells);
			}
			static float Bulge(const Terrain::Heightfield& h, int x, int z, int x1, int z1) {
				const float a = h.At(x, z), b = h.At(x1, z), d = h.At(x, z1), e = h.At(x1, z1);
				float most = 0.0f;
				for (int j = z; j <= z1; j++) for (int i = x; i <= x1; i++) {
					// (the two triangles it is drawn with)
					const float u = static_cast<float>(i - x) / static_cast<float>(x1 - x), v = static_cast<float>(j - z) / static_cast<float>(z1 - z);
					const float flat = u + v <= 1.0f ? a + (b - a) * u + (d - a) * v : e + (d - e) * (1.0f - u) + (b - e) * (1.0f - v);
					most = std::max(most, h.At(i, j) - flat);
				}
				return most;
			}
			void Split(const Terrain::Heightfield& h, const std::vector<float>& mask, int x, int z, int side, int smallest, int cells) {
				if (x >= cells || z >= cells) return;
				const int x1 = std::min(x + side, cells), z1 = std::min(z + side, cells);
				float lo = 1.0f, hi = 0.0f, sum = 0.0f;
				int count = 0;
				for (int j = z; j <= z1; j++) for (int i = x; i <= x1; i++) { const float v = mask[h.Index(i, j)]; lo = std::min(lo, v); hi = std::max(hi, v); sum += v; count++; }
				if (hi < 0.02f) return;
				// (not too large either: it lies on the ground, which is not flat)
				if (side <= smallest || (hi - lo < 0.08f && side <= smallest * 4)) { Squares.push_back({ x, z, side, sum / static_cast<float>(count), Bulge(h, x, z, x1, z1) }); return; }
				const int half = side / 2;
				for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) Split(h, mask, x + i * half, z + j * half, half, smallest, cells);
			}
		};
	}

	void DrawTerrainMask(Scene& scene, Entity terrain) {
		if (!terrain || !terrain.HasComponent<TerrainComponent>() || scene.IsHidden(terrain)) return;
		const auto& c = terrain.GetComponent<TerrainComponent>();
		if (c.Mask.IsEmpty()) return;
		const Terrain::Heightfield& h = c.Heights;
		const int cells = static_cast<int>(h.GetResolution()) - 1;
		static MaskVeil s_Veil;
		const uint64_t of = static_cast<uint64_t>(terrain.GetUUID());
		if (s_Veil.Of != of || s_Veil.Revision != c.Mask.Revision() || s_Veil.Ground != h.GetRevision()) {
			s_Veil.Of = of;
			s_Veil.Revision = c.Mask.Revision();
			s_Veil.Ground = h.GetRevision();
			s_Veil.Build(h, c.Mask.Values(), std::max(cells / 128, 1));
		}
		const glm::mat4 world = scene.GetWorldTransform(terrain);
		const float over = h.GetSpacing() * 0.12f + 0.01f;
		const auto at = [&](int x, int z, float lift) {
			x = std::min(x, cells); z = std::min(z, cells);
			const glm::vec2 xz = h.SampleToLocal(static_cast<float>(x), static_cast<float>(z));
			return glm::vec3(world * glm::vec4(xz.x, h.At(x, z) + over + lift, xz.y, 1.0f));
		};
		for (const MaskVeil::Square& s : s_Veil.Squares) {
			const glm::vec3 a = at(s.X, s.Z, s.Lift), b = at(s.X + s.Side, s.Z, s.Lift), d = at(s.X, s.Z + s.Side, s.Lift), e = at(s.X + s.Side, s.Z + s.Side, s.Lift);
			const glm::vec4 color(0.75f, 0.08f, 0.10f, 0.5f * s.Value);
			Renderer2D::DrawTriangle(a, d, b, color);
			Renderer2D::DrawTriangle(b, d, e, color);
		}
	}

	void DrawSoftBody(Scene& scene, Entity active) {
		if (!active || !active.HasComponent<SoftBodyComponent>() || scene.IsHidden(active)) return;
		auto& soft = active.GetComponent<SoftBodyComponent>();
		soft.Inspected = true;
		std::vector<glm::vec3> lines, attached;
		SoftBodySystem::CellsOf(scene, active, lines, attached);
		if (lines.size() < 60000)
			for (size_t i = 0; i + 1 < lines.size(); i += 2) {
				glm::vec3 to = lines[i + 1];
				Renderer2D::DrawLine(lines[i], to, { 0.45f, 0.85f, 1.0f, 0.55f });
			}
		const glm::vec4 held(1.0f, 0.62f, 0.2f, 1.0f);
		for (const glm::vec3& p : attached) Renderer2D::DrawWireBox(glm::scale(glm::translate(glm::mat4(1.0f), p), glm::vec3(0.03f)), held);
		if (soft.Attached == SoftBodyComponent::Hold::Around && scene.GetMode() == SceneMode::Edit)
			Renderer2D::DrawWireSphere(glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(scene.GetWorldTransform(active) * glm::vec4(soft.AttachPoint, 1.0f))), glm::vec3(soft.AttachRadius)), held);
	}

	void DrawNavigation(Scene& scene) {
		auto box = [](const glm::mat4& world, const glm::vec3& size, const glm::vec4& color) { Renderer2D::DrawWireBox(world * glm::scale(glm::mat4(1.0f), size), color); };
		for (auto id : scene.GetAllEntitiesWith<NavMeshVolumeComponent>()) {
			Entity e{ id, &scene };
			box(scene.GetWorldTransform(e), e.GetComponent<NavMeshVolumeComponent>().Size, { 0.35f, 0.65f, 1.0f, 0.8f });
		}
		for (auto id : scene.GetAllEntitiesWith<NavModifierComponent>()) {
			Entity e{ id, &scene };
			const auto& m = e.GetComponent<NavModifierComponent>();
			box(scene.GetWorldTransform(e), m.Size, m.Walkable ? glm::vec4(1.0f, 0.6f, 0.15f, 1.0f) : glm::vec4(1.0f, 0.25f, 0.2f, 1.0f));
		}
		for (auto id : scene.GetAllEntitiesWith<NavObstacleComponent>()) {
			Entity e{ id, &scene };
			const auto& o = e.GetComponent<NavObstacleComponent>();
			box(scene.GetWorldTransform(e), o.Size, o.Enabled ? glm::vec4(1.0f, 0.3f, 0.3f, 1.0f) : glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		}
		for (auto id : scene.GetAllEntitiesWith<NavLinkComponent>()) {
			Entity e{ id, &scene };
			const auto& l = e.GetComponent<NavLinkComponent>();
			const glm::mat4 world = scene.GetWorldTransform(e);
			const glm::vec3 a = glm::vec3(world * glm::vec4(l.Start, 1.0f)), b = glm::vec3(world * glm::vec4(l.End, 1.0f));
			const glm::vec4 color(0.75f, 0.45f, 1.0f, 1.0f);
			const float lift = std::max(l.JumpHeight, 0.25f + glm::length(b - a) * 0.15f);
			glm::vec3 last = a;
			for (int i = 1; i <= 12; i++) {
				const float t = i / 12.0f;
				glm::vec3 p = glm::mix(a, b, t) + glm::vec3(0.0f, 4.0f * lift * t * (1.0f - t), 0.0f);
				Renderer2D::DrawLine(last, p, color);
				last = p;
			}
			for (const glm::vec3& end : { a, b })
				Renderer2D::DrawWireCylinder(glm::translate(glm::mat4(1.0f), end) * glm::scale(glm::mat4(1.0f), glm::vec3(l.Radius * 2.0f, 0.05f, l.Radius * 2.0f)), color);
		}

		NavigationSystem* nav = NavigationSystem::Of(scene);
		Navigation::NavMesh* mesh = nav ? nav->GetNavMesh() : nullptr;
		if (!mesh) return;
		// The geometry changes only when a tile changes
		struct Cache { const void* Mesh = nullptr; uint64_t Revision = 0; std::vector<Navigation::NavMesh::DebugTriangle> Triangles; std::vector<glm::vec3> Edges, Links; };
		static Cache s_Cache;
		if (s_Cache.Mesh != mesh || s_Cache.Revision != mesh->GetRevision()) {
			s_Cache.Mesh = mesh;
			s_Cache.Revision = mesh->GetRevision();
			mesh->GetDebugGeometry(s_Cache.Triangles, s_Cache.Edges, s_Cache.Links);
		}
		const glm::vec3 up(0.0f, 0.04f, 0.0f);
		for (const auto& t : s_Cache.Triangles) {
			const glm::vec4 color = t.Area == Navigation::Areas::kWalkable ? glm::vec4(0.2f, 0.85f, 0.45f, 0.35f) : glm::vec4(1.0f, 0.6f, 0.15f, 0.4f);
			Renderer2D::DrawTriangle(t.A + up, t.B + up, t.C + up, color);
		}
		for (size_t i = 0; i + 1 < s_Cache.Edges.size(); i += 2) {
			glm::vec3 b = s_Cache.Edges[i + 1] + up;
			Renderer2D::DrawLine(s_Cache.Edges[i] + up, b, { 0.1f, 0.45f, 0.2f, 1.0f });
		}

		// The agents and their ways
		std::vector<NavigationSystem::DebugAgent> agents;
		nav->GetDebugAgents(agents);
		for (const auto& a : agents) {
			Renderer2D::DrawWireCylinder(glm::translate(glm::mat4(1.0f), a.Position + up) * glm::scale(glm::mat4(1.0f), glm::vec3(a.Radius * 2.0f, 0.05f, a.Radius * 2.0f)), { 0.3f, 0.75f, 1.0f, 1.0f });
			glm::vec3 last = a.Position + up;
			for (const glm::vec3& corner : a.Corners) {
				glm::vec3 p = corner + up;
				Renderer2D::DrawLine(last, p, { 1.0f, 0.9f, 0.25f, 1.0f });
				last = p;
			}
		}
	}

	void DrawSkeletons(Scene& scene) {
		const float previousWidth = Renderer2D::GetLineWidth();
		Renderer2D::SetLineWidth(2.0f);
		for (auto id : scene.GetAllEntitiesWith<MeshComponent, AnimatorComponent>()) {
			Entity e{ id, &scene };
			const auto& mesh = e.GetComponent<MeshComponent>();
			const auto& animator = e.GetComponent<AnimatorComponent>();
			if (!animator.ShowSkeleton || !mesh.MeshModel || !mesh.MeshModel->IsSkinned() || scene.IsHidden(id)) continue;

			const auto& nodes = mesh.MeshModel->GetSkeleton()->Nodes;
			const auto& pose = animator.NodeTransforms;
			if (pose.size() != nodes.size()) continue;   // filled by AnimationSystem next frame

			const glm::mat4 world = scene.GetWorldTransform(e);
			for (size_t i = 0; i < nodes.size(); i++) {
				const int parent = nodes[i].Parent;
				// Only segments between two bones
				if (parent < 0 || nodes[i].BoneIndex < 0 || nodes[parent].BoneIndex < 0) continue;
				const bool selected = animator.EditorSelectedNode >= 0 &&
					(static_cast<int>(i) == animator.EditorSelectedNode || parent == animator.EditorSelectedNode);
				const bool debugged = nodes[i].BoneIndex == animator.DebugWeightsBone;
				const glm::vec4 color = selected ? glm::vec4(0.2f, 0.85f, 1.0f, 1.0f)
					: debugged ? glm::vec4(1.0f, 0.35f, 0.1f, 1.0f) : glm::vec4(1.0f, 0.85f, 0.2f, 1.0f);
				const glm::vec3 from = glm::vec3(world * pose[parent][3]);
				glm::vec3 to = glm::vec3(world * pose[i][3]);
				Renderer2D::DrawLine(from, to, color);
			}
		}
		Renderer2D::SetLineWidth(previousWidth);
	}

	void DrawBoneAttachment(Scene& scene, Entity selected) {
		if (!selected || !selected.HasComponent<BoneAttachmentComponent>()) return;
		const auto& c = selected.GetComponent<BoneAttachmentComponent>();
		Entity target = BoneAttachmentSystem::TargetOf(selected, c);
		if (!target || !target.HasComponent<MeshComponent>()) return;
		const auto& mesh = target.GetComponent<MeshComponent>();
		if (!mesh.MeshModel || !mesh.MeshModel->GetSkeleton()) return;
		const float previousWidth = Renderer2D::GetLineWidth();
		Renderer2D::SetLineWidth(2.0f);
		const auto& nodes = mesh.MeshModel->GetSkeleton()->Nodes;
		std::vector<glm::mat4> at(nodes.size());
		for (size_t i = 0; i < nodes.size(); i++) if (!BoneAttachmentSystem::BoneInWorld(target, nodes[i].Name, at[i])) at[i] = glm::mat4(1.0f);
		for (size_t i = 0; i < nodes.size(); i++) {
			const int parent = nodes[i].Parent;
			if (parent < 0 || nodes[i].BoneIndex < 0 || nodes[parent].BoneIndex < 0) continue;
			const bool mine = nodes[parent].Name == c.Bone;
			glm::vec3 to(at[i][3]);
			Renderer2D::DrawLine(glm::vec3(at[parent][3]), to, mine ? glm::vec4(0.2f, 0.85f, 1.0f, 1.0f) : glm::vec4(1.0f, 0.85f, 0.2f, 0.55f));
		}
		// The axes of the bone, and the way from it to what goes with it
		for (size_t i = 0; i < nodes.size(); i++) if (nodes[i].Name == c.Bone) {
			const glm::vec3 joint(at[i][3]);
			for (int k = 0; k < 3; k++) {
				glm::vec3 end = joint + glm::vec3(at[i][k]) * 0.12f;
				Renderer2D::DrawLine(joint, end, glm::vec4(k == 0 ? 1.0f : 0.25f, k == 1 ? 0.9f : 0.25f, k == 2 ? 1.0f : 0.25f, 1.0f));
			}
			glm::vec3 there(scene.GetWorldTransform(selected)[3]);
			Renderer2D::DrawLine(joint, there, glm::vec4(0.2f, 0.85f, 1.0f, 0.8f));
			break;
		}
		Renderer2D::SetLineWidth(previousWidth);
	}

}
