#include "stpch.h"
#include "TraceStages.h"

#include "Renderer/Vulkan/PathTracer/Acceleration/SliverRefinement.h"
#include "Renderer/Vulkan/PathTracer/Core/RayTracingFunctions.h"
#include "Assets/Materials/MaterialGraphCompiler.h"
#include "Resources/Mesh/Mesh.h"
#include "Renderer/Vulkan/GpuVertex.h"
#include "Log/Log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace Lunex::PathTrace::Stages {

	namespace {

		// Triangles whose structures are built in a frame: while a scene comes in, and to change the level of what is already seen
		constexpr uint32_t kLoadTriangles = 4000000, kSwitchTriangles = 500000;

		// What every instance of a material has in common (thousands of objects share a few)
		struct MaterialFacts {
			uint32_t Tex[12] = {};
			int Group = 0;
			bool Known = false;        // its graph has a group: its shaders are there
			uint64_t State = 0;        // of what it adds to the image
		};
		struct MaterialKey {
			const MaterialGraph::CompiledGraph* Graph;   // null: classic
			uint32_t Index;                              // offset of the params, or the classic material
			bool operator==(const MaterialKey&) const = default;
		};
		constexpr uint32_t kDecalMask = 0x4;   // MASK_DECAL of lib/common.glsl
		struct MaterialKeyHash {
			size_t operator()(const MaterialKey& k) const { return (reinterpret_cast<size_t>(k.Graph) >> 4) * 0x9E3779B97F4A7C15ull ^ k.Index; }
		};

		MaterialFacts FactsOf(FrameContext& fc, const PathTraceItem& item, bool decal = false) {
			TracerState& r = fc.State;
			MaterialFacts facts;
			if (item.Graph) {
				const int group = r.Materials.GroupOf(r.Materials.MaterialKey(*item.Graph, decal));
				facts.Known = group >= 0;
				facts.Group = std::max(group, 0);
			}
			for (int t = 0; t < 12; t++) facts.Tex[t] = r.Textures.IndexOf(item.Textures[t], r.Tick);
			uint64_t state = Hash(Hash(Hash(kHashSeed, facts.Group), item.Material), facts.Tex);
			if (item.Graph && fc.In.GraphParamsData) {
				const size_t skip = item.Graph->UsesTime ? 0 : sizeof(glm::vec4);   // (the clock is the first one)
				if (item.ParamsSize > skip) state = Hash(state, fc.In.GraphParamsData + item.ParamsOffset + skip, item.ParamsSize - skip);
			}
			facts.State = state;
			return facts;
		}

		// Structure of a mesh that is not skinned and does not move, built from its refined triangles when that is worth it
		void BuildStill(VkCommandBuffer cmd, TracerState& r, const PathTracerConfig& cfg, const PathTraceItem& item, Blas& blas, VulkanPathTracer::Statistics& stats) {
			if (cfg.RefineSlivers && item.Source && !item.Voxels && !item.Source->IsStrands() && !item.Glows && !blas.Refined) {
				std::vector<Vertex> rv;
				std::vector<uint32_t> ri;
				if (RefineSlivers(*item.Source, rv, ri)) {
					const VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
					blas.Vertices = Upload(PackVertices(rv).data(), rv.size() * sizeof(GpuVertex), usage);
					blas.Indices = Upload(ri.data(), ri.size() * sizeof(uint32_t), usage);
					stats.RefinedTriangles += static_cast<uint32_t>((ri.size() - item.IndexCount) / 3);
					LNX_LOG_TRACE("Path tracer: {0} thin triangles of a mesh of {1} cut for the rays", (ri.size() - item.IndexCount) / 3, item.IndexCount / 3);
				}
				blas.Refined = true;
			}
			if (blas.Vertices.Handle) r.Structures.BuildMesh(cmd, blas, blas.Vertices.Handle, blas.Indices.Handle, static_cast<uint32_t>(blas.Vertices.Size / sizeof(GpuVertex)), static_cast<uint32_t>(blas.Indices.Size / 4), false, false);
			else r.Structures.BuildMesh(cmd, blas, item.Vertices, item.Indices, item.VertexCount, item.IndexCount, false, false);
		}

		// (what glows keeps its own triangles: they are numbered in its list of lights)
		uint64_t StructureKey(const PathTraceItem& item) { return item.Glows ? Hash(Hash(kHashSeed, item.MeshKey), 1u) : item.MeshKey; }

		// What is traced of an item: its structure and which triangles of the mesh it holds
		struct TracedMesh {
			Blas* Structure = nullptr;   // null: not there yet
			int Lod = -1;                // -1: the whole mesh
		};

		uint32_t TrianglesOf(const PathTraceItem& item, int lod) { return (lod < 0 ? item.IndexCount : item.Lods[lod].Count) / 3; }
		uint64_t LevelKey(const PathTraceItem& item, int lod) { return Hash(Hash(kHashSeed, item.MeshKey), 0x10D0u + static_cast<uint32_t>(lod)); }

		// The level the view asks for. While it is not built (it takes its turn), the nearest one that is
		TracedMesh LevelStructure(FrameContext& fc, const PathTraceItem& item, uint32_t& builtTriangles, std::vector<Blas*>& fresh) {
			TracerState& r = fc.State;
			const auto keyOf = [&](int lod) { return lod < 0 ? StructureKey(item) : LevelKey(item, lod); };
			const auto use = [&](Blas& blas, int lod) { blas.LastUsed = r.Tick; return TracedMesh{ &blas, lod }; };
			if (Blas* there = r.Structures.FindMeshBlas(keyOf(item.Lod)); there && there->AS) return use(*there, item.Lod);
			Blas* instead = nullptr;
			int insteadLod = -1;
			for (int away = 1; away <= item.LodCount && !instead; away++)
				for (const int lod : { item.Lod - away, item.Lod + away }) {   // (finer first)
					if (lod < -1 || lod >= item.LodCount) continue;
					Blas* near_ = r.Structures.FindMeshBlas(keyOf(lod));
					if (near_ && near_->AS) { instead = near_; insteadLod = lod; break; }
				}
			const uint32_t triangles = TrianglesOf(item, item.Lod);
			if (builtTriangles > 0 && builtTriangles + triangles > (instead ? kSwitchTriangles : kLoadTriangles)) return instead ? use(*instead, insteadLod) : TracedMesh{};
			builtTriangles += triangles;
			Blas& blas = r.Structures.MeshBlas(keyOf(item.Lod));
			blas.FirstUsed = r.Tick;
			blas.Mesh = item.Of;
			if (item.Lod < 0) BuildStill(fc.Cmd, r, fc.Cfg, item, blas, fc.Stats);
			else r.Structures.BuildMesh(fc.Cmd, blas, item.Vertices, item.LodIndices, item.VertexCount, item.Lods[item.Lod].Count, false, false, item.Lods[item.Lod].First);
			fresh.push_back(&blas);
			return use(blas, item.Lod);
		}

		// Structure of a mesh that is not skinned; null when it waits for a later frame (big scenes load over several)
		Blas* MeshStructure(FrameContext& fc, const PathTraceItem& item, bool micromap, uint32_t& builtTriangles, std::vector<Blas*>& fresh) {
			TracerState& r = fc.State;
			// Alpha that depends on the UV: structures of their own (mesh + material), with the opacity in them
			uint64_t key = StructureKey(item);
			if (micromap) {
				key = Hash(Hash(kHashSeed, item.MeshKey), item.Graph->CodeHash);
				if (fc.In.GraphParamsData && item.ParamsSize > sizeof(glm::vec4)) key = Hash(key, fc.In.GraphParamsData + item.ParamsOffset + sizeof(glm::vec4), item.ParamsSize - sizeof(glm::vec4));
				for (VulkanTexture2D* t : item.Textures) key = Hash(key, t ? t->GetContentSerial() : 0ull);
			}
			Blas* blas = &r.Structures.MeshBlas(key);
			blas->LastUsed = r.Tick;
			blas->Mesh = item.Of;
			if (blas->FirstUsed == 0) blas->FirstUsed = r.Tick;
			if (item.Dynamic) {
				if (!blas->AS || blas->Version != item.Version) {
					// (cloth: no skeleton to measure, built again once in a while)
					r.Structures.BuildMesh(fc.Cmd, *blas, item.Vertices, item.Indices, item.VertexCount, item.IndexCount, true, blas->AS != VK_NULL_HANDLE && blas->Updates < 240);
					blas->Version = item.Version;
				}
			}
			else if (!blas->AS) {
				if (builtTriangles > kLoadTriangles && !item.Voxels) return nullptr;   // (what they replace was there: few and small, never late)
				builtTriangles += item.IndexCount / 3;
				BuildStill(fc.Cmd, r, fc.Cfg, item, *blas, fc.Stats);
				fresh.push_back(blas);
			}
			return blas;
		}

		// Objects that may focus light: not sheets (windows, floors: straight shadows do better) nor what has a lamp inside
		void AddCaster(FrameContext& fc, SceneInstances& scene, const PathTraceItem& item, GPUInstance& g, bool skinned, uint64_t id) {
			glm::vec3 mn = item.Source->GetAABBMin(), mx = item.Source->GetAABBMax();
			const glm::vec3 size = (mx - mn) * glm::vec3(glm::length(glm::vec3(item.Model[0])), glm::length(glm::vec3(item.Model[1])), glm::length(glm::vec3(item.Model[2])));
			const float longest = std::max({ size.x, size.y, size.z }), thinnest = std::min({ size.x, size.y, size.z });
			if (!(longest > 1e-4f && thinnest > 0.04f * (size.x + size.y + size.z - longest - thinnest))) return;
			if (skinned) { const glm::vec3 grow = (mx - mn) * 0.25f; mn -= grow; mx += grow; }
			const LightRecord* lights = fc.LightRecords();
			for (uint32_t k = 0; lights && k < fc.In.PunctualCount; k++) {
				if (static_cast<int>(lights[k].DirType.w) == 0) continue;
				const glm::vec3 p = glm::vec3(g.ModelInv * glm::vec4(glm::vec3(lights[k].PosRange), 1.0f)), slack = (mx - mn) * 0.02f;
				if (glm::all(glm::greaterThan(p, mn - slack)) && glm::all(glm::lessThan(p, mx + slack))) return;   // a lamp
			}
			glm::vec3 wmn, wmx;
			Mesh::TransformAABB(item.Model, mn, mx, wmn, wmx);
			scene.Casters.push_back({ static_cast<int>(scene.Instances.size()), (wmn + wmx) * 0.5f, 0.5f * std::min(glm::length(wmx - wmn), glm::length(size)), fc.State.Caustics.SeenOf(id) });
			g.Pad += 2.0f;
		}

		// Emissive: triangles chosen by area
		void AddEmissive(FrameContext& fc, SceneInstances& scene, const PathTraceItem& item, GPUInstance& g) {
			const EmissiveMesh& e = fc.State.Emitters.Get(item.MeshKey, *item.Source, item.Emission.get(), fc.State.Tick);
			const float s = std::pow(std::abs(glm::determinant(glm::mat3(item.Model))), 2.0f / 3.0f);
			const float power = e.Area * std::max(s, 1e-8f) * item.Radiance;
			EmissiveLights& lights = scene.Emissive;
			if (power <= 0.0f || lights.Lights.size() >= 65536) return;
			g.Light = static_cast<int>(lights.Lights.size());
			g.Cdf = e.Cdf.Address;
			lights.Lights.push_back({ static_cast<int>(scene.Instances.size()), item.IndexCount / 3, 0.0f, 0.0f, item.Radiance, item.EmissionColor, item.UniformEmission ? 1.0f : 0.0f, 0u });
			const glm::vec3 lo = item.Source->GetAABBMin(), hi = item.Source->GetAABBMax();
			const glm::mat3 m3 = glm::mat3(item.Model);
			const glm::vec3 half = (hi - lo) * 0.5f;
			lights.Boxes.push_back({ glm::vec3(item.Model * glm::vec4((lo + hi) * 0.5f, 1.0f)), glm::abs(m3[0]) * half.x + glm::abs(m3[1]) * half.y + glm::abs(m3[2]) * half.z });
			lights.Power.push_back(power);
		}

		// Instance of the top level structure. Glass: opaque for the rays that look for surfaces (they never have to ask
		// its material whether they hit it), and a second time for shadow rays, that go through
		// (refractive objects whose light arrives as photons throw whole shadows: opaque for everybody)
		void AddTlasInstances(FrameContext& fc, SceneInstances& scene, const PathTraceItem& item, const GPUInstance& g, const Blas& blas, bool opaque) {
			VkAccelerationStructureInstanceKHR t{};
			const glm::mat4 rows = glm::transpose(item.Model);
			std::memcpy(&t.transform, &rows, sizeof(t.transform));
			t.instanceCustomIndex = static_cast<uint32_t>(scene.Instances.size()) & 0xFFFFFF;
			t.mask = 0x3;
			t.instanceShaderBindingTableRecordOffset = static_cast<uint32_t>(g.Group * 2) & 0xFFFFFF;
			t.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR |
				(opaque ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : blas.OmmState == 2 ? 0 : VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR);
			t.accelerationStructureReference = blas.Address;
			const bool glass = !opaque && item.Graph && g.Group && !item.Graph->UsesAlpha && item.Graph->Transmissive;
			if (glass && !item.Graph->Straight && (g.Pad > 1.5f || !fc.Cfg.TintedShadows))
				t.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR | VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
			else if (glass) {
				VkAccelerationStructureInstanceKHR seen = t;
				seen.mask = 0x1;
				seen.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR | VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR;
				scene.Tlas.push_back(seen);
				t.mask = 0x2;
			}
			scene.Tlas.push_back(t);
		}

		// Decals (material/decals.glsl): boxes that only who asks for them finds, after every instance that has a mesh
		void AddDecals(FrameContext& fc, SceneInstances& scene, VkDeviceAddress params, VkDeviceAddress nothing) {
			const std::vector<PathTraceDecal>& decals = *fc.In.Decals;
			const VkDeviceAddress box = fc.State.Structures.UnitBox(fc.Cmd).Address;
			for (const PathTraceDecal& decal : decals) {
				const MaterialFacts material = FactsOf(fc, decal.Look, true);
				if (decal.Look.Graph && !material.Known) continue;   // its shaders are still being made
				GPUInstance g{};
				g.Model = decal.World;
				g.ModelInv = glm::inverse(decal.World);
				g.PrevModel[0] = decal.Tint;
				g.PrevModel[1] = decal.Fade;
				g.PrevModel[2].x = decal.OnlyStill ? 1.0f : 0.0f;
				g.Vertices = g.Indices = g.PrevVertices = g.Cdf = nothing;
				g.Params = decal.Look.Graph ? params + decal.Look.ParamsOffset : 0;
				g.Material = decal.Look.Material;
				g.Entity = decal.Entity;
				g.Light = decal.Receiver;
				g.Group = material.Group;
				std::memcpy(g.Tex, material.Tex, sizeof(g.Tex));

				VkAccelerationStructureInstanceKHR t{};
				const glm::mat4 rows = glm::transpose(decal.World);
				std::memcpy(&t.transform, &rows, sizeof(t.transform));
				t.instanceCustomIndex = static_cast<uint32_t>(scene.Instances.size()) & 0xFFFFFF;
				t.mask = kDecalMask;
				t.accelerationStructureReference = box;
				scene.Tlas.push_back(t);
				scene.Instances.push_back(g);
				scene.Decals++;
				for (const glm::vec4& v : { decal.Tint, decal.Fade, glm::vec4(g.PrevModel[2].x, 0.0f, 0.0f, 0.0f) }) scene.State = Hash(scene.State, v);
				scene.State = Hash(Hash(Hash(scene.State, decal.World), decal.Receiver), material.State);
			}
		}

	}

	void PrepareStructure(VkCommandBuffer cmd, TracerState& r, const PathTracerConfig& cfg, const PathTraceItem& item, VulkanPathTracer::Statistics& stats) {
		if (item.Dynamic || item.Skinned || item.IndexCount < 3 || item.VertexCount < 3) return;
		Blas& blas = r.Structures.MeshBlas(StructureKey(item));
		blas.LastUsed = r.Tick;
		blas.Mesh = item.Of;
		if (blas.FirstUsed == 0) blas.FirstUsed = r.Tick;
		if (blas.AS) return;
		BuildStill(cmd, r, cfg, item, blas, stats);
		r.Structures.QueryCompactedSizes(cmd, { &blas });
		// The scratch memory is used again from its start by whoever builds next
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR,
			VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	}

	void KeepStructure(TracerState& r, uint64_t meshKey) {
		PathTraceItem item;
		item.MeshKey = meshKey;
		for (const bool glows : { false, true }) {
			item.Glows = glows;
			if (Blas* blas = r.Structures.FindMeshBlas(StructureKey(item))) blas->LastUsed = r.Tick;
		}
	}

	SceneInstances GatherInstances(FrameContext& fc, const std::vector<SkinnedMesh*>& itemSkin, const FramePlan& plan) {
		const PathTraceInput& in = fc.In;
		const PathTracerConfig& cfg = fc.Cfg;
		TracerState& r = fc.State;
		TraceView& v = fc.View;
		const std::vector<PathTraceItem>& items = *in.Items;
		SceneInstances scene;
		scene.Instances.reserve(items.size());
		scene.Tlas.reserve(items.size());
		scene.Ids.reserve(items.size());
		v.Models.BeginFrame();
		EnsureGpu(fc.Slot.GpuParams, std::max<size_t>(in.GraphParamsSize, 16));
		const VkDeviceAddress paramsAddress = fc.Slot.GpuParams.Address;
		const VkDeviceAddress zeroCdf = r.Environment.GetBuffer().Address;
		uint32_t builtTriangles = 0;
		std::unordered_map<uint64_t, uint32_t> repeats;
		std::unordered_map<MaterialKey, MaterialFacts, MaterialKeyHash> materials;
		std::unordered_map<VkBuffer, VkDeviceAddress> addresses;
		const auto address = [&](VkBuffer buffer) {
			const auto [it, first] = addresses.try_emplace(buffer, 0);
			if (first) it->second = AddressOf(buffer);
			return it->second;
		};
		uint64_t& state = scene.State;

		for (size_t i = 0; i < items.size(); i++) {
			const PathTraceItem& item = items[i];
			if (item.IndexCount < 3 || item.VertexCount < 3) continue;
			SkinnedMesh* skin = itemSkin[i];
			const bool micromap = !skin && cfg.OpacityMicromaps && Ext.CmdBuildMicromaps && item.Graph && item.Graph->AlphaByUV && !item.Voxels && !item.Graph->Transmissive && !item.Graph->UsesTime && item.Source && !item.Dynamic;
			TracedMesh traced{ skin ? &skin->Bvh : nullptr, skin ? skin->Lod : -1 };
			if (!skin && item.LodCount > 0 && !micromap) traced = LevelStructure(fc, item, builtTriangles, scene.Fresh);
			else if (!skin) traced.Structure = MeshStructure(fc, item, micromap, builtTriangles, scene.Fresh);
			Blas* blas = traced.Structure;
			if (!blas || !blas->AS) continue;
			scene.Triangles += TrianglesOf(item, traced.Lod);

			GPUInstance g{};
			g.Model = item.Model;
			g.ModelInv = glm::inverse(item.Model);
			const uint64_t idBase = (static_cast<uint64_t>(static_cast<uint32_t>(item.Entity)) << 32) ^ (static_cast<uint64_t>(item.SubKey) << 20) ^ item.Of;
			// (only the particles of a system repeat it)
			const uint64_t id = idBase * 31 + (item.SubKey >= kParticleSubKey ? repeats[idBase]++ : 0);
			g.Identity = static_cast<float>(1 + (Hash(kHashSeed, id) % 8000000ull));   // exact in a float
			const glm::mat4* previous = v.Models.Step(id, item.Model);
			g.PrevModel = previous ? *previous : item.Model;
			g.Vertices = skin ? skin->Vertices[skin->Current].Address : address(item.Vertices);
			if (blas->Vertices.Handle) g.Vertices = blas->Vertices.Address;
			g.PrevVertices = blas->Vertices.Handle ? g.Vertices : skin ? (skin->HasPrevious ? skin->Vertices[1 - skin->Current].Address : g.Vertices) : (item.PrevVertices ? address(item.PrevVertices) : g.Vertices);
			g.Indices = traced.Lod >= 0 ? address(item.LodIndices) + item.Lods[traced.Lod].First * sizeof(uint32_t)
				: blas->Indices.Handle ? blas->Indices.Address : address(item.Indices);
			g.Params = item.Graph ? paramsAddress + item.ParamsOffset : 0;
			g.Cdf = zeroCdf;
			g.Pad = item.Glows ? 1.0f : 0.0f;   // its light is not in the radiance cache
			g.Material = item.Material;
			g.Entity = item.Entity;
			g.Light = -1;
			const auto [made, firstUse] = materials.try_emplace(MaterialKey{ item.Graph, item.Graph ? item.ParamsOffset : static_cast<uint32_t>(item.Material) });
			if (firstUse) made->second = FactsOf(fc, item);
			const MaterialFacts& material = made->second;
			g.Group = material.Group;
			std::memcpy(g.Tex, material.Tex, sizeof(g.Tex));
			if (plan.Caustics && item.Source && r.Caustics.IsKnown(id)) AddCaster(fc, scene, item, g, skin != nullptr, id);
			bool opaque = !item.ClassicAlpha;
			if (material.Known) {
				opaque = !item.Graph->UsesAlpha && !item.Graph->Transmissive;
				// (a little later: materials are being edited, textures are still coming)
				if (micromap && blas->OmmState == 0 && !scene.Bake.Target && r.Tick - blas->FirstUsed > 10 && !blas->Vertices.Handle) {
					scene.Bake.Target = blas;
					scene.Bake.Item = &item;
					scene.Bake.Instance = static_cast<uint32_t>(scene.Instances.size());
				}
			}

			if (item.Voxels) opaque = !item.Graph || !item.Graph->Transmissive;

			state = Hash(state, item.Model);
			state = Hash(state, g.Pad);
			state = Hash(state, material.State);
			state = Hash(state, blas->Address);
			if (skin) state = Hash(state, skin->PoseHash);
			if (item.Dynamic) state = Hash(state, item.Version);

			if (item.Radiance > 0.0f && !item.Dynamic && item.Source) AddEmissive(fc, scene, item, g);
			AddTlasInstances(fc, scene, item, g, *blas, opaque);
			if (item.Moves) { g.Pad += 4.0f; state = Hash(state, 1); }   // (after what looks at it on this side)
			scene.Instances.push_back(g);
			scene.Ids.push_back(id);
		}
		if (in.Decals && !in.Decals->empty() && !scene.Tlas.empty()) AddDecals(fc, scene, paramsAddress, zeroCdf);
		return scene;
	}

}
