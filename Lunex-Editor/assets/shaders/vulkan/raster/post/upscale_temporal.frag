// Fragment:
// Temporal upscaling for any card: the scene is drawn small and a sub-pixel off each frame; here, at the view's
// size, what the last frames saw of each pixel is added up along the motion, each sample by how close to the pixel's
// center it fell. The history is kept within the colors around the pixel now, so what was
// uncovered or changed does not ghost. Detail finer than a drawn pixel is out of that range in some frames: a pixel
// that has been still for a while lets it go little by little (kLetGo), one that was moving at once.
// A: the scene's offset this frame (uv), view size / drawn size  Flags.z: 1 = the history is valid
// Writes the HDR image, and the history of the next frame: color in a bounded range (Bound), a = PackHistory

#include "motion_vectors.glsl"

layout(set = 0, binding = 3) uniform sampler2D tHistory;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oHistory;

const float kMostStill = 16.0, kMostMoving = 6.0;   // weight the history holds at most (a frame at full size brings about 1.5)
const float kLetGo = 0.8;                           // share of an unexpected color that a pixel still for long keeps each frame
const float kStillLongest = 7.0, kStillLost = 2.0;  // frames until it is "for long"; those an unexpected color takes away
const float kFalloff = 2.0;                         // of a sample's weight: exp(-kFalloff * distance^2), in pixels of the view

// Colors in 0..1 while they are averaged: one very bright sample does not weigh more than all the others
vec3 Bound(vec3 c) { c = clamp(c, vec3(0.0), vec3(6e4)); return c / (1.0 + max(c.r, max(c.g, c.b))); }
vec3 Unbound(vec3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1.0 / 6e4); }
vec3 ToYCoCg(vec3 c) { return vec3(0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b); }
vec3 FromYCoCg(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }

// Catmull-Rom in five bilinear reads (without the corners): the history stays sharp as it moves
vec3 HistoryAt(vec2 uv, vec2 size) {
	vec2 p = uv * size, c = floor(p - 0.5) + 0.5, f = p - c;
	vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
	vec2 w12 = w1 + w2, t0 = (c - 1.0) / size, t3 = (c + 2.0) / size, t12 = (c + w2 / w12) / size;
	vec4 sum = vec4(textureLod(tHistory, t12, 0.0).rgb, 1.0) * w12.x * w12.y;
	sum += vec4(textureLod(tHistory, vec2(t12.x, t0.y), 0.0).rgb, 1.0) * w12.x * w0.y;
	sum += vec4(textureLod(tHistory, vec2(t0.x, t12.y), 0.0).rgb, 1.0) * w0.x * w12.y;
	sum += vec4(textureLod(tHistory, vec2(t3.x, t12.y), 0.0).rgb, 1.0) * w3.x * w12.y;
	sum += vec4(textureLod(tHistory, vec2(t12.x, t3.y), 0.0).rgb, 1.0) * w12.x * w3.y;
	return clamp(sum.rgb / sum.a, vec3(0.0), vec3(1.0));
}

// The history's alpha: whole part = frames the pixel has been still (0..kStillLongest), fraction = samples it holds
float PackHistory(float samples, float still) { return still + min(samples / 32.0, 0.99); }

void main() {
	vec2 uv = vNDC * 0.5 + 0.5;
	ivec2 drawn = textureSize(tColor, 0);
	vec2 viewSize = vec2(textureSize(tHistory, 0));
	float scale = P.A.z;
	vec2 at = (uv + P.A.xy) * vec2(drawn);   // the pixel's center in the drawn image
	ivec2 middle = ivec2(floor(at));

	// The nine drawn pixels around: their range, the closest surface (whose motion the edges take)
	vec3 color[9];
	vec3 m1 = vec3(0.0), m2 = vec3(0.0), least = vec3(1e9), most = vec3(-1e9);
	float closest = 2.0;
	ivec2 closestPx = middle;
	for (int i = 0; i < 9; i++) {
		ivec2 q = clamp(middle + ivec2(i % 3, i / 3) - 1, ivec2(0), drawn - 1);
		vec3 c = ToYCoCg(Bound(texelFetch(tColor, q, 0).rgb));
		color[i] = c;
		m1 += c; m2 += c * c;
		least = min(least, c); most = max(most, c);
		float d = texelFetch(tDepth, q, 0).r;
		if (d < closest) { closest = d; closestPx = q; }
	}
	vec3 mean = m1 / 9.0, sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));

	vec2 velocity = Velocity((vec2(closestPx) + 0.5) / vec2(drawn), closest);
	vec2 prev = uv - velocity;
	float moving = clamp(length(velocity * viewSize) * 2.0, 0.0, 1.0);
	bool known = P.Flags.z == 1 && all(greaterThanEqual(prev, vec2(0.0))) && all(lessThanEqual(prev, vec2(1.0)));
	float packed = known ? texelFetch(tHistory, min(ivec2(prev * viewSize), ivec2(viewSize) - 1), 0).a : 0.0;
	float still = floor(packed), held = (packed - still) * 32.0;
	if (moving > 0.05) still = 0.0;

	// This frame's color at the pixel, and what it is worth. With little history the filter is as wide as a drawn pixel
	float narrow = mix(1.0, scale * scale, clamp(held * 0.25, 0.0, 1.0));
	vec3 now = vec3(0.0);
	float wsum = 0.0, fresh = 0.0;
	for (int i = 0; i < 9; i++) {
		vec2 d = vec2(middle + ivec2(i % 3, i / 3) - 1) + 0.5 - at;
		float d2 = dot(d, d) * kFalloff, w = exp(-d2 * narrow);
		now += color[i] * w;
		wsum += w;
		fresh += exp(-d2 * scale * scale);
	}
	now /= wsum;   // (the pixel in the middle is never farther than 0.71: more than 0)

	vec3 result = now;
	float samples = fresh;
	if (held > 0.0) {
		fresh = max(fresh, 0.01);
		float settled = still / kStillLongest;   // (0 also where something that moved has just left the pixel)
		float reach = mix(1.25, 3.0, settled);
		vec3 lo = mean - sigma * reach, hi = mean + sigma * reach;
		// (a still image keeps at least the whole range it shows now)
		lo = mix(lo, min(lo, least), settled); hi = mix(hi, max(hi, most), settled);
		vec3 before = ToYCoCg(HistoryAt(prev, viewSize));
		vec3 kept = clamp(before, lo, hi);
		bool expected = length(before - kept) < 0.01;
		kept = mix(kept, before, kLetGo * settled);
		still = moving > 0.05 ? 0.0 : clamp(still + (expected ? 1.0 : -kStillLost), 0.0, kStillLongest);
		// What had to be pulled in is not the same surface or light any more: it counts for less
		held *= 1.0 - clamp(length(before - kept) * 8.0, 0.0, 0.9);
		result = mix(kept, now, fresh / (held + fresh));
		samples = min(held + fresh, mix(kMostStill, kMostMoving, moving));
	}
	result = clamp(FromYCoCg(result), vec3(0.0), vec3(1.0));
	if (any(isnan(result))) { result = vec3(0.0); samples = still = 0.0; }
	oColor = vec4(Unbound(result), textureLod(tColor, uv + P.A.xy, 0.0).a);
	oHistory = vec4(result, PackHistory(samples, still));
}
