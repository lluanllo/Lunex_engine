// Rays of the traced reflections (Renderer/Vulkan/SceneRenderer/Lighting/TracedReflections): raster/reflections/rays.comp writes
// one for each of their pixels, pathtracer/rt/reflection.rgen follows it, raster/reflections/shade.comp lights what it found.
// Needs GL_EXT_scalar_block_layout

struct ReflectRay {
	vec3 O;
	uint D;          // octahedral, 2 x 16 bits
	float Rough;     // of the surface that reflects; < 0: no ray here
	uint Seed;
};

const float REFLECT_NOTHING = -2.0, REFLECT_SKY = -1.0;
struct ReflectHit {
	uvec2 Light;     // half floats: what the surface sends without its ambient light
	vec3 P;
	float T;         // length of the way there; REFLECT_NOTHING, REFLECT_SKY
	uint N, R;       // its normal, and where it reflects itself (as ReflectRay::D)
	uint Diffuse, Specular;   // what it does with the ambient light, 4 x 8 bits (Specular.a: roughness)
};
