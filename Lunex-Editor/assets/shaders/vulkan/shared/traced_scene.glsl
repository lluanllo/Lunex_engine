// An object as the rays find it (GPUInstance of Renderer/Vulkan/PathTracer), and the buffers it points to.
// Needs buffer_reference(2) and scalar_block_layout

struct Vertex { vec3 P; vec3 N; vec2 UV; vec3 T; vec3 B; int E; vec2 UV1; vec4 C; };   // = Vertex of Mesh.h
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer VertexRef { Vertex v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer IndexRef { uvec3 i[]; };
// Aligned: a vec4 is one load, not four
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer ParamRef { vec4 v[]; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer CdfRef { float c[]; };   // of the triangles; then, for as many equal parts of [0, 1), where the search starts (integers)

struct Instance {
	mat4 Model; mat4 ModelInv; mat4 PrevModel;
	VertexRef Vertices; IndexRef Indices; VertexRef PrevVertices; ParamRef Params; CdfRef Cdf;
	int Material; int Entity; int Light; int Group;
	uint Tex[12];
	float Identity; float Pad;   // the same on every frame (history of other objects is not reused) | 1 = may emit, 2 = focuses light, 4 = moves around
};
