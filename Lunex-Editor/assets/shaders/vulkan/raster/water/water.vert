// Vertex: a sheet of water. Its vertices are read by their number: two triangles for each cell

#include "../lib/frame.glsl"
#define WATER_VERTEX
#include "../../../shared/water.glsl"
layout(set = 1, binding = 0, std430) readonly buffer WaterSheetData { WaterLook Look; WaterVertex Vert[]; };

layout(location = 0) out vec3 vPos;
layout(location = 1) out vec3 vAcross;
layout(location = 2) out vec3 vAlong;
layout(location = 3) out vec4 vAt;       // metres across and along, m/s across and along
layout(location = 4) out vec3 vFoam;     // foam, depth, metres to an end

vec3 At(ivec2 c) {
	if (Look.Grid.z == 1) c.x = (c.x + Look.Grid.x - 1) % (Look.Grid.x - 1);   // (its last line of vertices is the first one)
	c = clamp(c, ivec2(0), Look.Grid.xy - 1);
	return Vert[c.y * Look.Grid.x + c.x].Position.xyz;
}

void main() {
	ivec2 c = WaterCorner(gl_VertexIndex, Look.Grid);
	WaterVertex v = Vert[c.y * Look.Grid.x + c.x];
	vPos = v.Position.xyz;
	vAcross = At(c + ivec2(1, 0)) - At(c - ivec2(1, 0));
	vAlong = At(c + ivec2(0, 1)) - At(c - ivec2(0, 1));
	vAt = vec4(float(c.x) * Look.More.z, v.Flow.z, v.Flow.xy);
	vFoam = vec3(v.Position.w, v.Flow.w, WaterEnds(c, Look.Grid, Vert[Look.Grid.x].Flow.z - Vert[0].Flow.z));
	gl_Position = F.ViewProj * vec4(vPos, 1.0);
	gl_Position.xy += F.Jitter.xy * gl_Position.w;
}
