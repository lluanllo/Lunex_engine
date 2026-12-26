// What a lighting shader of the user (shader lighting;) works with. It goes in just before the renderer adds up the
// lights. Every function is optional; the renderer keeps its own for those that are not there:
//
//   vec3 light(Surface s, LightRay l)                        what one light adds to a surface
//   vec3 ambient(Surface s, vec3 around, vec3 reflected)     what comes from everywhere else
//   vec3 finish(Surface s, vec3 color)                       after all of it, before what the surface gives off itself
//
// The renderer defines LNX_SMITH, the visibility of its own specular light.
#include "common.glsl"

struct Surface {
	vec3 Position;     // in the world
	vec3 Normal;
	vec3 View;         // towards the camera
	vec3 Color;        // of its matter (metals too)
	vec3 Specular;     // what it reflects seen from the front
	float Metallic;
	float Roughness;
	float Occlusion;   // 1 = open, 0 = in a crease
	vec2 Pixel;        // of the image: for lines and dots
};
struct LightRay {
	vec3 Direction;    // towards the light
	vec3 Color;        // what a white, matte surface that faces it gives back
	float Shadow;      // 0 = in the shadow
	int Type;          // one of these
};
const int SUN = 0, POINT = 1, SPOT = 2, AREA = 3;

// The light of the engine: matte light and highlight of a surface (no coat, no sheen, no stretched highlights)
vec3 StandardLight(Surface s, LightRay l) {
	float facing = dot(s.Normal, l.Direction);
	if (facing <= 0.0) return vec3(0.0);
	vec3 h = normalize(s.View + l.Direction);
	float seen = max(dot(s.Normal, s.View), 1e-4), nh = max(dot(s.Normal, h), 0.0);
	vec3 mirror = F_Schlick(max(dot(s.View, h), 0.0), s.Specular);
	vec3 highlight = D_GGX(nh, s.Roughness) * LNX_SMITH(seen, facing, s.Roughness) * mirror * SpecularEnergy(s.Specular, s.Roughness, seen);
	return ((1.0 - mirror) * (1.0 - s.Metallic) * s.Color + highlight * PI) * l.Color * facing * l.Shadow;
}
