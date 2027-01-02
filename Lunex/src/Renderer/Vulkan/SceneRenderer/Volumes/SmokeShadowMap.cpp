#include "stpch.h"
#include "SmokeShadowMap.h"

#include "Renderer/Vulkan/SceneRenderer/Gather/SceneFrameData.h"
#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <algorithm>
#include <cmath>

namespace Lunex::VulkanScene {

	namespace {
		constexpr uint32_t kSize = 512;
		constexpr float kLargest = 60.0f;        // half its side: past it, it follows the camera
		constexpr float kFarthest = 150.0f;      // from the camera, what still casts one
	}

	void SmokeShadowMap::Create() {
		m_Map = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(kSize, kSize, RHI::TextureFormat::RGBA32F));
	}

	void SmokeShadowMap::Place(const SceneFrameData* data, const glm::vec3& camera, FrameUBO& frame) {
		m_InUse = false;
		frame.SmokeInfo = glm::vec4(0.0f);
		if (!data) return;
		int sun = data->SunIndex;
		for (size_t i = 0; sun < 0 && i < data->PunctualCount; i++) if (static_cast<int>(data->Lights[i].DirType.w) == 0) sun = static_cast<int>(i);
		if (sun < 0) return;
		const glm::vec3 along = glm::normalize(glm::vec3(data->Lights[sun].DirType));
		const glm::vec3 right = glm::normalize(glm::cross(along, std::abs(along.y) < 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0))), up = glm::cross(right, along);
		const auto onto = [&](const glm::vec3& p) { return glm::vec3(glm::dot(p, right), glm::dot(p, up), glm::dot(p, along)); };

		// A shadow falls on the same place of the map as what throws it: it only has to hold the smoke
		glm::vec3 low(1e30f), high(-1e30f);
		const auto add = [&](const glm::vec3& p, float radius) { const glm::vec3 q = onto(p); low = glm::min(low, q - radius); high = glm::max(high, q + radius); };
		for (const ParticleEmitter& e : data->Emitters)
			if (e.CastsShadow && e.Distance - e.Reach < kFarthest) add(glm::vec3(e.Data.World[3]), e.Reach);
		for (const auto* domains : { &data->Gas, &data->Liquids }) for (const GasDomain& g : *domains) {
			if (!g.CastsShadow || g.Distance > kFarthest) continue;
			for (int i = 0; i < 8; i++) add(glm::vec3(g.Data.ToWorld * glm::vec4(glm::vec3(i & 1, i >> 1 & 1, i >> 2) * glm::vec3(g.Grid.Cells), 1.0f)), 0.0f);
		}
		if (low.x > high.x) return;

		glm::vec3 middle = (low + high) * 0.5f;
		float half = std::max(std::max(high.x - low.x, high.y - low.y) * 0.51f, 0.5f);
		if (half > kLargest) {
			const glm::vec3 room = glm::max((high - low) * 0.5f - kLargest, 0.0f);
			middle = glm::clamp(onto(camera), middle - room, middle + room);
			half = kLargest;
		}
		// (in steps, and by whole pixels: its edges do not swim when what casts it moves)
		half = std::pow(1.2f, std::ceil(std::log(half) / std::log(1.2f)));
		const float texel = 2.0f * half / static_cast<float>(kSize);
		middle.x = std::round(middle.x / texel) * texel;
		middle.y = std::round(middle.y / texel) * texel;

		glm::mat4& m = frame.SmokeMap;
		for (int c = 0; c < 3; c++) m[c] = glm::vec4(right[c] / half, up[c] / half, along[c], 0.0f);
		m[3] = glm::vec4(-middle.x / half, -middle.y / half, -middle.z, 1.0f);
		frame.SmokeInfo = glm::vec4(static_cast<float>(sun), 1.0f, 0.05f + texel, 0.0f);
		m_InUse = true;
	}

}
