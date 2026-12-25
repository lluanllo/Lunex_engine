// GPU particles (SceneRenderer/Particles/GpuParticles): what the compute steps and the sprites share

#include "../lib/frame.glsl"

const float kTau = 6.28318530718;
const uint kBins = 16384u, kBlock = 256u;   // depth bins of the sort, and how many each block of them has
const uint kNotDrawn = 0xffffffffu;

struct Emitter {
	mat4 World, PrevWorld, Inverse;
	vec4 StartColor, MidColor, EndColor;   // rgb times the intensity. MidColor.a: its alpha, its moment is in Look.w
	vec4 Life;         // life min, max; speed min, max
	vec4 Size;         // min, max, scale at the end, stretch by speed
	vec4 Look;         // fade in (share of the life), break up, softness, moment of the middle color (0 = none)
	vec4 Spin;         // radians per second min, max; velocity taken from the emitter; radius of a collision (of the size)
	vec4 Shape;        // 0 point 1 sphere 2 box 3 cone; radius; cone angle; 1 = world space
	vec4 Box;          // size
	vec4 Forces;       // gravity y, drag, bounce, height of the ground
	vec4 Turbulence;   // strength, features per unit, speed
	vec4 Sheet;        // columns, rows, times played, 1 = starts at any frame
	vec4 Time;         // seconds of this step, seconds since it started; radians they are born turned min, max
	ivec4 Ring;        // first born, how many, capacity, slots that can hold a living one (the new ones are the last of them)
	ivec4 Flags;       // 1 ground 2 scene 4 lit 8 additive 16 texture; entity; seed; born before
};
const int kGround = 1, kScene = 2, kLit = 4, kAdditive = 8, kTexture = 16;

struct Particle {
	vec4 PosAge;
	vec4 VelLife;
	vec4 Look;   // size, angle, spin, random number
};

#ifdef COMPUTE
#define PARTICLE_ACCESS
#else
#define PARTICLE_ACCESS readonly
#endif
layout(set = 1, binding = 0, std430) readonly buffer Emitters { Emitter Emit[]; };
layout(set = 1, binding = 1, std430) PARTICLE_ACCESS buffer Particles { Particle Part[]; };
layout(set = 1, binding = 2, std430) PARTICLE_ACCESS buffer DrawOrder { uint Order[]; };   // slots, the farthest first
#ifdef COMPUTE
layout(set = 1, binding = 3, std430) buffer Work {
	uint Vertices, Instances, FirstVertex, FirstInstance;   // VkDrawIndirectCommand
	uint Alive, Pad0, Pad1, Pad2;
	uint Blocks[kBins / kBlock];
	uint Bins[kBins];
} W;
layout(set = 1, binding = 4, std430) buffer DepthKeys { uint Keys[]; };
#endif
layout(set = 1, binding = 5, std430) PARTICLE_ACCESS buffer ParticleLight { vec4 Lit[]; };
layout(set = 1, binding = 6) uniform sampler2D uDepth;
#ifndef COMPUTE
layout(set = 1, binding = 7) uniform sampler2D uSprite;
layout(set = 1, binding = 8) uniform sampler2D uNoise;
#endif
layout(push_constant) uniform Params { ivec4 Info; } PP;   // emitter, step (prefix.comp), 1 = depth holds GL z
#define EM Emit[PP.Info.x]

bool Has(int flag) { return (EM.Flags.x & flag) != 0; }
vec3 WorldOf(vec2 uv, float d) {
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, PP.Info.z != 0 ? d * 2.0 - 1.0 : d, 1.0);
	return w.xyz / w.w;
}
// The particles that can be alive, the oldest first: index in 0..Ring.w
uint SlotOf(uint i) { return (uint(EM.Ring.x + EM.Ring.y + EM.Ring.z - EM.Ring.w) + i) % uint(EM.Ring.z); }
bool IsOrthographic() { return F.Proj[3][3] > 0.5; }
// View depth of what the depth buffer holds
float ViewDepthOf(float d) {
	float z = PP.Info.z != 0 ? d * 2.0 - 1.0 : d;
	return IsOrthographic() ? (F.Proj[3][2] - z) / F.Proj[2][2] : F.Proj[3][2] / (z + F.Proj[2][2]);
}
float ViewDepth(vec3 p) { return -(F.View * vec4(p, 1.0)).z; }
vec3 WorldPosition(Particle p) { return EM.Shape.w > 0.5 ? p.PosAge.xyz : (EM.World * vec4(p.PosAge.xyz, 1.0)).xyz; }
vec3 WorldVelocity(Particle p) { return EM.Shape.w > 0.5 ? p.VelLife.xyz : mat3(EM.World) * p.VelLife.xyz; }
float SizeAt(Particle p, float t) { return p.Look.x * mix(1.0, EM.Size.z, t); }
vec4 ColorAt(float t) {
	float m = EM.Look.w;
	vec4 c = m <= 0.0 ? mix(EM.StartColor, EM.EndColor, t)
		: t < m ? mix(EM.StartColor, EM.MidColor, t / m) : mix(EM.MidColor, EM.EndColor, (t - m) / max(1.0 - m, 1e-4));
	if (EM.Look.x > 0.0) c.a *= smoothstep(0.0, EM.Look.x, t);
	return c;
}
