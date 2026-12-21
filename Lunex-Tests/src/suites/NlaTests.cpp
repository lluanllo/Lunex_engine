// Nla: moved from the standalone test test_nla.cpp
#include "../Suite.h"
#include "Animation/Nla/Nla.h"
#include <cstdio>
#include <cmath>

namespace Suite_Nla {

using namespace Lunex; using namespace Lunex::Anim;
static int g_Fail = 0, g_Pass = 0;
#define CHECK(c, ...) do { if (c) g_Pass++; else { g_Fail++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static bool Near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) <= e; }
int RunSuite() {
	{ NlaStrip s; s.Start = 2; s.ClipStart = 1; s.ClipEnd = 3; s.Scale = 2; s.Repeat = 1.5f;
	  CHECK(Near(s.Length(), 6), "length %f", s.Length());
	  CHECK(Near(s.ClipTimeAt(2), 1) && Near(s.ClipTimeAt(4), 2) && Near(s.ClipTimeAt(6), 1), "scale and repeat: %f %f %f", s.ClipTimeAt(2), s.ClipTimeAt(4), s.ClipTimeAt(6));
	  CHECK(Near(s.ClipTimeAt(8), 3), "end shows the clip's end: %f", s.ClipTimeAt(8));
	  s.Repeat = 1; s.Reversed = true; CHECK(Near(s.ClipTimeAt(2), 3) && Near(s.ClipTimeAt(6), 1), "reversed %f %f", s.ClipTimeAt(2), s.ClipTimeAt(6));
	  s.Reversed = false; s.BlendIn = 1; s.BlendOut = 2;
	  CHECK(Near(s.InfluenceAt(2.5f), 0.5f) && Near(s.InfluenceAt(4), 1) && Near(s.InfluenceAt(5), 0.5f), "blend in/out %f %f %f", s.InfluenceAt(2.5f), s.InfluenceAt(4), s.InfluenceAt(5));
	  s.UseInfluence = true; s.Influence = 0.3f; CHECK(Near(s.InfluenceAt(2.1f), 0.3f), "fixed influence"); }
	{ NlaTrack t; NlaStrip a; a.Start = 1; a.ClipEnd = 1; a.Extend = NlaExtend::Hold; NlaStrip b = a; b.Start = 4; b.Extend = NlaExtend::Nothing; t.Strips = { b, a }; t.SortStrips();
	  bool held; int i = t.ActiveStrip(0.5f, held); CHECK(i == 0 && held, "Hold holds before the first strip");
	  i = t.ActiveStrip(1.5f, held); CHECK(i == 0 && !held, "inside");
	  i = t.ActiveStrip(3, held); CHECK(i == 0 && held, "between: the previous holds forward");
	  i = t.ActiveStrip(6, held); CHECK(i < 0, "after a Nothing strip: none");
	  t.Strips[0].Extend = NlaExtend::HoldForward; i = t.ActiveStrip(0.5f, held); CHECK(i < 0, "Hold Forward does not hold backwards"); }
	{ // Evaluation: one node; clip "A" puts the node at x = clip time, "B" at y = 1 rotated 90 deg about z
	  std::vector<NodeTRS> bind(1); bind[0].Translation = { 0, 0, 0 };
	  auto sample = [](const std::string& c, float t, std::vector<NodeTRS>& out) {
		  if (c == "A") out[0].Translation = { t, 0, 0 };
		  if (c == "B") { out[0].Translation = { 0, 1, 0 }; out[0].Rotation = glm::angleAxis(1.5707963f, glm::vec3(0, 0, 1)); } };
	  NlaTrack t1; NlaStrip a; a.Clip = "A"; a.ClipEnd = 4; t1.Strips = { a };
	  NlaTrack t2; NlaStrip b; b.Clip = "B"; b.Start = 1; b.ClipEnd = 1; b.Blend = NlaBlend::Replace; b.UseInfluence = true; b.Influence = 0.5f; t2.Strips = { b };
	  std::vector<NodeTRS> pose = bind;
	  EvaluateNla({ t1, t2 }, 1.5f, bind, sample, pose);
	  CHECK(Near(pose[0].Translation.x, 0.75f) && Near(pose[0].Translation.y, 0.5f), "replace at half: %f %f", pose[0].Translation.x, pose[0].Translation.y);
	  t2.Strips[0].Blend = NlaBlend::Combine; t2.Strips[0].Influence = 1; pose = bind;
	  EvaluateNla({ t1, t2 }, 1.5f, bind, sample, pose);
	  CHECK(Near(pose[0].Translation.x, 1.5f) && Near(pose[0].Translation.y, 1.0f), "combine adds: %f %f", pose[0].Translation.x, pose[0].Translation.y);
	  const glm::vec3 xr = pose[0].Rotation * glm::vec3(1, 0, 0); CHECK(Near(xr.y, 1.0f, 1e-3f), "combine rotates");
	  t2.Strips[0].Blend = NlaBlend::Subtract; pose = bind; EvaluateNla({ t1, t2 }, 1.5f, bind, sample, pose);
	  CHECK(Near(pose[0].Translation.y, -1.0f), "subtract");
	  t2.Muted = true; pose = bind; EvaluateNla({ t1, t2 }, 1.5f, bind, sample, pose);
	  CHECK(Near(pose[0].Translation.y, 0.0f) && Near(pose[0].Translation.x, 1.5f), "muted track skipped");
	  t2.Muted = false; t2.Solo = true; pose = bind; EvaluateNla({ t1, t2 }, 1.5f, bind, sample, pose);
	  CHECK(Near(pose[0].Translation.x, 0.0f), "solo: only that track (%f)", pose[0].Translation.x);
	  t2.Solo = false; t1.Strips[0].Extend = NlaExtend::HoldForward; pose = bind; EvaluateNla({ t1 }, 9.0f, bind, sample, pose);
	  CHECK(Near(pose[0].Translation.x, 4.0f), "held after the end: last pose %f", pose[0].Translation.x);
	}
	printf("%d passed, %d failed\n", g_Pass, g_Fail);
	return g_Fail ? 1 : 0;
}

}

static LunexTests::Registrar s_Register("Nla", &Suite_Nla::RunSuite);
