// Clusters of the meshes (Renderer/Lod/MeshClusters.h) and what the GPU needs to choose them
// (Renderer/Vulkan/SceneRenderer/Geometry/ClusterCulling.cpp)

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

struct Cluster { vec4 Bounds; vec4 Own; vec4 Coarser; float OwnError; float CoarserError; uint FirstIndex; uint IndexCount; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer ClusterData { Cluster C[]; };

// = VkDrawIndexedIndirectCommand, and which cluster of the mesh it is
struct DrawCommand { uint IndexCount; uint InstanceCount; uint FirstIndex; int VertexOffset; uint FirstInstance; uint Id; };

const float kNoError = 3.402823466e38;   // CoarserError of the last ones: nothing replaces them
