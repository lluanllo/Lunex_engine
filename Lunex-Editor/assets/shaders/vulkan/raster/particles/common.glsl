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
	ivec4 Flags;       // 1 ground 2 scene 4 lit 8 additive 16 texture 32 program 64 trail 128 a model each 256 fields; entity; seed; born before
	ivec4 Trail;       // points of each one, where the last step began and how many it went on, bits: share of the next
	mat4 ToGas;        // from the world to the cells of the gas domain they are in
	vec4 Gas, Pull;    // cells of it (0: none), side of one in meters; x share of the gas's speed they take per second
};
const int kGround = 1, kScene = 2, kLit = 4, kAdditive = 8, kTexture = 16, kProgram = 32, kTrail = 64, kMesh = 128, kFields = 256;

struct Particle {
	vec4 PosAge;
	vec4 VelLife;
	uvec4 Look;  // size, angle at birth and spin (halves), tint, random number
};
float SizeOf(Particle q) { return uintBitsToFloat(q.Look.x); }
float AngleOf(Particle q) { vec2 a = unpackHalf2x16(q.Look.y); return a.x + a.y * q.PosAge.w; }
vec4 TintOf(Particle q) { return unpackUnorm4x8(q.Look.z); }
float RandomOf(Particle q) { return uintBitsToFloat(q.Look.w); }

struct Force { vec4 PosRadius, AxisVortex, Strength; };        // Strength: strength, pull, lift
struct BirthPlace { vec4 PosLife, VelSize; vec3 Normal; uint Color; };
const int kLifeSamples = 64, kMaxForces = 8;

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
	uint TrailVertices, TrailInstances, FirstTrailVertex, FirstTrail;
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
// What nodes gave the emitter (ParticleProgram): only when Has(kProgram)
layout(set = 1, binding = 9, std430) readonly buffer Program {
	vec4 WindJitter, Push;                    // speed of the air, radius of the disc around a birth; m/s2
	ivec4 Counts;                             // births, forces
	vec4 TrailShape;                          // seconds, width, width at the end (x the size of the particle)
	vec4 LifeColor[kLifeSamples];
	vec4 LifeSize[kLifeSamples / 4];
	Force Forces[kMaxForces];
	BirthPlace Births[];
} PG;
// The last places of each particle: a ring of Trail.x points, where it is now at the newest
layout(set = 1, binding = 10, std430) PARTICLE_ACCESS buffer Trails { vec4 Path[]; };
#ifdef FIELDS
#include "../../shared/force_field.glsl"
layout(set = 1, binding = 12, std430) readonly buffer ForceFields { ivec4 Count; ForceField Items[16]; } FF;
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
float LifeSizeAt(int i) { return PG.LifeSize[i >> 2][i & 3]; }
float SizeAt(Particle p, float t) {
	if (!Has(kProgram)) return SizeOf(p) * mix(1.0, EM.Size.z, t);
	float x = clamp(t, 0.0, 1.0) * float(kLifeSamples - 1);
	int i = min(int(x), kLifeSamples - 2);
	return SizeOf(p) * mix(LifeSizeAt(i), LifeSizeAt(i + 1), x - float(i));
}
vec4 ColorAt(float t) {
	if (Has(kProgram)) {
		float x = clamp(t, 0.0, 1.0) * float(kLifeSamples - 1);
		int i = min(int(x), kLifeSamples - 2);
		return mix(PG.LifeColor[i], PG.LifeColor[i + 1], x - float(i));
	}
	float m = EM.Look.w;
	vec4 c = m <= 0.0 ? mix(EM.StartColor, EM.EndColor, t)
		: t < m ? mix(EM.StartColor, EM.MidColor, t / m) : mix(EM.MidColor, EM.EndColor, (t - m) / max(1.0 - m, 1e-4));
	if (EM.Look.x > 0.0) c.a *= smoothstep(0.0, EM.Look.x, t);
	return c;
}
// The newest point of the ring of a trail
int TrailHead() { return (EM.Trail.y + EM.Trail.z) % EM.Trail.x; }
