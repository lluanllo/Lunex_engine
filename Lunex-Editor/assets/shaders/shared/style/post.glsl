// What an effect of the user over the image (shader post;) works with: vec3 post(vec2 uv). The renderer declares
// LnxColor, LnxDepth and LnxNormal, and LnxReadNormal(uv).
#include "common.glsl"

// The image, before this effect
vec3 SceneColor(vec2 uv) { return texture(LnxColor, uv).rgb; }
bool IsSky(vec2 uv) { return textureLod(LnxDepth, uv, 0.0).r >= 1.0; }
// Where what is seen there is in the world
vec3 ScenePosition(vec2 uv) {
	vec4 p = mat4(LnxValues[1], LnxValues[2], LnxValues[3], LnxValues[4]) * vec4(vec3(uv, min(textureLod(LnxDepth, uv, 0.0).r, 0.9999999)) * 2.0 - 1.0, 1.0);
	return p.xyz / p.w;
}
// Metres in front of the camera
float SceneDepth(vec2 uv) {
	if (IsSky(uv)) return 1e6;
	return -(mat4(LnxValues[10], LnxValues[11], LnxValues[12], LnxValues[13]) * vec4(ScenePosition(uv), 1.0)).z;
}
// Which way it faces (path traced images have none: it is worked out from the depth)
vec3 SceneNormal(vec2 uv) {
	if (IsSky(uv)) return vec3(0.0);
	if (LnxValues[14].x > 0.5) return normalize(LnxReadNormal(uv));
	vec3 p = ScenePosition(uv), dx = vec3(PixelSize.x, 0.0, 0.0), dy = vec3(0.0, PixelSize.y, 0.0);
	vec3 l = p - ScenePosition(uv - dx.xy), r = ScenePosition(uv + dx.xy) - p, d = p - ScenePosition(uv - dy.xy), u = ScenePosition(uv + dy.xy) - p;
	return normalize(cross(dot(l, l) < dot(r, r) ? l : r, dot(d, d) < dot(u, u) ? d : u));
}

// How much of an edge there is between things (0..1): where the depth jumps or the way they face changes.
// width: of the line, in pixels
float Edge(vec2 uv, float width) {
	vec2 o = PixelSize * max(width, 1.0) * 0.5;
	vec2 at[4] = vec2[4](uv + vec2(-o.x, -o.y), uv + vec2(o.x, o.y), uv + vec2(-o.x, o.y), uv + vec2(o.x, -o.y));
	float d[4];
	vec3 n[4];
	for (int i = 0; i < 4; i++) { d[i] = SceneDepth(at[i]); n[i] = SceneNormal(at[i]); }
	float nearest = min(min(d[0], d[1]), min(d[2], d[3]));
	if (nearest > 9e5) return 0.0;
	// (a floor seen from the side goes away fast too: the jump counts for as much as the surface faces the camera)
	vec3 view = normalize(CameraPosition - ScenePosition(uv));
	float facing = IsSky(uv) ? 1.0 : clamp(abs(dot(SceneNormal(uv), view)), 0.05, 1.0);
	float jump = max(abs(d[0] - d[1]), abs(d[2] - d[3])) / nearest;
	float turn = max(1.0 - dot(n[0], n[1]), 1.0 - dot(n[2], n[3]));
	return max(smoothstep(0.03, 0.06, jump * facing), min(d[0], d[1]) > 9e5 ? 0.0 : smoothstep(0.25, 0.5, turn));
}
