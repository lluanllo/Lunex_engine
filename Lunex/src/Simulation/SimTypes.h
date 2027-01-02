#pragma once

/**
 * @file SimTypes.h
 * @brief What a simulation graph (.lusim) gives at one instant: the shapes that feed a gas or a liquid, what pushes it, its
 * settings and its look. Positions are meters from the middle of the floor of its box. No scene and no graphics API.
 */

#include "Physics/Fields/ForceField.h"
#include "Scene/Components/GasComponents.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Lunex::Sim {

	// A shape is a short list of steps over a stack of distances, last one on top: solids put theirs there, the others
	// work on what is there. The same in raster/gas/gas_shapes.glsl (std430): change both
	struct ShapeOp {
		enum Kind { Sphere, Box, Cylinder, Capsule, Cone, Torus, Join = 8, Cut, Overlap, BreakUp, Shell, Grow };
		glm::mat4 ToShape{ 1.0f };       // to its own axes, meters
		glm::vec4 Size{ 0.0f };          // half size, w kind
		glm::vec4 Mix{ 0.0f, 0.0f, 0.0f, 1.0f };   // x blend, noise or thickness in meters; y 1 = a solid joined to the top at once; z round edge; w how many meters one of its own is
		glm::vec4 Extra{ 0.0f };         // solid: how fast it goes (m/s), w seconds it sweeps. BreakUp: features per meter, seed, seconds, detail
	};
	static_assert(sizeof(ShapeOp) == 112, "std430 layout of raster/gas/gas_shapes.glsl");

	struct Shape {
		static constexpr int kDepth = 8;                 // of the stack
		std::vector<ShapeOp> Ops;
		glm::vec3 Min{ 1e30f }, Max{ -1e30f };

		bool Empty() const { return Ops.empty(); }
		void Move(const glm::mat4& by);                  // all of it
		static Shape Of(ShapeOp::Kind kind, const glm::vec3& half, float round = 0.0f);
		// `b` after this one. Join of a lone solid does not take a step of its own
		void Combine(const Shape& b, ShapeOp::Kind how, float blend);
		void BreakUp(float amount, float size, float seed, float seconds, float detail);
		void Shell(float thickness);
		void Grow(float by);
	};
	// Meters to its surface at a point, negative inside
	float Distance(std::span<const ShapeOp> ops, const glm::vec3& at);

	struct Emitter {
		std::shared_ptr<const Shape> Where;
		float Temperature = 1.0f, Fuel = 1.0f, Smoke = 0.0f, Flow = 12.0f;
		glm::vec3 Color{ 1.0f };                         // of its smoke (times the one of the look)
		glm::vec3 Velocity{ 0.0f };                      // m/s
		float Outward = 0.0f, Spin = 0.0f;               // m/s away from its surface; rad/s about the vertical
		float Inherit = 1.0f;                            // share of how fast its shape goes
		bool Feeds = true;                               // now
	};
	// A front that goes away from a point, faster than any gas the solver moves: worked out, not simulated
	struct Shock {
		glm::vec3 Middle{ 0.0f };
		float Radius = 0.0f, Thickness = 0.3f;           // now, meters
		float Push = 0.0f, Dust = 0.0f, Haze = 0.0f;     // m/s, smoke per second where it meets the ground, how much it is seen
	};
	// Bodies pushed once each time it starts
	struct Push {
		glm::vec3 Middle{ 0.0f };
		float Radius = 5.0f, Force = 0.0f;
		float Start = 0.0f, Every = 0.0f;                // seconds (0: once)
	};
	struct Force {
		ForceField::Shape Field;                         // ToArea, Middle and Axis in the box's own meters
		bool IsField = true;
		Shock Front;                                     // when it is not one
		Push Body;
	};

	enum class Matter { Gas, Liquid };

	// How a liquid moves and looks. What it has in common with a gas (cells, pace, open sides, collide) is in Frame::Gas
	struct LiquidSettings {
		int Drops = 300000;                              // at most
		float Gravity = 9.81f;                           // m/s2
		float Viscosity = 0.0f;                          // m2/s: water 0, oil 0.0001, honey 0.01, lava 0.1
		float Friction = 0.15f;                          // on what it touches, 0..1
		glm::vec3 Color{ 0.45f, 0.82f, 0.9f };           // of the light that crosses `Clarity` meters of it
		float Clarity = 1.2f;
		glm::vec3 Body{ 0.25f, 0.55f, 0.6f };            // what is in it and scatters the light (milk, mud)
		float Cloudiness = 0.15f;                        // how much of that, per meter
		float Refraction = 1.33f, Roughness = 0.03f;
		glm::vec3 Glow{ 0.0f };                          // light it gives
		float Foam = 1.0f, FoamLife = 1.2f;              // seconds
		float Crust = 0.0f;                              // seconds its surface takes to go dark (lava). 0: never; it has foam
		float DropSize = 1.0f;
		glm::vec4 Obstacles{ 0.42f, 0.4f, 0.38f, 1.0f };   // color of those of the graph, w how opaque they are (0: not drawn)
		bool CastShadow = true;
	};

	// Everything a graph gives at one instant
	struct Frame {
		Matter Is = Matter::Gas;
		glm::vec3 Size{ 4.0f };
		GasSettings Gas;
		LiquidSettings Liquid;
		Shape Drains;                                    // of a liquid: what goes in there is gone
		std::array<glm::vec4, 5> FireRamp{};             // color, w temperature it is at
		int FireStops = 0;                               // 0: the color of a hot body
		std::vector<Emitter> Emitters;
		std::vector<ForceField::Shape> Fields;
		std::vector<Shock> Shocks;
		std::vector<Push> Pushes;
		Shape Obstacles;
		float Duration = 0.0f;                           // seconds (0: no end)
		bool Loop = false;
		bool Colored() const;                            // its smoke has more than one color
	};

}
