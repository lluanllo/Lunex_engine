// Inverse kinematics of a rig: the chain reaches its goal and stays there, with light joints, out of reach and stretching
#include "../Suite.h"
#include "stpch.h"
#include "Animation/Rig/IKSolver.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdio>

namespace Suite_IKSolver {

	using namespace Lunex::Anim;

	int g_Pass = 0, g_Fail = 0;

	void Check(bool ok, const char* what, float value = 0.0f) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s (%.4f)\n", what, value);
	}

	// An arm along Y, a little bent, of two bones of 0.3 m
	struct Arm {
		Armature Rig;
		Pose Now;
		std::vector<BoneConstraints> Limits;
		Constraint IK;
		IKChainInput In;

		Arm() {
			Rig.Bones.resize(2);
			Now.Channels.resize(2);
			Limits.resize(2);
			glm::vec3 head(0.0f);
			for (int i = 0; i < 2; i++) {
				Rig.Bones[i].Name = i ? "lower" : "upper";
				Rig.Bones[i].Parent = i - 1;
				Rig.Bones[i].Length = 0.3f;
				const glm::mat3 turn = RigMath::AxisAngleNormalizedToMat3(glm::vec3(1, 0, 0), i ? 0.3f : -0.1f);
				glm::mat4 m(turn);
				m[3] = glm::vec4(head, 1.0f);
				Now.Channels[i].PoseMatrix = m;
				head += glm::vec3(m[1]) * 0.3f;
			}
			IK.UseTail = true;
			IK.UseStretch = false;
			IK.Iterations = 40;
			In.Bones = { 0, 1 };
			In.Settings = &IK;
		}
		glm::vec3 Tip() const { return glm::vec3(Now.Channels[1].PoseMatrix[3]) + glm::vec3(Now.Channels[1].PoseMatrix[1]) * 0.3f; }
		// How straight: 1 when both bones point the same way
		float Straight() const { return glm::dot(glm::normalize(glm::vec3(Now.Channels[0].PoseMatrix[1])), glm::normalize(glm::vec3(Now.Channels[1].PoseMatrix[1]))); }
		float Solve(const glm::vec3& goal) {
			In.Goal = glm::translate(glm::mat4(1.0f), goal);
			SolveIKChain(Rig, Now, Limits, In);
			return glm::distance(Tip(), goal);
		}
	};

	int RunSuite() {
		{
			Arm arm;
			const float off = arm.Solve({ 0.1f, 0.35f, 0.2f });
			Check(off < 0.002f, "a goal at hand is reached", off);
		}
		{
			Arm arm;
			for (auto& l : arm.Limits) l.IK.Stiffness = glm::vec3(0.6f);
			const float off = arm.Solve({ 0.1f, 0.35f, 0.2f });
			Check(off < 0.004f, "with stiff joints too", off);
		}
		{
			// Before: the chain folded and jumped from one frame to the next
			Arm arm;
			arm.Solve({ 0.0f, 0.9f, 0.3f });
			Check(arm.Straight() > 0.99f, "out of reach it points at the goal, straight", arm.Straight());
			const glm::vec3 first = arm.Tip();
			float shake = 0.0f;
			for (int i = 0; i < 20; i++) { arm.Solve({ 0.0f, 0.9f, 0.3f }); shake = std::max(shake, glm::distance(first, arm.Tip())); }
			Check(shake < 0.005f, "and does not shake", shake);
			Check(glm::dot(glm::normalize(arm.Tip()), glm::normalize(glm::vec3(0.0f, 0.9f, 0.3f))) > 0.999f, "in its direction");
		}
		for (const float weight : { 1.0f, 0.5f, 0.1f }) {
			Arm arm;
			arm.IK.UseStretch = true;
			arm.IK.Iterations = 200;
			for (auto& l : arm.Limits) l.IK.Stretch = weight;
			const float off = arm.Solve({ 0.0f, 0.75f, 0.1f });
			Check(off < 0.01f, "a chain that stretches reaches farther, with any weight", off);
		}
		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail ? 1 : 0;
	}

}

static LunexTests::Registrar s_Register("IKSolver", &Suite_IKSolver::RunSuite);
