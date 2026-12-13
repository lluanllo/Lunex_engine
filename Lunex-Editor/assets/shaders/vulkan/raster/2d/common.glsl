// Renderer2D:
// Renderer2D batches (own layout: set 0 = 32 textures, view-projection in push constants)

#version 450
layout(push_constant) uniform Push2D { mat4 ViewProj; } P2;
