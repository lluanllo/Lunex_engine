// Decals: the box they are projected in, on floors, walls and ceilings (Renderer/Decals)
#include "../Suite.h"
#include "Renderer/Decals/DecalBox.h"

#include <cstdio>

namespace Suite_Decal {

	using namespace Lunex;

	static int g_Pass = 0, g_Fail = 0;
	static void Check(bool ok, const char* what) { if (ok) g_Pass++; else { g_Fail++; printf("FAIL %s\n", what); } }
	static bool Near(const glm::vec3& a, const glm::vec3& b) { return glm::distance(a, b) < 1e-4f; }
	static glm::vec3 Way(const glm::mat4& m, int axis) { return glm::normalize(glm::vec3(m[axis])); }
	static glm::vec3 Top(const glm::mat4& m) { return -Way(m, 2); }

	static int Run() {
		const glm::vec3 one(1.0f), at(3.0f, 2.0f, -1.0f);
		const glm::vec3 normals[] = { { 0, 1, 0 }, { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 }, { 0.6f, 0.5f, -0.2f }, { 0.1f, 1.0f, 0.1f }, { 0.31f, 0.95f, 0.0f }, { 0, 5, 0 } };
		bool square = true, faces = true, there = true;
		for (const glm::vec3& n : normals)
			for (float turn : { 0.0f, 0.7f, -2.5f }) {
				const glm::mat4 m = DecalList::OnSurface(at, n, { 2.0f, 0.5f, 3.0f }, turn);
				square = square && Near(glm::cross(Way(m, 0), Way(m, 1)), Way(m, 2));   // (nor mirrored)
				faces = faces && Near(Way(m, 1), glm::normalize(n));
				there = there && Near(glm::vec3(m[3]), at);
			}
		Check(square, "its axes are square and not mirrored");
		Check(faces, "it looks at the surface");
		Check(there, "it is where it was put");

		const glm::mat4 sized = DecalList::OnSurface(at, { 1, 0, 0 }, { 2.0f, 0.5f, 3.0f }, 0.4f);
		Check(std::abs(glm::length(glm::vec3(sized[0])) - 2.0f) < 1e-4f && std::abs(glm::length(glm::vec3(sized[1])) - 0.5f) < 1e-4f && std::abs(glm::length(glm::vec3(sized[2])) - 3.0f) < 1e-4f, "width, depth and length");
		Check(Near(Top(DecalList::OnSurface(at, { 1, 0, 0 }, one, 0.0f)), { 0, 1, 0 }), "on a wall its top is up");
		Check(Near(Top(DecalList::OnSurface(at, { 0, 1, 0 }, one, 0.0f)), { 0, 0, -1 }), "on the floor its top is away from +Z");
		Check(Near(Way(DecalList::OnSurface(at, { 0, 0, 1 }, one, 0.0f), 0), { 1, 0, 0 }), "a sign on a wall reads from left to right");
		Check(Near(Top(DecalList::OnSurface(at, { 0, 0, 1 }, one, glm::radians(180.0f))), { 0, -1, 0 }), "half a turn leaves it upside down");
		Check(Near(Way(DecalList::OnSurface(at, glm::vec3(0.0f), one, 0.0f), 1), { 0, 1, 0 }), "without a normal it lies on the floor");

		printf("%d passed, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("Decal", Run);

}
