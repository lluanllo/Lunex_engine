#include "stpch.h"
#include "TraceStages.h"

#include "Resources/Mesh/Mesh.h"
#include "Renderer/Vulkan/GpuVertex.h"
#include "Renderer/RenderOptions.h"

#include <algorithm>

namespace Lunex::PathTrace::Stages {

	namespace {

		constexpr uint32_t kFreshPlants = 600000;   // triangles that start to bend in one frame

		// The plants that bend in this frame: the nearest ones, until their triangles are the budget
		std::vector<bool> BentPlants(FrameContext& fc) {
			const std::vector<PathTraceItem>& items = *fc.In.Items;
			std::vector<bool> bent(items.size(), false);
			if (fc.In.View >= kMaxViews) return bent;   // (the light that the rasterizer traces: leaves that tremble change nothing in it)
			const float budget = RenderOptions::Get().TracedWindBudget * 1e6f;
			if (!fc.State.Pipelines.WindPipe || !fc.In.Bones || budget <= 0.0f) return bent;
			// (all the parts of a plant together, or its leaves would leave its branches)
			struct Plant { size_t First, End; float Distance, Cost; };
			std::vector<Plant> plants;
			for (size_t i = 0; i < items.size(); i++) {
				const PathTraceItem& item = items[i];
				if (item.Wind < 0 || item.Skinned || item.Dynamic || !item.Source || item.IndexCount < 3) continue;
				if (plants.empty() || items[plants.back().First].Entity != item.Entity) {
					const glm::vec3 middle = glm::vec3(item.Model * glm::vec4((item.Source->GetAABBMin() + item.Source->GetAABBMax()) * 0.5f, 1.0f));
					plants.push_back({ i, i, glm::length(middle - fc.In.CameraPosition), 0.0f });
				}
				plants.back().End = i + 1;
				// (its vertices are all bent, whatever its level)
				const int lod = item.LodCount > 0 ? item.Lod : -1;
				plants.back().Cost += static_cast<float>(std::max(item.VertexCount, (lod < 0 ? item.IndexCount : item.Lods[lod].Count) / 3));
			}
			std::sort(plants.begin(), plants.end(), [](const Plant& a, const Plant& b) { return a.Distance < b.Distance; });
			float spent = 0.0f;
			for (const Plant& plant : plants) {
				if (spent + plant.Cost > budget) continue;   // (one tree may be more than what is left: the grass behind it still moves)
				spent += plant.Cost;
				for (size_t i = plant.First; i < plant.End; i++) bent[i] = items[i].Wind >= 0;
			}
			return bent;
		}

		struct PendingSkin { SkinnedMesh* S; const PathTraceItem* Item; bool Update; };

		// How far from the pose it was built in: spread of the bones, next to the size of the mesh
		void AddTraversalDebt(SkinnedMesh& s, const PathTraceItem& item, const glm::mat4* bones) {
			const glm::vec3 center = (item.Source->GetAABBMin() + item.Source->GetAABBMax()) * 0.5f;
			const float radius = std::max(glm::length(item.Source->GetAABBMax() - item.Source->GetAABBMin()) * 0.5f, 1e-6f);
			if (s.Built.size() != item.BoneCount || s.Bvh.Updates == 0) {
				s.Built.resize(item.BoneCount);
				for (uint32_t b = 0; b < item.BoneCount; b++) s.Built[b] = glm::vec3(glm::inverse(bones[b]) * glm::vec4(center, 1.0f));
				s.Debt = 0.0f;
			}
			const glm::vec3 root = glm::vec3(bones[0] * glm::vec4(s.Built[0], 1.0f));
			float spread = 0.0f;
			for (uint32_t b = 0; b < item.BoneCount; b++) spread += glm::length(glm::vec3(bones[b] * glm::vec4(s.Built[b], 1.0f)) - root);
			s.Debt += kDebtPerFrame * std::min(spread / (static_cast<float>(item.BoneCount) * radius), 4.0f);
		}

		// Another level is a structure built again: finer at once, coarser when it has been enough for a while. True when it changes
		bool ChangeLevel(SkinnedMesh& s, const PathTraceItem& item) {
			constexpr uint32_t kFramesToCoarser = 20;
			const int wanted = item.LodCount > 0 ? item.Lod : -1;
			s.Waited = wanted > s.Lod ? s.Waited + 1 : 0;
			if (wanted == s.Lod || (wanted > s.Lod && s.Bvh.AS && s.Waited < kFramesToCoarser)) return false;
			s.Lod = wanted;
			s.Waited = 0;
			return true;
		}

