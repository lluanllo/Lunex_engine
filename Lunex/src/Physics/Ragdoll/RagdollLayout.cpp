#include "stpch.h"
#include "RagdollLayout.h"

#include "Resources/Mesh/Model.h"

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {

		constexpr float kPi = 3.14159265358979f;

		// Closest distance between the segments p0-p1 and q0-q1
		float SegmentDistance(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& q0, const glm::vec3& q1) {
			const glm::vec3 d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
			const float a = glm::dot(d1, d1), e = glm::dot(d2, d2), f = glm::dot(d2, r);
			float s = 0.0f, t = 0.0f;
			if (a <= 1e-12f && e <= 1e-12f) return glm::length(r);
			if (a <= 1e-12f) t = std::clamp(f / e, 0.0f, 1.0f);
			else {
				const float c = glm::dot(d1, r);
				if (e <= 1e-12f) s = std::clamp(-c / a, 0.0f, 1.0f);
				else {
					const float b = glm::dot(d1, d2), denom = a * e - b * b;
					s = denom > 1e-12f ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
					t = (b * s + f) / e;
					if (t < 0.0f) { t = 0.0f; s = std::clamp(-c / a, 0.0f, 1.0f); }
					else if (t > 1.0f) { t = 1.0f; s = std::clamp((b - c) / a, 0.0f, 1.0f); }
				}
			}
			return glm::length((p0 + d1 * s) - (q0 + d2 * t));
		}

		// The value below which a share q of v lies (v is reordered)
		float Percentile(std::vector<float>& v, float q) {
			const size_t k = std::min(static_cast<size_t>(q * static_cast<float>(v.size() - 1) + 0.5f), v.size() - 1);
			std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
			return v[k];
		}

		struct SkinPoint {
			glm::vec3 P;
			int Node;   // node of the bone that moves it the most
		};

		// Every vertex of the skin in the world at the pose of the palette
		std::vector<SkinPoint> SkinPoints(const Skeleton& skeleton, const Model* skin, const std::vector<glm::mat4>& palette, const glm::mat4& modelToWorld) {
			std::vector<SkinPoint> points;
			if (!skin) return points;
			std::vector<int> nodeOfBone(skeleton.GetBoneCount(), -1);
			for (int i = 0; i < static_cast<int>(skeleton.Nodes.size()); i++) {
				const int bone = skeleton.Nodes[i].BoneIndex;
				if (bone >= 0 && bone < static_cast<int>(nodeOfBone.size())) nodeOfBone[bone] = i;
			}
			const int bones = static_cast<int>(std::min(palette.size(), nodeOfBone.size()));
			for (const auto& mesh : skin->GetMeshes()) {
				const auto& vertices = mesh->GetVertices();
				const auto& ids = mesh->GetBoneIDs();
				const auto& weights = mesh->GetBoneWeights();
				if (ids.size() != vertices.size() || weights.size() != vertices.size()) continue;
				points.reserve(points.size() + vertices.size());
				for (size_t v = 0; v < vertices.size(); v++) {
					glm::mat4 m(0.0f);
					float total = 0.0f, best = 0.0f;
					int strongest = -1;
					for (int k = 0; k < MAX_BONE_INFLUENCES; k++) {
						const int id = ids[v][k];
						const float w = weights[v][k];
						if (w <= 0.0f || id < 0 || id >= bones) continue;
						m += palette[id] * w;
						total += w;
						if (w > best) { best = w; strongest = id; }
					}
					if (strongest < 0 || nodeOfBone[strongest] < 0) continue;
					points.push_back({ glm::vec3(modelToWorld * (m / total) * glm::vec4(vertices[v].Position, 1.0f)), nodeOfBone[strongest] });
				}
			}
			return points;
		}

		// The axis of a bone: to its child or to the middle of its children. When they spread all around it
		// (the hips: spine up, legs down to the sides) it is a hub: a ball at its head
		void BoneAxis(int i, int parent, const std::vector<glm::vec3>& head, const std::vector<std::vector<int>>& kids, float minLength,
			glm::vec3& a, glm::vec3& b)
		{
			a = head[i];
			const auto& k = kids[i];
			if (k.empty()) {
				// An end: on along the bone above it (the skin lengthens it later)
				const glm::vec3 along = parent >= 0 ? head[i] - head[parent] : glm::vec3(0.0f, 2.0f * minLength, 0.0f);
				b = head[i] + along * 0.5f;
				return;
			}
			glm::vec3 middle(0.0f);
			for (int j : k) middle += head[j];
			middle /= static_cast<float>(k.size());
			b = k.size() == 1 || glm::distance(middle, a) >= 0.5f * minLength ? middle : a;
		}

		// The segment inside the capsule (its ends are half spheres around it)
		void Core(const RagdollPart& part, glm::vec3& a, glm::vec3& b) {
			const float len = part.Length();
			const glm::vec3 dir = len > 1e-6f ? (part.B - part.A) / len : glm::vec3(0.0f);
			const float inset = std::min(part.Radius, len * 0.5f);
			a = part.A + dir * inset;
			b = part.B - dir * inset;
		}

	}

	float RagdollPart::Length() const { return glm::distance(A, B); }

	float RagdollPart::Volume() const {
		const float cylinder = std::max(Length() - 2.0f * Radius, 0.0f);
		return kPi * Radius * Radius * cylinder + (4.0f / 3.0f) * kPi * Radius * Radius * Radius;
	}

	RagdollLayout Ragdoll::Fit(const Skeleton& skeleton, const std::vector<glm::mat4>& nodeWorld, const Model* skin,
		const std::vector<glm::mat4>& palette, const glm::mat4& modelToWorld, const RagdollFit& fit)
	{
		RagdollLayout layout;
		const int n = static_cast<int>(skeleton.Nodes.size());
		if (n == 0 || static_cast<int>(nodeWorld.size()) < n) return layout;
		layout.PartOfNode.assign(n, -1);

		std::vector<glm::vec3> head(n);
		std::vector<std::vector<int>> kids(n);
		glm::vec3 lo(1e30f), hi(-1e30f);
		for (int i = 0; i < n; i++) {
			head[i] = glm::vec3(nodeWorld[i][3]);
			if (skeleton.Nodes[i].Parent >= 0) kids[skeleton.Nodes[i].Parent].push_back(i);
			if (skeleton.Nodes[i].BoneIndex >= 0) { lo = glm::min(lo, head[i]); hi = glm::max(hi, head[i]); }
		}
		layout.Height = hi.x >= lo.x ? std::max({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 1e-3f }) : 1.0f;
		const float minLength = std::max(fit.MinBoneLength, 0.0f) * layout.Height;

		const std::vector<SkinPoint> skinPoints = SkinPoints(skeleton, skin, palette, modelToWorld);
		std::vector<int> skinCount(n, 0);
		for (const auto& p : skinPoints) skinCount[p.Node]++;

		auto custom = [&](const std::string& name) -> const RagdollBone* {
			for (const auto& b : fit.Bones) if (b.Name == name) return &b;
			return nullptr;
		};
		auto limit = [](float custom, float fallback) { return glm::radians(std::clamp(custom >= 0.0f ? custom : fallback, 0.0f, 180.0f)); };

		// ---- The bones that get a body; the rest ride on the part above them ----
		std::vector<int> carrier(n, -1);
		bool haveRoot = false;
		for (int i = 0; i < n; i++) {
			const SkeletonNode& node = skeleton.Nodes[i];
			const int above = node.Parent >= 0 ? carrier[node.Parent] : -1;
			carrier[i] = above;
			if (node.BoneIndex < 0) continue;

			glm::vec3 a, b;
			BoneAxis(i, node.Parent, head, kids, minLength, a, b);
			const RagdollBone* own = custom(node.Name);
			bool wanted;
			// The root of the ragdoll is the first bone with skin (a bone on the floor under the hips has none)
			if (!haveRoot) wanted = skinPoints.empty() || skinCount[i] > 0;
			// (a hub has no length: it counts by the reach of its children)
			else if (fit.Bones.empty() && a == b) wanted = !kids[i].empty() && (skinPoints.empty() || skinCount[i] >= 4);
			else if (!fit.Bones.empty()) wanted = own != nullptr;
			// (end markers, like a node at the top of the head, move no skin; without skin, they have no children)
			else wanted = glm::distance(a, b) >= minLength && (skinPoints.empty() ? !kids[i].empty() : skinCount[i] >= 4);
			if (!wanted) continue;
			haveRoot = true;

			RagdollPart part;
			part.Node = i;
			part.Parent = above;
			part.A = a;
			part.B = b;
			part.Radius = own && own->Radius > 0.0f ? own->Radius : 0.0f;
			part.Swing = limit(own ? own->SwingLimit : -1.0f, fit.SwingLimit);
			part.Twist = limit(own ? own->TwistLimit : -1.0f, fit.TwistLimit);
			part.Joint = own ? own->Joint : RagdollJoint::Auto;
			carrier[i] = static_cast<int>(layout.Parts.size());
			layout.PartOfNode[i] = carrier[i];
			layout.Parts.push_back(part);
		}
		if (layout.Parts.empty()) return layout;

		// ---- Fitted to the skin each part carries ----
		std::vector<std::vector<glm::vec3>> partSkin(layout.Parts.size());
		for (const auto& p : skinPoints)
			if (carrier[p.Node] >= 0) partSkin[carrier[p.Node]].push_back(p.P);
		std::vector<bool> hasChild(layout.Parts.size(), false);
		for (const auto& part : layout.Parts) if (part.Parent >= 0) hasChild[part.Parent] = true;

		for (size_t idx = 0; idx < layout.Parts.size(); idx++) {
			RagdollPart& part = layout.Parts[idx];
			const auto& points = partSkin[idx];
			float len = part.Length();
			const glm::vec3 dir = len > 1e-6f ? (part.B - part.A) / len : glm::vec3(0.0f, 1.0f, 0.0f);

			// The ends of the body (head, hands, feet) reach as far as their skin goes
			if (!hasChild[idx] && points.size() >= 8) {
				std::vector<float> along;
				along.reserve(points.size());
				for (const auto& p : points) along.push_back(glm::dot(p - part.A, dir));
				const float reach = Percentile(along, 0.9f);
				if (reach > len) { part.B = part.A + dir * reach; len = reach; }
			}
			if (part.Radius > 0.0f) continue;

			// Thickness: the typical distance from the axis to the skin beside it
			std::vector<float> across;
			for (const auto& p : points) {
				const float t = glm::dot(p - part.A, dir);
				if (t >= 0.0f && t <= len) across.push_back(glm::length((p - part.A) - dir * t));
			}
			if (across.size() < 8) {
				across.clear();
				for (const auto& p : points) across.push_back(SegmentDistance(p, p, part.A, part.B));
			}
			// (a hub without skin: as far as its nearest child)
			float fallback = 0.2f * std::max(len, minLength);
			if (len < 1e-6f) {
				fallback = 1e30f;
				for (int k = 0; k < static_cast<int>(skeleton.Nodes.size()); k++)
					if (skeleton.Nodes[k].Parent == part.Node) fallback = std::min(fallback, glm::distance(head[k], part.A) * 0.8f);
				if (fallback > 1e29f) fallback = minLength;
			}
			const float radius = across.size() >= 3 ? Percentile(across, 0.5f) : fallback;
			part.Radius = std::clamp(radius, 0.01f * layout.Height, 0.15f * layout.Height);
		}

		// ---- Parts that already touch (not joined to each other): they would push each other apart ----
		for (int i = 0; i < static_cast<int>(layout.Parts.size()); i++)
			for (int j = i + 1; j < static_cast<int>(layout.Parts.size()); j++) {
				const RagdollPart& p = layout.Parts[i];
				const RagdollPart& q = layout.Parts[j];
				if (p.Parent == j || q.Parent == i) continue;
				glm::vec3 pa, pb, qa, qb;
				Core(p, pa, pb);
				Core(q, qa, qb);
				if (SegmentDistance(pa, pb, qa, qb) < p.Radius + q.Radius) layout.Overlaps.emplace_back(i, j);
			}
		return layout;
	}

}
