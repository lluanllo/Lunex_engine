// A vertex of a mesh as it is on the graphics card (GpuVertex.h). Needs scalar_block_layout

struct Vertex { vec3 P; uvec2 PackedN; uint PackedT; uint PackedB; vec2 UV; vec2 UV1; uvec2 PackedC; };

vec3 UnpackTangent(uint v) {
	return max(vec3(bitfieldExtract(int(v), 0, 10), bitfieldExtract(int(v), 10, 10), bitfieldExtract(int(v), 20, 10)) / 511.0, -1.0);
}
uint PackTangent(vec3 v) {
	ivec3 i = ivec3(round(clamp(v, -1.0, 1.0) * 511.0));
	return uint(i.x & 1023) | uint(i.y & 1023) << 10 | uint(i.z & 1023) << 20;
}
vec3 NormalOf(Vertex v) { return vec3(unpackSnorm2x16(v.PackedN.x), unpackSnorm2x16(v.PackedN.y).x); }
uvec2 PackNormal(vec3 n) { return uvec2(packSnorm2x16(n.xy), packSnorm2x16(vec2(n.z, 0.0))); }
vec4 ColorOf(Vertex v) { return vec4(unpackHalf2x16(v.PackedC.x), unpackHalf2x16(v.PackedC.y)); }
