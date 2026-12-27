// What every step of a gas domain shares (Renderer/Vulkan/SceneRenderer/Gas/GasSimulation): its data and its images.
// Two grids over one box: velocity and pressure in D.Size cells, on the faces of the cells (u of cell c is on its
// lower x face); the medium in voxels of half their side. g = position in cells, from 0 to D.Size.
// Medium: x temperature (1 = the flame's), y fuel, z smoke, w fuel burnt per second

const int kMaxSources = 16, kMaxSolids = 64, kBrick = 8;
const float kPi = 3.14159265;
const float kSplatShare = 1024.0, kSplatSpeed = 256.0;   // what particles leave in a cell, as integers

// One of particles (Shape.w 3): ToShape from their positions to cells; Shape.x cells of gas around each; Velocity.x share
// of theirs, y seconds they moved; Noise the first slot, how many, how many there are in all
#include "../../shared/force_field.glsl"
struct GasSource {
	mat4 ToShape;      // from cells to the shape's axes, meters
	vec4 Shape;        // half size in meters, w 0 sphere, 1 box, 2 disc, 3 particles
	vec4 Feed;         // temperature, fuel, smoke, share given per second
	vec4 Velocity;     // of the gas, in the grid's axes (the entity's own included), w outward from the middle
	vec4 Noise;        // x how much of the shape it eats (meters), y features per meter, z seed
};
struct GasSolid {
	mat4 ToShape;      // from cells to the shape's axes, meters
	vec4 Shape;        // half size in meters, w 0 sphere, 1 box, 3 cylinder, 4 the box of a mesh that moves
	vec4 Velocity;     // of its middle, in the grid's axes
	vec4 Spin;         // in the grid's axes, radians per second
	vec4 Middle;       // in cells
};
layout(set = 1, binding = 0, std430) readonly buffer DomainData {
	mat4 ToWorld, ToGrid;    // of positions in cells
	ivec4 Size;              // cells, w how many bricks there are
	vec4 Step;               // seconds, side of a cell in meters, time, seed
	vec4 Burn;               // ignition, share per second, heat, soot
	vec4 Grow;               // expansion, cooling, share of the smoke lost per second, share of the speed of the wind taken per second
	vec4 Up;                 // against gravity in the grid's axes, w lift of the heat
	vec4 Wind;               // in the grid's axes, w weight of the smoke
	vec4 Eddies;             // swirl, turbulence (m/s2), its features per meter, how fast it changes
	ivec4 Counts;            // sources, solids, open sides (bits: -x +x -y +y -z +z), 1 = the solids have voxels too
	vec4 Smoke;              // color, light stopped per meter
	vec4 Fire;               // tint, brightness
	vec4 Look;               // kelvin of temperature 1, anisotropy, side of a step (voxels), most steps
	vec4 Sun;                // toward the sun in the grid's axes, w its light (-1: none)
	ivec4 Own;               // x the light its fire gives to the scene (-1: none), y force fields
	GasSource Sources[kMaxSources];
	GasSolid Solids[kMaxSolids];
	ForceField Fields[8];    // Own.y of them, in the world
} D;

// Which bricks have something: arguments of an indirect dispatch, what the stats step finds, then for each brick the
// steps it has left, whether it has gas, and the list of those to work on
layout(set = 1, binding = 1, std430) GAS_BRICKS buffer Bricks { uint Args[4]; vec4 Found[2]; uint W[]; } B;

layout(set = 1, binding = 2) uniform sampler3D tA;
layout(set = 1, binding = 3) uniform sampler3D tB;
layout(set = 1, binding = 4) uniform sampler3D tC;
layout(set = 1, binding = 5) uniform sampler3D tD;
layout(set = 1, binding = 6) uniform sampler3D tE;

ivec3 BrickGrid() { return D.Size.xyz * 2 / kBrick; }
int BrickOf(ivec3 b) { ivec3 n = BrickGrid(); return (b.z * n.y + b.y) * n.x + b.x; }
uint BrickAge(int i) { return B.W[i]; }
uint BrickInList(uint k) { return B.W[2 * D.Size.w + int(k)]; }
ivec3 BrickAt(int i) { ivec3 n = BrickGrid(); return ivec3(i % n.x, i / n.x % n.y, i / (n.x * n.y)); }

#include "../../shared/gas_look.glsl"
