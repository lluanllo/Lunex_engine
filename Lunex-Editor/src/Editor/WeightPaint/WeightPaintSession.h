#pragma once

/**
 * @file WeightPaintSession.h
 * @brief Blender's Weight Paint mode on a mesh: the weights of the active vertex group shown as
 * colors and painted with brushes.
 *
 * Works on the mesh as it is posed (pose it in Pose mode, then paint where it bends). The weights
 * live in the entity's SkinWeightsComponent (added on entering), so they are saved with the scene
 * and every stroke is one undo step.
 *
 * Painting follows Blender: within a stroke a vertex never goes past what one dab at the
 * strength would give (no build-up), Auto Normalize keeps every vertex adding up to 1 without
 * touching locked groups, and X Mirror paints the other side's group on the mirrored vertex.
 */

#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	struct SkinWeightsComponent;
	class Model;

	enum class WeightTool { Draw = 0, Blur, Average, Smear, Gradient, Sample, Count };
	enum class WeightBlend { Mix = 0, Add, Subtract, Lighten, Darken, Multiply, Count };
	enum class WeightFalloff { Smooth = 0, Sphere, Linear, Sharp, Constant, Count };

	struct WeightBrush {
		float Weight = 1.0f;           // what Draw paints towards
		float Radius = 50.0f;          // screen pixels
		float Strength = 1.0f;
		WeightBlend Blend = WeightBlend::Mix;
		WeightFalloff Falloff = WeightFalloff::Smooth;
		bool Projected = false;        // falloff by distance on the screen (else in 3D around the point)
		bool FrontFacesOnly = true;
		bool Accumulate = false;       // dabs of a stroke build up (else a stroke stops at the strength)
		float Spacing = 0.1f;          // between dabs, fraction of the radius
		bool RadialGradient = false;   // Gradient tool: from the start outwards (else along the line)
	};

	class WeightPaintSession {
	public:
		static WeightPaintSession& Get();

		// A mesh whose weights can be shown and painted: a skinned model, or any mesh that is not rebuilt (terrain,
		// Nature, geometry nodes) and whose vertices the groups it has were made for
		static bool CanPaint(Entity entity);
		// For a mesh without skeleton: the active group, one value per vertex of each submesh (Mesh::GetUniqueID), for
		// the viewport. Null for skinned models (the renderer reads their bones)
		std::shared_ptr<const std::vector<std::pair<uint64_t, std::vector<float>>>> StaticValues() const;

		// Gives the mesh that group, and makes it the active one. A new one has `fresh` in every vertex. False when it cannot
		static bool MakeGroup(Entity entity, const std::string& group, float fresh = 0.0f);

		void Begin(Entity entity);
		void End();
		bool IsActive() const { return static_cast<bool>(m_Entity); }
		Entity GetEntity() const { return m_Entity; }

		// Every editor frame in the mode: the posed mesh on the CPU (when the pose or weights change)
		void Update();

		// ---- Settings ----
		WeightTool GetTool() const { return m_Tool; }
		void SetTool(WeightTool tool) { m_Tool = tool; }
		WeightBrush& Brush() { return m_Brush; }
		const WeightBrush& Brush() const { return m_Brush; }
		bool AutoNormalize = true;
		bool MirrorX = false;
		bool ShowZeroBlack = false;    // vertices out of the group black (Blender's "Zero Weights: Active")

		// ---- Groups ----
		SkinWeightsComponent* Weights() const;
		int GetActiveGroup() const;
		void SetActiveGroup(int group);
		std::string GroupName(int group) const;
		int GroupCount() const;
		// The palette bone that shows the active group (-1: the group deforms nothing yet)
		int ActiveBone() const;

		// ---- Picking ----
		struct Hit {
			glm::vec3 World{ 0.0f };
			size_t Mesh = 0;
			uint32_t Triangle = 0;
			glm::vec3 Barycentric{ 0.0f };
			float Distance = 0.0f;
		};
		std::optional<Hit> Raycast(const glm::vec3& origin, const glm::vec3& direction) const;
		float WeightAt(const Hit& hit, int group) const;
		int StrongestGroupAt(const Hit& hit) const;
		// Bones as world segments (head, tail) for drawing and Ctrl+click
		struct BoneLine { std::string Name; glm::vec3 Head, Tail; };
		std::vector<BoneLine> BoneLines() const;

		// ---- Strokes (the tool calls these) ----
		struct DabArea {
			glm::vec3 Center{ 0.0f };                       // world, where the brush is
			glm::vec2 Screen{ 0.0f };                       // pixel of the center
			float WorldRadius = 0.0f;
			glm::vec3 ViewDirection{ 0.0f, 0.0f, -1.0f };   // camera forward (front faces)
			glm::vec3 CameraPosition{ 0.0f };
			bool Orthographic = false;
			glm::mat4 ViewProjection{ 1.0f };
			glm::vec2 ViewportMin{ 0.0f }, ViewportSize{ 1.0f };
			glm::vec2 StrokeDirection{ 0.0f };              // Smear: screen direction of the motion
			bool Invert = false;                            // Ctrl: Draw subtracts
		};
		void BeginStroke();
		void Dab(const DabArea& area);
		// Gradient from screen point a to b (the stroke's starting weights blended towards it)
		void Gradient(const DabArea& area, const glm::vec2& a, const glm::vec2& b);
		void EndStroke();
		bool IsStroking() const { return m_Stroking; }

		// The meshes take the painted weights (at most every few frames while painting)
		void Commit(bool force);

		// Weights of the mesh's vertices (CPU, in the pose shown), for tests and the tool's cursor
		const std::vector<std::vector<glm::vec3>>& WorldPositions() const { return m_World; }

	private:
		WeightPaintSession() = default;
		void Rebuild();
		float Falloff(float t) const;
		// One vertex of the active (or mirrored) group: from its stroke start towards the target
		void PaintVertex(size_t mesh, size_t vertex, int group, float alpha, bool invert);
		void Changed(size_t mesh, size_t vertex, int group);
		int MirrorGroup(int group) const;

		Entity m_Entity;
		int m_PreviousDebugBone = -1;
		WeightTool m_Tool = WeightTool::Draw;
		WeightBrush m_Brush;

		// The mesh as shown
		const Model* m_Model = nullptr;
		std::vector<std::vector<glm::vec3>> m_World, m_Normals;
		std::vector<std::vector<std::vector<uint32_t>>> m_Neighbors;   // [mesh][vertex] -> ring
		std::vector<std::vector<int>> m_Mirror;                         // [mesh][vertex] -> mirrored vertex
		std::vector<glm::mat4> m_LastBones;
		glm::mat4 m_LastWorld{ 0.0f };
		uint64_t m_LastSkin = 0;

		// The stroke
		bool m_Stroking = false;
		bool m_Dirty = false;
		double m_LastCommit = 0.0;
		struct Start { float Weight = 0.0f; float Alpha = 0.0f; };
		std::vector<std::unordered_map<uint64_t, Start>> m_StrokeStart;   // [mesh] key: vertex << 16 | group
	};

}
