// Bones that are not drawn: all that hangs from them closes on their joint, the rest stays, and the nodes go on moving
#include "../Suite.h"
#include "stpch.h"
#include "Resources/Animation/Animation.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cstdio>

namespace Suite_HiddenBones {

	using namespace Lunex;

	int g_Pass = 0, g_Fail = 0;
	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}

	int RunSuite() {
		// spine - neck - head, and an arm that also hangs from the spine; one metre each
		Skeleton skeleton;
		const char* names[] = { "spine", "neck", "head", "arm" };
		const int parents[] = { -1, 0, 1, 0 };
		const glm::vec3 steps[] = { { 0, 0, 0 }, { 0, 1, 0 }, { 0, 1, 0 }, { 1, 0, 0 } };
		std::vector<NodeTRS> pose(4);
		glm::mat4 bind[4];
		for (int i = 0; i < 4; i++) {
			bind[i] = (parents[i] >= 0 ? bind[parents[i]] : glm::mat4(1.0f)) * glm::translate(glm::mat4(1.0f), steps[i]);
			skeleton.Nodes.push_back({ names[i], parents[i], glm::translate(glm::mat4(1.0f), steps[i]), skeleton.AddBone(names[i], glm::inverse(bind[i])) });
			skeleton.NodeIndexByName[names[i]] = i;
			pose[i].Translation = steps[i];
			pose[i].Rotation = glm::quat(1, 0, 0, 0);
			pose[i].Scale = glm::vec3(1.0f);
		}
		pose[0].Rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 0, 1));   // it lies on its side

		std::vector<glm::mat4> palette, nodes;
		AnimationSampler::ComputePalette(skeleton, pose, palette, &nodes);
		const std::vector<glm::mat4> whole = palette, before = nodes;
		AnimationSampler::HideNodes(skeleton, { "neck", "nobody" }, nodes, palette);

		auto at = [&](const std::vector<glm::mat4>& p, int bone, const glm::vec3& v) { return glm::vec3(p[bone] * glm::vec4(v, 1.0f)); };
		const glm::vec3 joint(nodes[1][3]);
		Check(glm::length(at(palette, 1, { 0.2f, 1.5f, 0 }) - joint) < 0.01f, "the skin of the bone is on its joint");
		Check(glm::length(at(palette, 2, { 0.1f, 2.4f, 0.1f }) - joint) < 0.01f, "and that of its child is on the same joint");
		Check(palette[0] == whole[0] && palette[3] == whole[3], "the others are as they were");
		Check(nodes == before, "the nodes go on where they were");
		Check(std::abs(glm::determinant(glm::mat3(palette[2]))) > 0.0f, "its turn is not lost (normals)");

		palette = whole;
		AnimationSampler::HideNodes(skeleton, {}, nodes, palette);
		Check(palette == whole, "nothing to hide, nothing done");

		printf("hidden bones: %d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

}

static LunexTests::Registrar s_Register("HiddenBones", &Suite_HiddenBones::RunSuite);
