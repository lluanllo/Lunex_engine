// Vertex: the box of a decal (lib/decal.glsl), its faces seen from inside: what is in front of the far ones may be in it

#include "../lib/common.glsl"
struct Decal { mat4 World, Inverse; vec4 Tint, Fade; ivec4 Ids; };
layout(set = 3, binding = 3, std430) readonly buffer Decals { Decal D[]; };
layout(location = 0) flat out int vDecal;

// Corners: bit 0 = x, 1 = y, 2 = z
const int kFaces[36] = int[](1,3,7, 1,7,5, 0,4,6, 0,6,2, 2,6,7, 2,7,3, 0,1,5, 0,5,4, 4,5,7, 4,7,6, 0,2,3, 0,3,1);

void main() {
	vDecal = P.Entity;
	mat4 world = D[vDecal].World;
	int corner = gl_VertexIndex % 3;
	bool mirrored = determinant(mat3(world)) < 0.0;
	int c = kFaces[gl_VertexIndex - corner + (mirrored ? corner : 2 - corner)];
	vec4 clip = F.ViewProj * (world * vec4(vec3(c & 1, (c >> 1) & 1, c >> 2) - 0.5, 1.0));
	gl_Position = clip + vec4(F.Jitter.xy * clip.w, 0.0, 0.0);
}
