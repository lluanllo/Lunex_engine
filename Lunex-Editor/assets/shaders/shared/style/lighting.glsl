// What a lighting shader of the user (shader lighting;) works with. It goes in just before the renderer adds up the
// lights. Every function is optional; the renderer keeps its own for those that are not there:
//
//   vec3 light(Surface s, LightRay l)                        what one light adds to a surface
//   vec3 ambient(Surface s, vec3 around, vec3 reflected)     what comes from everywhere else
//   vec3 finish(Surface s, vec3 color)                       after all of it, before what the surface gives off itself
//   vec3 water(Water w)                                      how water looks (its light is that of the ones above)
//   vec4 smoke(Smoke s)                                      smoke, fire and particles: color and how solid it is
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
struct Water {
	vec3 Position;
	vec3 Normal;       // with its small waves
	vec3 Up;           // without them
	vec3 View;         // towards the camera
	vec3 Color;        // of what floats in it
	vec3 Lit;          // what a white surface there gives back, with every light
	vec3 Behind;       // what is seen through it
	vec3 Through;      // how much of that gets here: 1 = clear or thin, 0 = deep
	vec3 Reflected;    // what it mirrors
	float Fresnel;     // how much of a mirror it is seen from here
	vec3 FoamColor;
	float Foam;        // 0 = none, 1 = nothing but foam
	float Depth;       // metres to the bottom
	vec2 At;           // metres across and along it
	vec2 Flow;         // metres per second
	vec2 Pixel;
};
struct Smoke {
	vec3 Position;
	vec3 View;
	vec3 Color;        // lit
	float Opacity;     // 0 = nothing, 1 = solid
	float Fire;        // how much of its color is light of its own: 1 = a flame, a spark
	vec2 Pixel;
};

// How the engine puts water together
vec3 StandardWater(Water w) {
	vec3 matter = mix(w.Color * (1.0 - w.Through), w.FoamColor * 0.75, w.Foam) * w.Lit;
	return matter + mix(w.Behind * w.Through, w.Reflected, w.Fresnel) * (1.0 - w.Foam);
}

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
