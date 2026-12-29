#pragma once

/**
 * @file PipelineBuilder.h
 * @brief Graphics pipelines of the scene renderer described as data (dynamic rendering, GL
 * clip space and row order), plus the descriptor set and pipeline layouts they use.
 */

#include "Renderer/Vulkan/SceneRenderer/SceneGpuTypes.h"

#include <vector>

namespace Lunex::VulkanScene {

	// MeshWeights: a mesh with one float per vertex in a second buffer (weight paint of meshes without skeleton)
	enum class VertexInput { None, Mesh, MeshSkinned, Position, PositionSkinned, Quad, Circle, Line, Text, MeshWeights };
	// HDR alpha = bloom mask. Premultiplied (glass) and Additive keep it, AdditiveAlpha (particles) raises it
	enum class Blend { None, Alpha, Premultiplied, Additive, AdditiveAlpha };

	struct PipelineDesc {
		VkShaderModule VS = VK_NULL_HANDLE, FS = VK_NULL_HANDLE;
		VertexInput Input = VertexInput::None;
		VkPrimitiveTopology Topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		std::vector<VkFormat> Colors;
		bool WriteEntity = false;          // attachment 1 (R32_SINT) written
		VkFormat Depth = VK_FORMAT_UNDEFINED;
		bool DepthTest = false, DepthWrite = false;
		VkCompareOp DepthCompare = VK_COMPARE_OP_LESS;
		Blend BlendMode = Blend::None;
		std::vector<VkPipelineColorBlendAttachmentState> Blends;   // one for each color, in place of BlendMode
		bool DepthBias = false;
		bool ClipControl = false;          // GL clip space z in [-1, 1]
		bool DynamicLineWidth = false;
		bool Wireframe = false;            // polygons as lines
		float DepthBiasSign = 1.0f;        // -1: pulled towards the camera (wires over their own surface)
		VkCullModeFlags Cull = VK_CULL_MODE_NONE;
		VkPipelineLayout Layout = VK_NULL_HANDLE;
	};

	// Null (and logged) when the driver refuses it
	VkPipeline CreatePipeline(const PipelineDesc& d);
	VkPipeline CreateComputePipeline(VkShaderModule cs, VkPipelineLayout layout);

	// `count` fragment samplers: one binding each, or one array binding
	VkDescriptorSetLayout SamplerSetLayout(uint32_t count, bool arrayBinding);
	VkDescriptorSetLayout CreateSetLayout(const VkDescriptorSetLayoutBinding* bindings, uint32_t count);
	VkPipelineLayout CreatePipelineLayout(const std::vector<VkDescriptorSetLayout>& sets, uint32_t pushSize, VkShaderStageFlags pushStages);

}
