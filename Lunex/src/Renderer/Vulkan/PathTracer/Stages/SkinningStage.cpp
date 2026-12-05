#include "stpch.h"
#include "TraceStages.h"

#include "Resources/Mesh/Mesh.h"

#include <algorithm>

namespace Lunex::PathTrace::Stages {

	namespace {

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

	}

	std::vector<SkinnedMesh*> SkinMeshes(FrameContext& fc) {
		const PathTraceInput& in = fc.In;
		const PathTracerConfig& cfg = fc.Cfg;
		TracerState& r = fc.State;
		const VkCommandBuffer cmd = fc.Cmd;
		auto& ctx = VulkanContext::Get();
		const std::vector<PathTraceItem>& items = *in.Items;
		const VkDeviceAddress bonesAddress = in.Bones ? AddressOf(in.Bones) : 0;
		bool skinned = false;

		// Skinning first: every pose is written before any structure is built
		std::vector<PendingSkin> skins;
		std::vector<SkinnedMesh*> itemSkin(items.size(), nullptr);
		for (size_t i = 0; i < items.size(); i++) {
			const PathTraceItem& item = items[i];
			if (!item.Skinned || !item.Bones || !bonesAddress) continue;
			const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(item.Entity)) << 32) ^ (static_cast<uint64_t>(item.SubKey) * 0x9E3779B1u) ^ (item.MeshKey << 8);
			SkinnedMesh& s = r.Structures.Skin(key);
			itemSkin[i] = &s;
			s.Bvh.LastUsed = r.Tick;
			if (s.VertexCount != item.VertexCount || s.MeshKey != item.MeshKey) {
				r.Structures.DropBlas(s.Bvh);
				s.Bvh.LastUsed = r.Tick;
				for (Buf& b : s.Vertices) {
					Drop(b);
					b = MakeBuffer(static_cast<VkDeviceSize>(item.VertexCount) * sizeof(Vertex), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
						VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
				}
				s.VertexCount = item.VertexCount;
				s.MeshKey = item.MeshKey;
				s.PoseHash = 0;
				s.HasPrevious = false;
				s.LastFrame = 0;
			}
			if (s.LastFrame == ctx.GetFrameNumber()) continue;   // another view did it
			s.LastFrame = ctx.GetFrameNumber();
			const bool bonesThere = in.BonesData && (item.BoneOffset + item.BoneCount) * sizeof(glm::mat4) <= in.BonesSize;
			const uint8_t* boneBytes = bonesThere ? static_cast<const uint8_t*>(in.BonesData) + item.BoneOffset * sizeof(glm::mat4) : nullptr;
			uint64_t pose = 1;
			if (bonesThere) pose = Hash(pose, boneBytes, item.BoneCount * sizeof(glm::mat4));
			const bool changed = pose != s.PoseHash;
			s.PoseHash = pose;
			if (!changed) { s.HasPrevious = false; continue; }   // nothing moved since the last frame
			s.HasPrevious = s.Bvh.AS != VK_NULL_HANDLE;
			s.Current = 1 - s.Current;
			struct SkinPush { VkDeviceAddress Src, Dst, BoneVertices, Bones; uint32_t Count, Pad; } push{
				AddressOf(item.Vertices), s.Vertices[s.Current].Address, AddressOf(item.Bones), bonesAddress + item.BoneOffset * sizeof(glm::mat4), item.VertexCount, 0 };
			if (!skinned) {
				// The buffers were read by the previous frame
				MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_MEMORY_READ_BIT,
					VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT);
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, r.Pipelines.SkinPipe);
				skinned = true;
			}
			vkCmdPushConstants(cmd, r.Pipelines.SkinLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 40, &push);
			vkCmdDispatch(cmd, (item.VertexCount + 63) / 64, 1, 1);
			if (cfg.RefitLimit < 0 && item.Source && bonesThere && item.BoneCount > 0)
				AddTraversalDebt(s, item, reinterpret_cast<const glm::mat4*>(boneBytes));
			skins.push_back({ &s, &item, s.Bvh.AS != VK_NULL_HANDLE });
		}
		if (skinned)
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
				const float cost = std::max(static_cast<float>(p.Item->IndexCount / 3) * kBuildMsPerTriangle, 0.02f);
				if (p.Update && p.S->Debt / cost > ratio) { ratio = p.S->Debt / cost; worst = &p; }
			}
			if (worst) worst->Update = false;
		}
		else for (PendingSkin& p : skins) if (p.S->Bvh.Updates >= static_cast<uint32_t>(cfg.RefitLimit)) p.Update = false;
		for (const PendingSkin& p : skins) {
			if (!p.Update) fc.Stats.Rebuilds++;
			p.S->Bvh.LastUsed = r.Tick;
			r.Structures.BuildMesh(cmd, p.S->Bvh, p.S->Vertices[p.S->Current].Handle, p.Item->Indices, p.Item->VertexCount, p.Item->IndexCount, true, p.Update);
		}
		return itemSkin;
	}

}