		uint32_t LevelIndices(const PathTraceItem& item, int lod) { return lod < 0 ? item.IndexCount : item.Lods[lod].Count; }

		// Frames from one pose to the next. Its place is never late (the instance moves every frame), only the limbs
		uint32_t FramesPerPose(const PathTraceInput& in, const PathTraceItem& item) {
			if (!item.Source) return 1;
			const glm::vec3 low = item.Source->GetAABBMin(), high = item.Source->GetAABBMax();
			const float scale = std::max({ glm::length(glm::vec3(item.Model[0])), glm::length(glm::vec3(item.Model[1])), glm::length(glm::vec3(item.Model[2])) });
			const float radius = glm::length(high - low) * 0.5f * scale;
			const glm::vec3 center = glm::vec3(in.ViewMatrix * item.Model * glm::vec4((low + high) * 0.5f, 1.0f));
			const float distance = glm::length(center);
			if (in.Projection[3][3] != 0.0f || distance <= radius * 2.0f) return 1;   // orthographic, or right here
			const float size = radius * in.Projection[1][1] / distance;               // of half the picture
			// Out of the picture it is only seen in reflections and shadows
			const float depth = -center.z, wide = radius * 1.5f;
			const bool seen = depth > -radius && std::abs(center.x) * in.Projection[0][0] < depth + wide * (1.0f + in.Projection[0][0]) &&
				std::abs(center.y) * in.Projection[1][1] < depth + wide * (1.0f + in.Projection[1][1]);
			if (seen) return size > 0.12f ? 1 : size > 0.05f ? 2 : 3;
			return size > 0.25f ? 2 : 4;
		}

	}

