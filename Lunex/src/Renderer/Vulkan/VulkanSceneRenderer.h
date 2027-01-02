#pragma once

/**
 * @file VulkanSceneRenderer.h
 * @brief Native Vulkan scene renderer (used when the Vulkan backend is active).
 *
 * Draws the scene with prebuilt pipelines and GPU-resident data instead of emulating the
 * OpenGL renderers call by call. Frame of one view:
 *  1. sun shadow map (4096, texel-snapped ortho fit to the view, 5x5 PCF)
 *  2. opaque HDR pass: meshes (classic PBR materials and node-graph materials, static and
 *     skinned), sky; entity IDs for picking
 *  3. transparent HDR pass: glass / transmission / blended graph materials (sorted, with
 *     screen-space refraction of a mipmapped copy of the opaque scene), Renderer2D sprites,
 *     circles and particles
 *  4. bloom (13-tap downsample chain + tent upsample)
 *  5. composite to the 8-bit output: exposure, tone mapping, gamma, vignette, chromatic
 *     aberration; then the editor grid, Renderer2D overlays (icons, gizmos, frustums,
 *     colliders) and the selection outline
 * With the path tracer (VulkanPathTracer) steps 1-3 are traced instead: it fills the HDR image,
 * the entity IDs and the depth; everything after is the same.
 * Output is an RGBA8 image in GL row order (standard Vulkan viewport), shown by the viewport
 * like the GL framebuffer.
 */

#include "Core/Core.h"

namespace Lunex::RHI::Vk { class VulkanTexture2D; }

