// What a surface shader of the user (shader surface;) works with: void surface(inout Material m). It is a node of the
// material graphs (Shader File), so it runs wherever they do: raster, path tracer and previews, on every graphics API
#ifndef LNX_STYLE_SURFACE
#define LNX_STYLE_SURFACE
#include "tools.glsl"
struct LnxMaterial {
	// To read
	vec2 UV;
	vec3 Position;       // in the world
	vec3 LocalPosition;  // in the mesh
	vec3 View;           // towards the camera
	// To write
	vec3 Color;
	vec3 Normal;         // comes with that of the mesh
	vec3 Emission;
	float Metallic;
	float Roughness;
	float Alpha;
	float Occlusion;
};
float LnxTime = 0.0;
#endif
#define Time LnxTime
#define CameraPosition LNX_CAMERAPOS
#define Material LnxMaterial
#include "names.glsl"
