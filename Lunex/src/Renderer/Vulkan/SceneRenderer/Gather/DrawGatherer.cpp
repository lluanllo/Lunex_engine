#include "stpch.h"
#include "DrawGatherer.h"
#include "ParticleGatherer.h"

#include "Renderer/Vulkan/SceneRenderer/Resources/SceneResources.h"
#include "Renderer/Vulkan/SceneRenderer/PathTrace/PathTraceBridge.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Scene/DrawnMesh.h"
#include "Scene/Camera/CameraData.h"
#include "Scene/Systems/ParticleSystem.h"
#include "Resources/Mesh/Model.h"
#include "Renderer/Decals/DecalList.h"
#include "Renderer/Quality.h"
#include "Renderer/RenderOptions.h"
#include "Renderer/Shadows/ShadowLod.h"
#include "Renderer/Shadows/ShadowTileCache.h"
#include "Resources/Render/MaterialInstance.h"
#include "Graph/NodeGraph.h"
#include "Assets/Materials/MaterialEmission.h"

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene {

	namespace {
		// Whether the surface goes into the shadow maps as an opaque shape. Glass lets the light through
		// (tinted shadow), and blended surfaces (decals, fading layers) are laid over others: a solid
		// shadow of either darkens what they cover. Classic materials are opaque.
		bool CastsOpaqueShadow(const Ref<MaterialAsset>& asset) {
			const MaterialGraph::GraphRuntime* runtime = asset ? asset->GetGraphRuntime() : nullptr;
			if (!runtime || !runtime->GetCompiled().IsValid()) return true;
			const MaterialGraph::CompiledGraph& compiled = runtime->GetCompiled();
			return !compiled.CastsTintedShadow() && !(compiled.Blended && !compiled.Transmissive);
		}

		// Leaves, fences, what dissolves: the shadow has to look at the material
		bool MayHaveHoles(const Ref<MaterialAsset>& asset) {
			if (!asset) return false;
			const MaterialGraph::GraphRuntime* runtime = asset->UsesNodeGraph() ? asset->GetGraphRuntime() : nullptr;
			if (runtime && runtime->GetCompiled().IsValid()) return runtime->GetCompiled().UsesAlpha && !runtime->GetCompiled().Forward;
			return asset->HasAlbedoMap();
		}

		// (an image that is opaque is kept in a format without alpha: BlockCompression)
		bool HasAlpha(const VulkanTexture2D* texture) {
			if (!texture) return false;
			const RHI::TextureFormat f = texture->GetFormat();
			return f == RHI::TextureFormat::RGBA8 || f == RHI::TextureFormat::SRGBA8 || f == RHI::TextureFormat::BC3 || f == RHI::TextureFormat::BC3_SRGB ||
				f == RHI::TextureFormat::BC7 || f == RHI::TextureFormat::BC7_SRGB;
		}
	}

	DrawGatherer::DrawGatherer(SceneResources& resources, const VulkanRenderView& view, GatherTargets targets, SceneFrameData& data,
		VulkanSceneRenderer::Statistics& stats)
		: m_Resources(resources), m_View(view), m_Targets(targets), m_Data(data), m_Stats(stats), m_Time(MaterialGraph::GraphTime()) {
		m_Data.Materials.push_back({ glm::vec4(0.8f, 0.8f, 0.8f, 1.0f), glm::vec4(0, 0, 0, 1), glm::vec4(0.0f, 0.5f, 1.0f, 0.5f), {}, {}, glm::vec4(1, 1, 0, 0), glm::vec4(0, 0, 0, 1), glm::vec4(0.0f) });
		m_DefaultSet = m_Resources.MaterialSets.Get(nullptr, 0, true);
		const float detail = Quality::Get().Detail;
		m_PixelsPerUnit = std::abs(view.Projection[1][1]) * static_cast<float>(targets.RasterHeight) * 0.5f;
		m_ShownPixelsPerUnit = std::abs(view.Projection[1][1]) * static_cast<float>(std::max(targets.RasterHeight, view.Height)) * 0.5f;
		m_LodPixels = detail > 0.0f && targets.RasterHeight ? 1.0f / detail : 0.0f;
		// (see-through wires show what is hidden too, and previews are of one thing)
		m_Clusters = m_LodPixels > 0.0f && view.Wireframe != 2 && view.ViewID < kPreviewFirstView && m_Resources.Clusters.IsAvailable();
	}

	// Hair that moves has fewer hairs and wider ones, that cover the same: a pixel at least
	static constexpr float kLooseStrands = 2.5f;

	int8_t DrawGatherer::LodOf(const DrawItem& d) const {
		if (d.Mesh->Lods.Count == 0) return -1;
		// (orthographic: the same size at any distance)
		float distance = m_View.Projection[3][3] != 0.0f ? 1.0f : glm::length(d.BoundsCenter - m_View.CameraPosition) - d.BoundsRadius;
		// (a crowd: one level for all of them, that of half way to where they are born. The eye is often among them,
		// and what turns and flies hides twice the error)
		if (d.Crowd >= 0 && m_View.Projection[3][3] == 0.0f)
			distance = std::max(glm::length(glm::vec3(d.Model[3]) - m_View.CameraPosition), 0.5f);
		return static_cast<int8_t>(ChooseLod(d.Mesh->Lods.Level, d.Mesh->Lods.Count, ModelScale(d.Model), distance, m_PixelsPerUnit, m_LodPixels * (d.LooseStrands ? kLooseStrands : 1.0f)));
	}

	void DrawGatherer::NoteTextures(const Ref<MaterialAsset>& asset, const GPUMesh& g, const DrawItem& d, const glm::vec3& mn, const glm::vec3& mx) {
		if (!asset) return;
		// Pixels a repetition of the UV covers at the nearest point, seen from the front. (Rays and shadows look behind
		// the camera too: where it looks does not count)
		constexpr float kNearest = 0.25f;
		float pixels = std::numeric_limits<float>::max();
		if (g.UvSize > 0.0f && m_View.Projection[3][3] == 0.0f) {
			const glm::vec3 nearest = glm::clamp(m_View.CameraPosition, mn, mx);
			pixels = g.UvSize * ModelScale(d.Model) * m_ShownPixelsPerUnit / std::max(glm::length(nearest - m_View.CameraPosition), kNearest);
		}
		const auto note = [&](const Ref<Texture2D>& texture) { if (texture) texture->NotePixels(pixels); };
		if (asset->UsesNodeGraph()) {
			if (const MaterialGraph::GraphRuntime* runtime = asset->GetGraphRuntime()) for (const Ref<Texture2D>& texture : runtime->GetTextures()) note(texture);
			return;
		}
		for (const Ref<Texture2D>& texture : { asset->GetAlbedoMap(), asset->GetNormalMap(), asset->GetMetallicMap(), asset->GetRoughnessMap(), asset->GetAOMap(), asset->GetEmissionMap() }) note(texture);
	}

	bool DrawGatherer::DrawsClusters(const GPUMesh& g) const {
		const ScenePipelines& pipes = m_Resources.Pipelines;
		if (!m_Clusters || !g.Runs) return false;
		return g.BrickAddress ? RenderOptions::Get().VoxelFoliage && pipes.ShadowVoxelPipe && pipes.ShadowVoxelLocalPipe : RenderOptions::Get().VirtualGeometry;
	}

	bool DrawGatherer::WantsCasters() const {
		return m_Targets.Raster && (m_Data.SunIndex >= 0 || !m_Data.LocalCandidates.empty()) && m_View.Shadows;
	}

	GraphBinding DrawGatherer::BindGraph(const Ref<MaterialAsset>& asset, const MaterialInstance* instance, bool skinned) {
		if (!asset || (instance && !instance->GetGraphParameters().empty())) return MakeGraphBinding(asset, instance, skinned);
		auto& made = m_GraphBindings[skinned ? 1 : 0];
		auto it = made.find(asset.get());
		if (it == made.end()) it = made.emplace(asset.get(), MakeGraphBinding(asset, nullptr, skinned)).first;
		return it->second;
	}

	GraphBinding DrawGatherer::MakeGraphBinding(const Ref<MaterialAsset>& asset, const MaterialInstance* instance, bool skinned) {
		GraphBinding gb;
		MaterialGraph::GraphRuntime* runtime = asset ? asset->GetGraphRuntime() : nullptr;
		if (!runtime || !runtime->GetCompiled().IsValid() || !asset->GetNodeGraph()) return gb;
		gb.Forward = runtime->IsForward();
		if (m_Targets.Raster) {
			// (both lists see the same material: none until its raster pipeline is built)
			const GraphPipeline& gp = m_Resources.Pipelines.GetGraph(runtime->GetCompiled(), gb.Forward, skinned);
			gb.Pipeline = gp.Pipeline;
			gb.BackFaces = gp.BackFaces;
			if (!gb.Pipeline) return gb;
			if (!gb.Forward) gb.Opaque = &runtime->GetCompiled();
			if (runtime->GetCompiled().UsesAlpha && !gb.Forward) gb.Cut = &runtime->GetCompiled();
		}
		const auto* overrides = instance ? &instance->GetGraphParameters() : nullptr;
		if (m_Targets.Traced) {
			gb.Compiled = &runtime->GetCompiled();
			// Emission that follows masks or images: its bake chooses the triangles that are sampled as lights
			bool exact = true;
			if (gb.Compiled->Emissive) MaterialGraph::EvaluateEmission(*asset->GetNodeGraph(), overrides, exact);
			if (!exact) gb.Emission = MaterialEmission::Get(asset, overrides);
		}
		BindGraphInputs(gb, asset, instance);
		return gb;
	}

	void DrawGatherer::BindGraphInputs(GraphBinding& gb, const Ref<MaterialAsset>& asset, const MaterialInstance* instance) {
		asset->GetGraphRuntime()->GatherData(*asset->GetNodeGraph(), instance ? &instance->GetGraphParameters() : nullptr, m_ParamScratch, m_TexScratch);
		m_ParamScratch[0].x = m_Time;
		VulkanTexture2D* tex[MaterialGraph::kMaxGraphTextures] = {};
		for (size_t i = 0; i < m_TexScratch.size() && i < MaterialGraph::kMaxGraphTextures; i++) tex[i] = ToVulkan(m_TexScratch[i]);
		// The same values, pipeline and images as an earlier draw: its params again
		const size_t paramBytes = m_ParamScratch.size() * sizeof(glm::vec4);
		m_Key.assign(reinterpret_cast<const char*>(m_ParamScratch.data()), paramBytes);
		m_Key.append(reinterpret_cast<const char*>(&gb.Pipeline), sizeof(gb.Pipeline));
		m_Key.append(reinterpret_cast<const char*>(tex), sizeof(tex));
		const auto [entry, added] = m_GraphOffsets.try_emplace(m_Key, 0u);
		if (added) {
			std::vector<uint8_t>& params = m_Data.GraphParams;
			const VkDeviceSize align = m_Resources.StorageAlign;
			const size_t aligned = (params.size() + align - 1) / align * align;
			params.resize(aligned + paramBytes);
			std::memcpy(params.data() + aligned, m_ParamScratch.data(), paramBytes);
			entry->second = static_cast<uint32_t>(aligned);
		}
		gb.ParamsOffset = entry->second;
		gb.ParamsSize = static_cast<uint32_t>(paramBytes);
		if (m_Targets.Traced)
			for (int i = 0; i < MaterialGraph::kMaxGraphTextures; i++) gb.Tex[i] = tex[i];
		if (m_Targets.Raster) gb.Textures = m_Resources.MaterialSets.Get(tex, MaterialGraph::kMaxGraphTextures, false);
	}

	int DrawGatherer::AddClassicMaterial(const MaterialAsset::MaterialUniformData& u, const Ref<MaterialAsset>& asset, VkDescriptorSet& set) {
		GPUMaterial gm{};
		set = PackClassicMaterial(gm, u, asset, m_Resources.MaterialSets, m_ClassicScratch);
		// (every field of GPUMaterial is written and it has no padding: its bytes are its content)
		m_Key.assign(reinterpret_cast<const char*>(&gm), sizeof(gm));
		m_Key.append(reinterpret_cast<const char*>(&set), sizeof(set));
		const auto [entry, added] = m_ClassicIndex.try_emplace(m_Key, static_cast<int>(m_Data.Materials.size()));
		if (added) {
			if (m_Targets.Traced) m_ClassicTextures[entry->second].assign(m_ClassicScratch, m_ClassicScratch + 7);
			if (HasAlpha(m_ClassicScratch[0])) m_ClassicHoles.insert(entry->second);
			m_Data.Materials.push_back(gm);
		}
		return entry->second;
	}

	DrawGatherer::ClassicBinding DrawGatherer::BindClassic(const MaterialInstance& instance) {
		const Ref<MaterialAsset> asset = instance.GetBaseAsset();
		const bool shared = asset && !instance.HasLocalOverrides();
		if (shared) if (const auto it = m_ClassicBindings.find(asset.get()); it != m_ClassicBindings.end()) return it->second;
		ClassicBinding made;
		const MaterialAsset::MaterialUniformData u = instance.GetUniformData();
		made.Material = AddClassicMaterial(u, asset, made.Textures);
		if (!asset || !asset->UsesNodeGraph()) made.Emission = ClassicEmission(asset, u);
		if (shared) m_ClassicBindings.emplace(asset.get(), made);
		return made;
	}

	std::shared_ptr<const EmissionMap> DrawGatherer::ClassicEmission(const Ref<MaterialAsset>& asset, const MaterialAsset::MaterialUniformData& u) const {
		if (!m_Targets.Traced || !asset || !asset->HasEmissionMap() || u.EmissionIntensity <= 0.0f) return nullptr;
		return MaterialEmission::ImageMap(asset->GetEmissionPath(), u.EmissionColor * u.EmissionIntensity, u.UVTilingOffset);
	}

	void DrawGatherer::AddTraced(const Mesh& mesh, const GPUMesh& g, const DrawItem& d, uint32_t subKey, uint32_t boneCount, const GraphBinding& gb, int material) {
		auto it = m_ClassicTextures.find(material);
		// Foliage that is far: its voxels, when they are less work than its levels
		const RayVoxels::Made* voxels = nullptr;
		if (const RenderOptions& options = RenderOptions::Get(); g.Rays && options.VirtualGeometry && options.VoxelFoliage && !d.Skinned) {
			const float distance = m_View.Projection[3][3] != 0.0f ? 1.0f : glm::length(d.BoundsCenter - m_View.CameraPosition) - d.BoundsRadius;
			const bool holes = gb.Compiled && gb.Compiled->AlphaByUV;   // (each hit of those asks the material; and they have no levels)
			const size_t most = holes ? size_t{ g.IndexCount } / 3 * 6 : (d.Lod >= 0 ? g.Lods.Level[d.Lod].Count : g.IndexCount) / 3;
			voxels = m_Resources.Meshes.RayLevel(g, ModelScale(d.Model), distance, m_PixelsPerUnit, m_LodPixels * options.VoxelError, most);
		}
		m_Data.Traced.push_back(MakeTraceItem(mesh, g, d, subKey, boneCount, gb, material, m_Data, it != m_ClassicTextures.end() ? &it->second : nullptr, voxels));
	}

	void DrawGatherer::AddCasterWithHoles(DrawItem d, const GraphBinding& gb) {
		CutPipeline cut;
		uint64_t version = ShadowTileCache::kSeed;
		if (gb.Cut) {
			cut = m_Resources.Pipelines.GetGraphCut(*gb.Cut, d.Skinned);
			d.Textures = gb.Textures;
			d.ParamsOffset = gb.ParamsOffset;
			// (the first one is the time: only what looks at it changes every frame)
			const uint32_t skip = gb.Cut->UsesTime ? 0u : static_cast<uint32_t>(sizeof(glm::vec4));
			version = ShadowTileCache::MixBytes(version, m_Data.GraphParams.data() + gb.ParamsOffset + skip, gb.ParamsSize - skip);
		}
		else if (!gb.Pipeline && !gb.Compiled && m_ClassicHoles.count(d.Material)) {
			cut = m_Resources.Pipelines.ShadowCut[d.Skinned ? 1 : 0];
			version = ShadowTileCache::MixBytes(version, &m_Data.Materials[d.Material], sizeof(GPUMaterial));
		}
		if (cut.Sun && cut.Local) {
			d.CutSun = cut.Sun;
			d.CutLocal = cut.Local;
			d.CutVersion = ShadowTileCache::Mix(version, reinterpret_cast<uint64_t>(d.Textures));
		}
		m_Data.Casters.push_back(d);
	}

	void DrawGatherer::AddRasterDraw(DrawItem d, const GraphBinding& gb, bool countGraphDraw) {
		if (gb.Pipeline) {
			d.Pipeline = gb.Pipeline;
			d.BackFaces = gb.BackFaces;
			d.Textures = gb.Textures;
			d.ParamsOffset = gb.ParamsOffset;
			if (countGraphDraw) m_Stats.GraphDraws++;
		}
		if (d.Clusters && d.Mesh->BrickAddress && !(gb.Pipeline && gb.Forward)) {   // (until its pipeline is ready, one of its levels)
			d.Voxels = gb.Opaque ? m_Resources.Pipelines.GetGraphVoxels(*gb.Opaque) : m_Resources.Pipelines.VoxelPipe;
			if (!d.Voxels) { d.Clusters = false; d.Lod = LodOf(d); }
		}
		if (gb.Pipeline && gb.Forward) {
			d.Distance = glm::length(d.BoundsCenter - m_View.CameraPosition);
			m_Data.Transparent.push_back(d);
		}
		else m_Data.Draws.push_back(d);
	}

	void DrawGatherer::GatherMeshes(Scene& scene, const ViewFrustum& frustum) {
		for (auto e : scene.GetAllEntitiesWith<TransformComponent, MeshComponent>()) GatherMesh(scene, e, frustum);
	}

	void DrawGatherer::GatherMesh(Scene& scene, entt::entity e, const ViewFrustum& frustum) {
		const uint64_t frame = m_Resources.FrameCounter;
		Entity entity{ e, &scene };
		auto& mc = entity.GetComponent<MeshComponent>();
		if (!mc.MeshModel || scene.IsHidden(e)) return;
		const DrawnMesh drawn = DrawnMeshOf(scene, entity);
		const glm::mat4& world = drawn.World;
		int boneOffset = 0;
		uint32_t boneCount = 0;
		bool hasBones = false;
		if (drawn.Palette) {
			boneOffset = static_cast<int>(m_Data.Bones.size());
			m_Data.Bones.insert(m_Data.Bones.end(), drawn.Palette->begin(), drawn.Palette->end());
			boneCount = drawn.Bones;
			hasBones = true;
		}

		// (rays see still plants while the scene is edited: the picture could never settle)
		int wind = -1;
		if (mc.Wind && !hasBones && (m_Targets.Raster || (RenderOptions::Get().TracedWind && scene.GetMode() != SceneMode::Edit))) {
			if (mc.Wind.get() != m_LastWind) {   // (without force fields all the plants have the same)
				m_LastWind = mc.Wind.get();
				m_WindAt = static_cast<int>(m_Data.Bones.size());
				m_Data.Bones.insert(m_Data.Bones.end(), mc.Wind->begin(), mc.Wind->end());
			}
			wind = m_WindAt;
		}

		// Entity material (or per-submesh imported materials while the default one is assigned)
		MaterialComponent* matComp = entity.HasComponent<MaterialComponent>() ? &entity.GetComponent<MaterialComponent>() : nullptr;
		const bool perSubmesh = mc.DrawsSubmeshMaterials(matComp && !matComp->IsDefaultMaterial());
		int entityMaterial = 0;
		VkDescriptorSet entitySet = m_DefaultSet;
		Ref<MaterialAsset> entityAsset;
		std::shared_ptr<const EmissionMap> entityEmission;   // classic material that glows by an image
		if (matComp && matComp->Instance) {   // (also with materials by submesh: the ones that have none use it)
			entityAsset = matComp->Instance->GetBaseAsset();
			const ClassicBinding classic = BindClassic(*matComp->Instance);
			entityMaterial = classic.Material;
			entitySet = classic.Textures;
			entityEmission = classic.Emission;
		}
		GraphBinding entityGraph[2];   // static / skinned
		const bool entityCasts = CastsOpaqueShadow(entityAsset), entityHoles = MayHaveHoles(entityAsset);

		const auto& meshes = drawn.Shown->GetMeshes();
		for (size_t i = 0; i < meshes.size(); i++) {
			const Ref<Mesh>& mesh = meshes[i];
			const GPUMesh* g = m_Resources.Meshes.Get(*mesh, frame);
			if (!g) continue;
			DrawItem d;
			d.Mesh = g;
			d.Model = world;
			d.Entity = static_cast<int>(e);
			d.Skinned = hasBones && mesh->IsSkinned() && g->Bones.Handle;
			d.BoneOffset = boneOffset;
			d.PrevBones = mesh->Sways() ? wind : -1;
			d.BoneCount = d.Skinned ? boneCount : 0;
			d.Clusters = DrawsClusters(*g) && !d.Skinned;
			glm::vec3 mn, mx;
			Mesh::TransformAABB(world, mesh->GetAABBMin(), mesh->GetAABBMax(), mn, mx);
			d.LooseStrands = drawn.Pieces && mesh->IsStrands();
			d.BoundsAtRest = d.Skinned && !drawn.Pieces;
			if (drawn.Pieces) { mn = drawn.Pieces->Min; mx = drawn.Pieces->Max; d.PoseVersion = drawn.Pieces->Version; }
			d.BoundsCenter = (mn + mx) * 0.5f;
			d.BoundsRadius = glm::length(mx - mn) * 0.5f;
			// Off-screen meshes still cast shadows into the view (each submesh by its own material)
			const Ref<MaterialAsset> sub = perSubmesh ? mc.GetSubmeshMaterial(static_cast<uint32_t>(i)) : nullptr;
			NoteTextures(sub ? sub : entityAsset, *g, d, mn, mx);
			const bool casts = WantsCasters() && (sub ? CastsOpaqueShadow(sub) : entityCasts);
			const bool visible = (mesh->IsSkinned() && !drawn.Pieces) || frustum.IntersectsAABB(mn, mx);
			const bool holes = casts && (sub ? MayHaveHoles(sub) : entityHoles);
			if (casts && !holes) m_Data.Casters.push_back(d);
			if (!m_Targets.Traced && !visible && !holes) { m_Stats.Culled++; continue; }
			d.Material = entityMaterial;
			d.Textures = entitySet;
			GraphBinding gb;
			if (sub) {
				gb = BindGraph(sub, nullptr, d.Skinned);
				if (!gb.Pipeline && !gb.Compiled) {
					const MaterialAsset::MaterialUniformData u = sub->GetUniformData();
					d.Material = AddClassicMaterial(u, sub, d.Textures);
					gb.Emission = ClassicEmission(sub, u);
				}
			}
			else if (entityAsset && entityAsset->UsesNodeGraph()) {
				GraphBinding& cached = entityGraph[d.Skinned ? 1 : 0];
				if (!cached.Pipeline && !cached.Compiled) cached = BindGraph(entityAsset, matComp->Instance.get(), d.Skinned);
				gb = cached;
			}
			else gb.Emission = entityEmission;
			if (holes) AddCasterWithHoles(d, gb);
			// (rays also find what the camera does not see)
			d.Lod = LodOf(d);
			if (m_Targets.Traced) AddTraced(*mesh, *g, d, static_cast<uint32_t>(i), boneCount, gb, d.Material);
			if (!visible) { m_Stats.Culled++; continue; }
			if (m_Targets.Raster) AddRasterDraw(d, gb, true);
			else m_Data.Draws.push_back(d);   // path traced: for the overlays
		}
	}

	// How big its images are seen: their streaming
	void DrawGatherer::NoteDecalPixels(const DecalDraw& decal) const {
		const Ref<MaterialAsset> asset = decal.Material ? decal.Material->GetBaseAsset() : nullptr;
		if (!asset) return;
		const float size = std::max(glm::length(glm::vec3(decal.World[0])), glm::length(glm::vec3(decal.World[2])));
		const float away = std::max(glm::length(glm::vec3(decal.World[3]) - m_View.CameraPosition) - 0.5f * size, 0.25f);
		const float pixels = m_View.Projection[3][3] == 0.0f ? size * m_ShownPixelsPerUnit / away : std::numeric_limits<float>::max();
		if (asset->UsesNodeGraph() && asset->GetNodeGraph() && asset->GetGraphRuntime()) {
			for (const Ref<Texture2D>& texture : asset->GetGraphRuntime()->GetTextures()) if (texture) texture->NotePixels(pixels);
			return;
		}
		for (const Ref<Texture2D>& texture : { asset->GetAlbedoMap(), asset->GetNormalMap(), asset->GetMetallicMap(), asset->GetRoughnessMap(), asset->GetAOMap(), asset->GetEmissionMap() })
			if (texture) texture->NotePixels(pixels);
	}

	void DrawGatherer::GatherDecals(Scene& scene, const ViewFrustum& frustum) {
		if (m_View.ViewID >= kPreviewFirstView) return;
		bool onlyStill = false;
		// (rays find those that are not in view too)
		for (const DecalDraw& decal : DecalList::Gather(scene, m_View.CameraPosition, m_Targets.Traced ? nullptr : &frustum)) {
			DecalItem item;
			const MaterialGraph::CompiledGraph* compiled = nullptr;
			int material = 0;
			GraphBinding gb;
			item.Textures = m_DefaultSet;
			const Ref<MaterialAsset> asset = decal.Material ? decal.Material->GetBaseAsset() : nullptr;
			const MaterialGraph::GraphRuntime* runtime = asset && asset->UsesNodeGraph() && asset->GetNodeGraph() ? asset->GetGraphRuntime() : nullptr;
			if (runtime && runtime->GetCompiled().IsValid()) {
				compiled = &runtime->GetCompiled();
				gb.Compiled = compiled;
				BindGraphInputs(gb, asset, decal.Material.get());
				item.Textures = gb.Textures;
				item.ParamsOffset = gb.ParamsOffset;
			}
			else if (decal.Material) {
				const ClassicBinding classic = BindClassic(*decal.Material);
				material = classic.Material;
				item.Textures = classic.Textures;
			}
			const int channels = (decal.Color ? 1 : 0) | (decal.Normal ? 2 : 0) | (decal.Surface ? 4 : 0);
			const glm::vec4 fade(decal.FadeAngle, decal.MaxAngle, decal.SoftDepth, static_cast<float>(channels));
			onlyStill |= decal.OnlyStill;
			if (m_Targets.Traced) {
				PathTraceDecal& traced = m_Data.TracedDecals.emplace_back();
				const auto images = m_ClassicTextures.find(material);
				SetTraceMaterial(traced.Look, gb, material, images != m_ClassicTextures.end() ? &images->second : nullptr);
				traced.World = decal.World;
				traced.Tint = decal.Tint;
				traced.Fade = fade;
				traced.Entity = decal.Entity;
				traced.Receiver = decal.Receiver;
				traced.OnlyStill = decal.OnlyStill;
			}
			NoteDecalPixels(decal);
			if (!m_Targets.Raster) continue;
			const DecalPipeline& pipeline = m_Resources.Pipelines.GetDecal(compiled, channels);
			if (!pipeline.Cover) continue;
			item.Cover = pipeline.Cover;
			item.Add = pipeline.Add;
			item.Data = { decal.World, glm::inverse(decal.World), decal.Tint, fade,
				glm::ivec4(decal.Entity, decal.Receiver, material, decal.OnlyStill ? 1 : 0) };
			m_Data.Decals.push_back(item);
		}
		if (!onlyStill) return;
		int known = -1;
		bool moves = false;
		for (PathTraceItem& item : m_Data.Traced) {
			if (item.Entity != known) {
				known = item.Entity;
				moves = known >= 0 && DecalList::MovesAround(scene, static_cast<entt::entity>(known));
			}
			item.Moves = moves;
		}
		if (!m_Targets.Raster) return;
		int last = -1;
		for (const DrawItem& d : m_Data.Draws) {
			if (d.Entity < 0 || d.Entity == last) continue;
			last = d.Entity;
			if (!DecalList::MovesAround(scene, static_cast<entt::entity>(d.Entity))) continue;
			const uint32_t index = static_cast<uint32_t>(d.Entity) & 0xFFFFFu;
			if (m_Data.DecalMovers.size() <= index / 32) m_Data.DecalMovers.resize(index / 32 + 1, 0u);
			m_Data.DecalMovers[index / 32] |= 1u << (index % 32);
		}
	}

	// Mesh particles: one draw per particle, material of the system or the default one
	void DrawGatherer::GatherMeshParticles(Scene& scene, const ViewFrustum& frustum) {
		const uint64_t frame = m_Resources.FrameCounter;
		std::unordered_map<const MaterialInstance*, std::pair<int, VkDescriptorSet>> classic;
		std::unordered_map<const MaterialInstance*, GraphBinding> graph;
		// `crowd`: the many particles of a GPU emitter in one draw (their sphere is `around`), or -1: one of the CPU's
		const auto add = [&](const glm::mat4& world, const Ref<Model>& model, const Ref<MaterialInstance>& inst, int entityID, int crowd, const glm::vec4& around) {
			const Ref<MaterialAsset> asset = inst ? inst->GetBaseAsset() : nullptr;
			GraphBinding gb;
			int material = 0;
			VkDescriptorSet set = m_DefaultSet;
			if (asset && asset->UsesNodeGraph()) {
				auto it = graph.find(inst.get());
				if (it == graph.end()) it = graph.emplace(inst.get(), BindGraph(asset, inst.get(), false)).first;
				gb = it->second;
			}
			if (!gb.Pipeline && !gb.Compiled && inst) {
				auto it = classic.find(inst.get());
				if (it == classic.end()) {
					VkDescriptorSet s = VK_NULL_HANDLE;
					const int index = AddClassicMaterial(inst->GetUniformData(), asset, s);
					it = classic.emplace(inst.get(), std::make_pair(index, s)).first;
				}
				material = it->second.first;
				set = it->second.second;
			}
			for (const auto& mesh : model->GetMeshes()) {
				const GPUMesh* g = m_Resources.Meshes.Get(*mesh, frame);
				if (!g) continue;
				glm::vec3 mn, mx;
				Mesh::TransformAABB(world, mesh->GetAABBMin(), mesh->GetAABBMax(), mn, mx);
				DrawItem d;
				d.Mesh = g;
				d.Model = world;
				d.Entity = entityID;
				d.TrackMotion = false;
				d.Clusters = DrawsClusters(*g) && crowd < 0;
				if (crowd >= 0) {
					const float reach = around.w + glm::length(mx - mn);
					mn = glm::vec3(around) - reach;
					mx = glm::vec3(around) + reach;
				}
				d.Crowd = crowd;
				d.BoundsCenter = (mn + mx) * 0.5f;
				d.BoundsRadius = crowd >= 0 ? (mx.x - mn.x) * 0.5f : glm::length(mx - mn) * 0.5f;
				if (m_Targets.Traced && crowd < 0) AddTraced(*mesh, *g, d, kParticleSubKey + static_cast<uint32_t>(&mesh - model->GetMeshes().data()), 0, gb, material);
				if (WantsCasters() && CastsOpaqueShadow(asset)) {
					if (MayHaveHoles(asset)) { DrawItem caster = d; caster.Material = material; caster.Textures = set; AddCasterWithHoles(caster, gb); }
					else m_Data.Casters.push_back(d);
				}
				if (!frustum.IntersectsAABB(mn, mx)) { m_Stats.Culled++; continue; }
				if (!m_Targets.Raster) { m_Data.Draws.push_back(d); continue; }   // path traced: for the overlays
				d.Material = material;
				d.Textures = set;
				d.Lod = LodOf(d);
				AddRasterDraw(d, gb, false);
			}
		};
		ParticleSystem::ForEachMeshParticle(&scene, [&](const glm::mat4& world, const Ref<Model>& model, const Ref<MaterialInstance>& inst, int entityID) {
			add(world, model, inst, entityID, -1, {});
		});
		if (!m_Targets.Raster || m_View.ViewID >= kPreviewFirstView) return;
		using PSC = ParticleSystemComponent;
		ParticleSystem::ForEachEmitter(scene, [&](entt::entity e, PSC& ps) {
			if (ps.Mode != PSC::RenderMode::Mesh || !ps.UsesGpu() || !ps.RuntimeMesh || scene.IsHidden(e)) return;
			const uint32_t count = std::min(m_Resources.Particles.GetLiving(ps.Gpu.Id).Count, static_cast<uint32_t>(PSC::kMaxGpuModels) - m_Data.CrowdInstances);
			if (count == 0) return;
			const glm::mat4 world = scene.GetWorldTransform(Entity{ e, &scene });
			// (as big as the biggest: for the levels of detail)
			const float size = std::max(ps.StartSize.x, ps.StartSize.y) * std::max(1.0f, ps.EndSizeScale) * (ps.WorldSpace ? 1.0f : ModelScale(world));
			m_Data.Crowds.push_back({ ps.Gpu.Id, m_Data.CrowdInstances, count });
			m_Data.CrowdInstances += count;
			add(glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(world[3])), glm::vec3(size)), ps.RuntimeMesh, ps.RuntimeMaterial, static_cast<int>(e),
				static_cast<int>(m_Data.Crowds.size()) - 1, glm::vec4(glm::vec3(world[3]), ParticleReach(ps, world)));
		});
	}

	void DrawGatherer::Sort() {
		std::sort(m_Data.Draws.begin(), m_Data.Draws.end(), [](const DrawItem& a, const DrawItem& b) {
			if (a.Pipeline != b.Pipeline) return a.Pipeline < b.Pipeline;
			if (a.Skinned != b.Skinned) return a.Skinned < b.Skinned;
			return a.Textures < b.Textures;
		});
		std::sort(m_Data.Transparent.begin(), m_Data.Transparent.end(), [](const DrawItem& a, const DrawItem& b) { return a.Distance > b.Distance; });
		std::sort(m_Data.Casters.begin(), m_Data.Casters.end(), [](const DrawItem& a, const DrawItem& b) { return a.Skinned < b.Skinned; });
	}

}
