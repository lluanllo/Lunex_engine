#pragma once

/**
 * @file GasTypes.h
 * @brief A gas domain as the renderer takes it from the scene, and its data in the shaders (raster/gas/gas_common.glsl,
 * where each value is explained).
 */

#include "Physics/Fields/ForceField.h"
#include "Renderer/Gas/GasGrid.h"
#include "Renderer/Gas/GasSolids.h"

#include <glm/glm.hpp>
#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace Lunex::VulkanScene {

	constexpr int kMaxGasDomains = 8;    // the nearest ones
	constexpr int kMaxGasSources = 16, kMaxGasSolids = 64, kMaxGasFields = 8;   // of a domain

	struct GPUGasSource {
		enum Kind { Sphere, Box, Disc, Particles };
		glm::mat4 ToShape{ 1.0f };
		glm::vec4 Shape{ 0.0f }, Feed{ 0.0f }, Velocity{ 0.0f }, Noise{ 0.0f };
	};
	struct GPUGasSolid {
		enum Kind { Sphere, Box, Cylinder = 3, Motion = 4 };   // Motion: how the voxels of a mesh inside of its box move
		glm::mat4 ToShape{ 1.0f };
		glm::vec4 Shape{ 0.0f }, Velocity{ 0.0f }, Spin{ 0.0f }, Middle{ 0.0f };
	};
	struct GPUGasDomain {
		glm::mat4 ToWorld{ 1.0f }, ToGrid{ 1.0f };
		glm::ivec4 Size{ 0 };
		glm::vec4 Step{ 0.0f }, Burn{ 0.0f }, Grow{ 0.0f }, Up{ 0.0f }, Wind{ 0.0f }, Eddies{ 0.0f };
		glm::ivec4 Counts{ 0 };
		glm::vec4 Smoke{ 0.0f }, Fire{ 0.0f }, Look{ 0.0f }, Sun{ 0.0f };
		glm::ivec4 Own{ -1 };
		GPUGasSource Sources[kMaxGasSources];
		GPUGasSolid Solids[kMaxGasSolids];
		ForceField::Shape Fields[kMaxGasFields];   // Own.y of them
	};
	static_assert(sizeof(GPUGasDomain) == 336 + 128 * (kMaxGasSources + kMaxGasSolids + kMaxGasFields), "std430 layout of raster/gas/gas_common.glsl");
	constexpr uint32_t kGasDomainStride = (sizeof(GPUGasDomain) + 255) / 256 * 256;   // (each one is bound alone)

	// What the path tracer takes of a domain (pathtracer/lib/gas.glsl)
	struct GPUTracedGas {
		glm::mat4 ToGrid{ 1.0f };
		glm::ivec4 Size{ 0 };
		glm::vec4 Step{ 0.0f };
		glm::ivec4 Counts{ 0 };
		glm::vec4 Smoke{ 0.0f }, Fire{ 0.0f }, Look{ 0.0f }, Sun{ 0.0f };
		glm::ivec4 Own{ -1 };
		VkDeviceAddress Bricks = 0, Pad = 0;
	};
	static_assert(sizeof(GPUTracedGas) == 208);
	struct TracedGas {
		std::vector<GPUTracedGas> Domains;
		std::vector<VkImageView> Images;   // three of each one: medium, light, share of the sky
		uint64_t State = 0;                // another when any of them moved
	};

	struct GasDomain {
		// What moves: its place (meters, no scale), so that the simulation finds how fast it goes
		struct Mover { int Entity = -1; glm::mat4 Place{ 1.0f }; };

		GPUGasDomain Data;                 // (Step, the velocities and the solid voxels' flag are the simulation's)
		GasGrid Grid;
		uint64_t Id = 0;
		uint32_t Epoch = 0;
		double Time = 0.0;
		float Distance = 0.0f;
		float Size = 1.0f;                 // on screen, of half the picture
		bool Visible = true, CastsShadow = true;
		std::vector<Mover> Sources, Solids;   // of Data.Sources and Data.Solids
		std::vector<float> Inherit;           // share of its own speed each source gives to the gas
		std::vector<uint64_t> Emitters;       // whose particles each source is (0: a shape)
		// The solids that are no simple shape: voxels made in a worker, again when the key changes (0: none)
		std::vector<GasSolidMesh> Meshes;
		std::vector<std::shared_ptr<const Model>> KeepAlive;
		uint64_t MeshKey = 0;
	};

	// What the fire of a domain gives to the scene (measured on the GPU a few frames ago)
	struct GasGlow {
		glm::vec3 Color{ 0.0f };           // radiant intensity
		glm::vec3 Position{ 0.0f };
		float Radius = 0.0f;
	};

}
