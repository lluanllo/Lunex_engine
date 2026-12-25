// Vertex: the ribbon a particle leaves: two vertices per point of its path, across the way it goes and to the eye

#include "common.glsl"

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vAcross;   // -1..1 across the ribbon, 0 at the particle to 1 at its end
layout(location = 2) out vec2 vDepth;    // view depth, 1 / softness

vec3 PointOf(uint first, int age) {
	int n = EM.Trail.x;
	return Path[first + uint((TrailHead() - min(age, n - 1) + n) % n)].xyz;
}
// Where the path was `age` points ago. The last point walks to the one before it, so the end does not jump
vec3 PathAt(uint first, int age) {
	vec3 p = PointOf(first, age);
	if (age >= EM.Trail.x - 1) p = mix(p, PointOf(first, age - 1), uintBitsToFloat(uint(EM.Trail.w)));
	return EM.Shape.w > 0.5 ? p : (EM.World * vec4(p, 1.0)).xyz;
}

void main() {
	uint slot = Order[gl_InstanceIndex], first = slot * uint(EM.Trail.x);
	Particle q = Part[slot];
	int last = EM.Trail.x - 1, i = gl_VertexIndex >> 1;
	// Share of the seconds of the trail (its points are older as the ring waits to go on)
	float along = i == 0 ? 0.0 : min((float(i - 1) + uintBitsToFloat(uint(EM.Trail.w))) / float(last - 1), 1.0);
	float t = clamp(q.PosAge.w / q.VelLife.w, 0.0, 1.0), side = float(gl_VertexIndex & 1) * 2.0 - 1.0;
	vec3 p = PathAt(first, i), way = PathAt(first, max(i - 1, 0)) - PathAt(first, min(i + 1, last)), toEye = ViewDir(p);
	// (it has not moved yet: the way it goes)
	if (dot(way, way) < 1e-10) way = WorldVelocity(q);
	vec3 across = cross(way, toEye);
	float l = length(across);
	across = l > 1e-8 ? across / l : vec3(0.0);
	float size = SizeAt(q, t), width = 0.5 * size * mix(PG.TrailShape.y, PG.TrailShape.z, along);
	vColor = ColorAt(t) * TintOf(q);
	if (Has(kLit)) vColor.rgb *= Lit[slot].rgb;
	float depth = ViewDepth(p);
	if (!IsOrthographic()) vColor.a *= smoothstep(0.25, 1.0, depth / max(size, 0.05));
	vAcross = vec2(side, along);
	vDepth = vec2(depth, EM.Look.z > 0.0 ? 1.0 / EM.Look.z : 0.0);
	vec4 clip = F.ViewProj * vec4(p + across * side * width, 1.0);
	gl_Position = clip + vec4(F.Jitter.xy * clip.w, 0.0, 0.0);
}