	std::vector<SkinnedMesh*> SkinMeshes(FrameContext& fc) {
		const PathTraceInput& in = fc.In;
		const PathTracerConfig& cfg = fc.Cfg;
		TracerState& r = fc.State;
		const VkCommandBuffer cmd = fc.Cmd;
		auto& ctx = VulkanContext::Get();
		const std::vector<PathTraceItem>& items = *in.Items;
		const VkDeviceAddress bonesAddress = in.Bones ? AddressOf(in.Bones) : 0;
		VkPipeline bound = VK_NULL_HANDLE;
		const std::vector<bool> bent = BentPlants(fc);
		uint32_t freshTriangles = 0;

		// Skinning first: every pose is written before any structure is built
		std::vector<PendingSkin> skins;
		std::vector<SkinnedMesh*> itemSkin(items.size(), nullptr);
		for (size_t i = 0; i < items.size(); i++) {
			const PathTraceItem& item = items[i];
			if (!bonesAddress || (!bent[i] && (!item.Skinned || !item.Bones))) continue;
			const uint32_t boneOffset = bent[i] ? static_cast<uint32_t>(item.Wind) : item.BoneOffset, boneCount = bent[i] ? 1u : item.BoneCount;
			const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(item.Entity)) << 32) ^ (static_cast<uint64_t>(item.SubKey) * 0x9E3779B1u) ^ (item.MeshKey << 8);
			SkinnedMesh& s = r.Structures.Skin(key);
			// (plants start to move over some frames, still ones until then)
			if (bent[i] && !s.Bvh.AS) {
				if (freshTriangles > 0 && freshTriangles + item.IndexCount / 3 > kFreshPlants) continue;
				freshTriangles += item.IndexCount / 3;
			}
			itemSkin[i] = &s;
			s.Bvh.LastUsed = r.Tick;
			if (s.VertexCount != item.VertexCount || s.MeshKey != item.MeshKey) {
				r.Structures.DropBlas(s.Bvh);
				s.Bvh.LastUsed = r.Tick;
				for (Buf& b : s.Vertices) {
					Drop(b);
					b = MakeBuffer(static_cast<VkDeviceSize>(item.VertexCount) * sizeof(GpuVertex), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
						VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				}
				s.VertexCount = item.VertexCount;
				s.MeshKey = item.MeshKey;
				s.PoseHash = 0;
				s.Lod = -1;
				s.HasPrevious = false;
				s.LastFrame = 0;
			}
			if (s.LastFrame == ctx.GetFrameNumber()) continue;   // another view did it
			const bool bonesThere = in.BonesData && (boneOffset + boneCount) * sizeof(glm::mat4) <= in.BonesSize;
			const uint8_t* boneBytes = bonesThere ? static_cast<const uint8_t*>(in.BonesData) + boneOffset * sizeof(glm::mat4) : nullptr;
			uint64_t pose = 1;
			if (bonesThere) pose = Hash(pose, boneBytes, bent[i] ? sizeof(glm::vec4) : boneCount * sizeof(glm::mat4));
			const bool changed = pose != s.PoseHash, level = ChangeLevel(s, item);
			if (!changed && !level) { s.HasPrevious = false; continue; }   // nothing moved since the last frame
			// A pose that waits is still a change for the next frame. Each entity has its turn, all its parts together
			if (!level && cfg.SlowFarPoses && s.Bvh.AS != VK_NULL_HANDLE && (ctx.GetFrameNumber() + static_cast<uint64_t>(static_cast<uint32_t>(item.Entity))) % FramesPerPose(in, item) != 0) {
				s.HasPrevious = false;
				continue;
			}
			s.PoseHash = pose;
			s.LastFrame = ctx.GetFrameNumber();
			s.HasPrevious = s.Bvh.AS != VK_NULL_HANDLE;
			s.Current = 1 - s.Current;
			if (bound == VK_NULL_HANDLE) {
				// The buffers were read by the previous frame
				MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_MEMORY_READ_BIT,
					VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT);
			}
			if (const VkPipeline wanted = bent[i] ? r.Pipelines.WindPipe : r.Pipelines.SkinPipe; bound != wanted) {
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, wanted);
				bound = wanted;
			}
			if (bent[i]) {
				struct WindPush { VkDeviceAddress Src, Dst, Wind; uint32_t Count, Pad; glm::mat4 Model; } push{
					AddressOf(item.Vertices), s.Vertices[s.Current].Address, bonesAddress + boneOffset * sizeof(glm::mat4), item.VertexCount, 0, item.Model };
				static_assert(sizeof(push) == 96);
				vkCmdPushConstants(cmd, r.Pipelines.SkinLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
				vkCmdDispatch(cmd, (item.VertexCount + 63) / 64, 1, 1);
				skins.push_back({ &s, &item, s.Bvh.AS != VK_NULL_HANDLE && !level });
				continue;
			}
			struct SkinPush { VkDeviceAddress Src, Dst, BoneVertices, Bones; uint32_t Count, Pad; } push{
				AddressOf(item.Vertices), s.Vertices[s.Current].Address, AddressOf(item.Bones), bonesAddress + item.BoneOffset * sizeof(glm::mat4), item.VertexCount, 0 };
			vkCmdPushConstants(cmd, r.Pipelines.SkinLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 40, &push);
			vkCmdDispatch(cmd, (item.VertexCount + 63) / 64, 1, 1);
			if (cfg.RefitLimit < 0 && item.Source && bonesThere && item.BoneCount > 0)
				AddTraversalDebt(s, item, reinterpret_cast<const glm::mat4*>(boneBytes));
			skins.push_back({ &s, &item, s.Bvh.AS != VK_NULL_HANDLE && !level });
		}
		if (bound != VK_NULL_HANDLE)
			MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
				VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR | VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
		// Refits write structures the previous frame traced
		MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
			VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
			VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
		// One build per frame at most, the structure that owes most: no peaks
		if (cfg.RefitLimit < 0) {
			PendingSkin* worst = nullptr;
			float ratio = 1.0f;
			for (PendingSkin& p : skins) {
				const float cost = std::max(static_cast<float>(LevelIndices(*p.Item, p.S->Lod) / 3) * kBuildMsPerTriangle, 0.02f);
				if (p.Update && p.S->Debt / cost > ratio) { ratio = p.S->Debt / cost; worst = &p; }
			}
			if (worst) worst->Update = false;
		}
		else for (PendingSkin& p : skins) if (p.S->Bvh.Updates >= static_cast<uint32_t>(cfg.RefitLimit) && p.Item->Wind < 0) p.Update = false;
		for (const PendingSkin& p : skins) {
			if (!p.Update) fc.Stats.Rebuilds++;
			p.S->Bvh.LastUsed = r.Tick;
			const int lod = p.S->Lod;
			r.Structures.BuildMesh(cmd, p.S->Bvh, p.S->Vertices[p.S->Current].Handle, lod < 0 ? p.Item->Indices : p.Item->LodIndices, p.Item->VertexCount, LevelIndices(*p.Item, lod), true, p.Update,
				lod < 0 ? 0 : p.Item->Lods[lod].First);
		}
		return itemSkin;
	}

}
