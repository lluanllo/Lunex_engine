// The meshes drawn by clusters again over their image, for the editor: their wires, or a color for each cluster (GROUPS, with ADDRESSES)

#include "../lib/common.glsl"
#ifdef GROUPS
struct DrawCommand { uint IndexCount; uint InstanceCount; uint FirstIndex; int VertexOffset; uint FirstInstance; uint Id; };   // (geometry/clusters.glsl)
layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer CommandData { DrawCommand D[]; };
#endif

layout(location = 0) in vec3 aPos;
layout(location = 0) flat out uint vGroup;
void main() {
	Instance inst = Inst[DrawIds[gl_InstanceIndex]];
	vGroup = 0u;
#ifdef GROUPS
	vGroup = CommandData(floatBitsToUint(P.Model[0].xy)).D[gl_DrawID].Id;
#endif
	gl_Position = F.ViewProj * (inst.Model * vec4(aPos, 1.0));
	// (P.Entity: only that one)
	if (P.Entity >= 0 && inst.Ids.x != P.Entity) gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
}