#include <entt.hpp>
#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Lunex {

	class Mesh;
	class Scene;
	class Texture2D;

	struct VulkanRenderView {
		glm::mat4 View{ 1.0f };
		glm::mat4 Projection{ 1.0f };
		glm::vec3 CameraPosition{ 0.0f };
		// Orthographic views: distance from the eye to the point being looked at. The eye sits far
		// behind the scene, so the sun shadow covers a slab around this depth (0 = use the near plane)
		float FocusDistance = 0.0f;
		uint32_t Width = 1, Height = 1;
		// 0 = editor viewport, 1 = camera preview (separate targets)
		uint32_t ViewID = 0;
		// A preview (RenderPreview) whose scene has fire or liquids of its own: they are moved and drawn in it too
		bool Simulates = false;
		bool DrawGrid = true;
		bool DrawSky = true;
		// Depth of field (radius of the lens in world units, 0 = everything in focus)
		float LensRadius = 0.0f;
		float LensFocus = 10.0f;
		int LensBlades = 0;
		// HDR clear color where nothing is drawn (DrawSky = false)
		glm::vec4 Background{ 0.1f, 0.1f, 0.1f, 1.0f };
		bool Shadows = true;
		bool PostProcess = true;
		// The scene's Renderer2D batches submitted since the last Render (sprites, text, particles),
		// drawn through this view's camera
		bool Draw2D = true;
		// The editor's (icons, gizmos): drawn through the camera they were recorded with
		bool DrawOverlays2D = true;
		// Entity IDs drawn with the selection outline
		std::vector<int> Selected;
		// Mouse position in pixels (GL convention: origin bottom-left), -1 = none
		int PickX = -1, PickY = -1;
		// Rectangle whose entities are wanted (x, y, width, height; GL convention), width 0 = none
		glm::ivec4 PickRect{ 0 };
		// Wires of the meshes: 0 none, 1 over the image, 2 only the wires (see-through, nothing rendered); 3: no wires, a color
		// for each cluster of the large meshes and for the level of detail of the others
		uint32_t Wireframe = 0;
		// Weight paint: this entity is drawn with the weights of one bone (its palette index),
		// Blender's weight ramp; -1 = none. WeightZeroBlack: vertices without it in black
		int WeightEntity = -1;
		int WeightBone = -1;
		bool WeightZeroBlack = false;
		// Set for a mesh without skeleton: the painted group, one value per vertex of each submesh (Mesh::GetUniqueID)
		std::shared_ptr<const std::vector<std::pair<uint64_t, std::vector<float>>>> WeightValues;
	};

	// Renderer2D batch captured under Vulkan (vertices in world space, drawn by the next Render)
	struct Vulkan2DBatch {
		enum class Layer { Scene, Overlay };   // Scene: HDR, before bloom; Overlay: after tone mapping
		Layer DrawLayer = Layer::Overlay;
		glm::mat4 ViewProjection{ 1.0f };
		std::vector<uint8_t> Quads, Circles, Lines, Texts;   // QuadVertex / CircleVertex / LineVertex / TextVertex arrays
		uint32_t QuadCount = 0, CircleCount = 0, LineVertexCount = 0, TextCount = 0;   // TextCount: glyph quads
		std::vector<Ref<Texture2D>> Textures;          // quad and glyph TexIndex -> texture (null = white)
		float LineWidth = 1.0f;
		bool Additive = false;
		bool DepthTest = true;
		bool DepthWrite = true;
	};

	class VulkanSceneRenderer {
	public:
		static VulkanSceneRenderer& Get();

		// Records the scene into the current frame's command buffer
		void Render(Scene& scene, const VulkanRenderView& view);
		// Its GPU copy, before anybody draws it (a scene that loads in the background)
		void PrepareMesh(const Mesh& mesh);
		// It is not freed yet, nor what the rays need of it (when they are there)
		void KeepMesh(const Mesh& mesh);
		// The still meshes of an entity that rays will look for (none when nothing is traced), and what they need of one
		struct TracedMesh { const Mesh* Source; bool Glows; };
		std::vector<TracedMesh> TracedMeshes(Scene& scene, entt::entity entity);
		void PrepareTraced(const Mesh& mesh, bool glows);
		// ImGui texture ID of the last image rendered for a view (0 = none yet)
		uint32_t GetOutputTextureID(uint32_t viewID = 0) const;
		// Entity under the pick position of the editor view, a frame or two late (-1 = none)
		int GetPickedEntity() const { return m_PickedEntity; }
		// Entities found in the last PickRect of the editor view (once, a frame or two late)
		bool TakePickedRegion(std::vector<int>& entities) {
			if (!m_PickedRegionReady) return false;
			entities = std::move(m_PickedRegion);
			m_PickedRegionReady = false;
			return true;
		}

		// ---- Offscreen previews (material / mesh thumbnails, material editor, inspector) ----
		// Renders `scene` into a free preview slot of this frame (view.ViewID is ignored) and copies
		// the image into `target` (RGBA8, same GL row order as the viewport). False when every
		// slot of this frame is taken or no frame is being recorded: try again next frame.
		bool RenderPreview(Scene& scene, const VulkanRenderView& view, Texture2D& target);
		// Copy of the last image of a view (recorded in this frame's commands), e.g. to save it
		Ref<Texture2D> SnapshotOutput(uint32_t viewID);
		// What DLSS Frame Generation reads from a view's last Render (same frame): the image without
		// the UI, its depth and motion (null when the view has none yet). PathTraced: the motion
		// holds nothing (the camera's is rebuilt from the depth)
		struct FrameImages {
			const RHI::Vk::VulkanTexture2D* Color = nullptr;
			const RHI::Vk::VulkanTexture2D* Depth = nullptr;
			const RHI::Vk::VulkanTexture2D* Motion = nullptr;
			bool PathTraced = false;
		};
		FrameImages GetFrameImages(uint32_t viewID = 0) const;
		// RGBA8 pixels of `texture` (rows bottom-up), delivered once the GPU finished this frame
		static void ReadbackWhenReady(const Ref<Texture2D>& texture, std::function<void(std::vector<uint8_t>&&, uint32_t, uint32_t)> done);

		// ---- Material node previews ----
		// Draws `count` tiles of a preview graph (lnx_preview(target) from CompilePreviews) into an
		// RGBA8 atlas owned by the renderer for `owner` (cols tiles per row, `tile` pixels each, GL
		// row order). Returns the ImGui texture ID of the atlas (0 = failed).
		uint32_t RenderNodePreviews(const void* owner, const std::string& code, uint64_t codeHash, const std::vector<glm::vec4>& params,
			const std::vector<Ref<Texture2D>>& textures, uint32_t count, uint32_t cols, uint32_t tile);
		void ReleaseNodePreviews(const void* owner);
		// Pixels of the atlas of `owner` as drawn in this frame (see ReadbackWhenReady)
		bool ReadNodePreviews(const void* owner, std::function<void(std::vector<uint8_t>&&, uint32_t, uint32_t)> done);

		// ---- Renderer2D capture ----
		void Submit2D(Vulkan2DBatch&& batch);
		void Set2DLayer(Vulkan2DBatch::Layer layer) { m_2DLayer = layer; }
		Vulkan2DBatch::Layer Get2DLayer() const { return m_2DLayer; }
		void Clear2D();

		// GPU time of the path tracer passes (ms) and its rays (with CountRays)
		struct PathTimes {
			float Blas = 0, Tlas = 0, Trace = 0, Cache = 0, Caustics = 0, Temporal = 0, Atrous = 0, Resolve = 0;
			uint64_t RadianceRays = 0, ShadowRays = 0, SubsurfaceRays = 0, Callables = 0, Paths = 0, Bounces = 0, SavedRays = 0;
			float Probe[3] = {};             // traversal alone: camera, diffuse, shadow rays
			int Arm = 0;                     // 1 = with invocation reordering
			uint32_t Switches = 0, TlasSkipped = 0;
			float Stage[9] = {};             // split paths (VulkanPathTracer::Statistics::StageMs)
			uint32_t Batches = 0;
			float Filter[12] = {};           // VulkanPathTracer::Statistics::FilterMs
			uint32_t Ticks[96] = {};
			float MoreSamples = 0.0f;   // adaptive, per pixel
			float PathMB = 0.0f, VideoMB = 0.0f, BudgetMB = 0.0f;   // of the split paths, of the process, available to it
			float StructureMB = 0.0f; uint32_t Triangles = 0;        // bottom level structures; what the instances add up to, at their levels
		};
		struct Statistics {
			uint32_t DrawCalls = 0, ShadowDrawCalls = 0, Triangles = 0, Culled = 0, Meshes = 0, Lights = 0;
			uint32_t GraphDraws = 0, TransparentDraws = 0, Batches2D = 0;
			uint32_t Instances = 0, ShadowInstances = 0;   // meshes drawn by those calls (instancing: several per call)
			uint32_t FullTriangles = 0;   // what Triangles would be without levels of detail
			uint32_t Clusters = 0, ShadowClusters = 0, HiddenClusters = 0;   // of the large meshes: drawn, and left out behind something (a few frames ago)
			uint32_t ClusteredMeshes = 0;   // different meshes that have groups
			float CpuMs = 0.0f;
			float GpuMs = -1.0f;
			static constexpr uint32_t kPassGroups = 16;
			std::array<float, kPassGroups> PassMs{};   // GPU time of each group of passes (PassName)
			// Path traced view: samples accumulated, materials still compiling
			bool PathTraced = false;
			uint32_t PathSamples = 0, PathCompiling = 0;
			// Materials whose shader is left for the next frames (SetCompileBudget)
			uint32_t ShadersWaiting = 0;
			// Raster view that wants traced light probes while the path tracer still compiles
			bool ProbesStarting = false;
			PathTimes Path;
		};
		// Name of a group of passes of Statistics::PassMs
		static const char* PassName(uint32_t group);
		// Statistics of the editor view (view 0)
		const Statistics& GetStats() const { return m_Stats; }

		// Experiments (see RenderBenchmark)
		void ResetPathTracer();
		// See ScenePipelines::GraphBudgetMs: while something loads, not every material of the scene in one frame
		void SetCompileBudget(float milliseconds);
		void CapturePathTracer(const std::string& path);
		// HDR image of the next frame of the editor view (before bloom and tone mapping) to `path`: "PTIM",
		// width, height, RGBA half floats, like the path tracer's captures
		void CaptureView(const std::string& path) { m_CaptureView = path; }

	private:
		VulkanSceneRenderer() = default;
		int m_PickedEntity = -1;
		std::vector<int> m_PickedRegion;
		bool m_PickedRegionReady = false;
		Statistics m_Stats;
		std::string m_CaptureView;
		Vulkan2DBatch::Layer m_2DLayer = Vulkan2DBatch::Layer::Overlay;
		std::vector<Vulkan2DBatch> m_2DBatches;
	};

}
