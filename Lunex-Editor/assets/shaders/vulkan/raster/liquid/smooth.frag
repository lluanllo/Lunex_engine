// Fragment: the balls become one surface. Narrow range filter (Truong, Yuksel 2018), a row or a column at a time
#include "../lib/frame.glsl"
#define LIQUID_DROPS readonly
#include "liquid_draw.glsl"
layout(location = 0) in vec2 vNDC;
layout(location = 0) out float oDistance;
void main() {
	ivec2 p = ivec2(gl_FragCoord.xy), last = PP.A.yz - 1, way = PP.A.w == 0 ? ivec2(1, 0) : ivec2(0, 1);
	float here = texelFetch(tDistance, p, 0).r;
	oDistance = here;
	if (here <= 0.0) return;
	float r = D.Liquid[4].w, sigma = clamp(r * 0.9 * PixelsAt(here) * float(PP.B.x) * 0.01, 0.6, 14.0), range = r * 3.0;
	int reach = int(ceil(sigma * 2.2));
	float sum = here, total = 1.0, low = here - range, high = here + range;
	for (int i = 1; i <= reach; i++) {
		float a = texelFetch(tDistance, clamp(p + way * i, ivec2(0), last), 0).r, b = texelFetch(tDistance, clamp(p - way * i, ivec2(0), last), 0).r;
		float w = exp(-float(i * i) / (2.0 * sigma * sigma));
		// (both or none: an edge does not pull the surface to its side)
		if (a <= low || b <= low || a <= 0.0 || b <= 0.0) continue;
		sum += w * (min(a, high) + min(b, high));
		total += 2.0 * w;
	}
	oDistance = sum / total;
}
