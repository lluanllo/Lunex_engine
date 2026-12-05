// Workgroup and image helpers of the screen space compute passes (denoiser, output)
// Needs: common.glsl (included before by the stage)

layout(local_size_x = 8, local_size_y = 8) in;
layout(push_constant) uniform Push { ivec4 A; vec4 B; } P;
const int CUR = 0;
ivec2 clampPx(ivec2 p) { return clamp(p, ivec2(0), ivec2(F.Size.xy) - 1); }
