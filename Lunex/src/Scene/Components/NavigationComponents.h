#pragma once

/**
 * @file NavigationComponents.h
 * @brief Navigation: where the AI can walk (navigation mesh), what changes it, the agents that
 * walk on it, and what an AI perceives.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Lunex {

	// Where a navigation mesh is made: a box (times the scale of the entity) around the entity.
	// With several volumes there is one mesh over all of them, with the agent of the first one
	struct NavMeshVolumeComponent {
		glm::vec3 Size{ 20.0f, 8.0f, 20.0f };
		// The agent the mesh is made for
		float AgentRadius = 0.4f;
		float AgentHeight = 1.8f;
		float MaxClimb = 0.4f;            // steps
		float MaxSlope = 45.0f;           // degrees
		// Detail: smaller cells follow the ground better and take longer
		float CellSize = 0.2f;
		float CellHeight = 0.1f;
		int TileSize = 48;                // cells
		float MinRegionArea = 1.0f;       // m2: smaller islands are dropped
		std::string Baked;                // .lunav; empty or missing: it is made when the game starts
	};
#define LNX_NAV_VOLUME_FIELDS(F) F(Size) F(AgentRadius) F(AgentHeight) F(MaxClimb) F(MaxSlope) F(CellSize) F(CellHeight) F(TileSize) F(MinRegionArea) F(Baked)

	// Changes the mesh inside a box (times the scale of the entity): not walkable, or dearer to walk
	struct NavModifierComponent {
		glm::vec3 Size{ 2.0f, 2.0f, 2.0f };
		bool Walkable = false;
		float Cost = 5.0f;                // when walkable: times the cost of a normal meter
	};
#define LNX_NAV_MODIFIER_FIELDS(F) F(Size) F(Walkable) F(Cost)

	// A way between two points that are not joined on the mesh: a jump, a ladder, a gap.
	// Start and End are from the entity
	struct NavLinkComponent {
		glm::vec3 Start{ 0.0f, 0.0f, -1.0f };
		glm::vec3 End{ 0.0f, 0.0f, 1.0f };
		bool BothWays = true;
		float Radius = 0.5f;              // how close to Start an agent must be to take it
		float JumpHeight = 0.5f;          // the arc while it is crossed (0: straight)
	};
#define LNX_NAV_LINK_FIELDS(F) F(Start) F(End) F(BothWays) F(Radius) F(JumpHeight)

	// Makes a hole in the mesh while the game runs (a door, a crate): agents go around it.
	// The hole follows the entity once it stays still
	struct NavObstacleComponent {
		glm::vec3 Size{ 1.0f, 2.0f, 1.0f };       // times the scale of the entity
		float StillTime = 0.25f;                  // seconds without moving before the hole moves
		bool Enabled = true;
	};
#define LNX_NAV_OBSTACLE_FIELDS(F) F(Size) F(StillTime) F(Enabled)

	// Walks on the navigation mesh, around the others (DetourCrowd). What it does is in NavigationSystem
	struct NavAgentComponent {
		float Speed = 3.5f;               // 0: the one of the Character Controller
		float Acceleration = 12.0f;
		float Radius = 0.0f;              // 0: the one of the mesh
		float Height = 0.0f;              // 0: the one of the mesh
		float StopDistance = 0.1f;
		bool AvoidOthers = true;
		int AvoidanceQuality = 2;         // 0..3
		float Separation = 1.0f;          // pushes away from the others (0: off)
		bool FaceMovement = true;
		float TurnSpeed = 540.0f;         // degrees per second
		std::string AnimatorSpeed;        // parameter of the animation graph that gets its speed
		bool Enabled = true;              // off: it is not moved and the others do not see it
	};
#define LNX_NAV_AGENT_FIELDS(F) F(Speed) F(Acceleration) F(Radius) F(Height) F(StopDistance) F(AvoidOthers) F(AvoidanceQuality) F(Separation) F(FaceMovement) F(TurnSpeed) F(AnimatorSpeed) F(Enabled)

	// What an AI sees and hears (PerceptionSystem). It tells its scripts and blueprint (On Perceived / On Forgotten)
	struct PerceptionComponent {
		std::string Detects = "Player";   // gameplay tags, separated by commas
		float SightRange = 15.0f;         // 0: it does not see
		float SightAngle = 120.0f;        // degrees, the whole cone
		glm::vec3 Eyes{ 0.0f, 0.5f, 0.0f };
		uint32_t Blockers = 0xffffffffu;  // physics layers that hide things
		float HearingRange = 20.0f;       // 0: it does not hear (noises are louder or softer than this)
		float Memory = 5.0f;              // seconds it remembers what it does not perceive any more
		float Every = 0.1f;               // seconds between two looks
	};
#define LNX_PERCEPTION_FIELDS(F) F(Detects) F(SightRange) F(SightAngle) F(Eyes) F(Blockers) F(HearingRange) F(Memory) F(Every)

}
