// Mesh passes: the frame set (frame.glsl), bones, materials, refraction source and the draw push constants

#include "frame.glsl"
// Skinning matrices, then last frame's model matrices (P.PrevModel indexes them)
layout(set = 0, binding = 2, std430) readonly buffer Bones { mat4 B[]; };
struct Material { vec4 Albedo; vec4 Emission; vec4 Params; ivec4 Maps; ivec4 Maps2; vec4 UV; vec4 Subsurface; vec4 Extra; };
layout(set = 0, binding = 3, std430) readonly buffer Materials { Material M[]; };
// One per object drawn (GPUInstance). Ids: entity, bone offset, then PrevModel and PrevBones as in the push constants
struct Instance { mat4 Model; ivec4 Ids; };
layout(set = 0, binding = 20, std430) readonly buffer InstanceData { Instance Inst[]; };
// The frame's draw lists: gl_InstanceIndex (with the draw's first instance) -> index into Inst
layout(set = 0, binding = 21, std430) readonly buffer DrawList { uint DrawIds[]; };
layout(set = 0, binding = 6) uniform sampler2D uSceneColor;   // opaque scene (mipmapped) for refraction
layout(push_constant) uniform Push { mat4 Model; int Material; int Entity; int BoneOffset; int Skinned; int PrevModel; int PrevBones; } P;   // PrevModel / PrevBones: -1 = did not move
