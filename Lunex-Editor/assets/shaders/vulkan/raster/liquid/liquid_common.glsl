// What every step of a liquid shares (Renderer/Vulkan/SceneRenderer/Liquid/LiquidSimulation). Drops carry the liquid, its
// speed and how that changes around them (APIC); a grid of D.Size cells makes it free of divergence. The speed is on the
// lower faces of the cells, m/s in the grid's axes; g = position in cells. The box and its shapes are those of a gas domain.
#define GAS_BRICKS readonly
#include "../gas/gas_common.glsl"

struct Drop {
	vec4 At;     // cells, w foam (0..1) + how full it is around it (0..15). Below 0: free
	vec4 Way;    // speed, and the change of its x along x
	vec4 B, C;   // the rest: dx/dy, dx/dz, dy/dx, dy/dy | dy/dz, dz/dx, dz/dy, dz/dz (m/s per cell)
};
const float kFixed = 32768.0;      // speed and share of a drop, as integers
const float kFull = 8.0;           // drops in a full cell
const int kLeft = 8;               // integers of a cell: speed and weight for each axis, drops, weight at its middle
const float kAir = 0.0, kLiquid = 1.0, kSolid = 2.0, kAround = 4.0;

#ifndef LIQUID_DROPS
#define LIQUID_DROPS
#endif
#ifndef LIQUID_STATE
#define LIQUID_STATE
#endif
layout(set = 1, binding = 13, std430) LIQUID_DROPS buffer Drops { Drop P[]; };
layout(set = 1, binding = 14, std430) buffer LeftBuffer { int Left[]; };
layout(set = 1, binding = 15, std430) buffer SpeedBuffer { vec4 U[]; };      // w bits: 1, 2, 4 known on that axis, 8, 16, 32 held by a solid
layout(set = 1, binding = 16, std430) buffer OtherBuffer { vec4 U2[]; };
layout(set = 1, binding = 17, std430) buffer PressureBuffer { float Press[]; };
layout(set = 1, binding = 18, std430) buffer CellBuffer { vec2 Cell[]; };    // what has to go out of it, kind (kAround and up: liquid, plus what is around it)
layout(set = 1, binding = 19, std430) LIQUID_STATE buffer StateBuffer {
	uint Args[4];          // dispatch over the slots in use, w how many there are
	uint DrawArgs[4];      // vertices of the drops alive
	int Free;              // slots on the list
	uint Alive, Every, Pad;   // Every: one drop of so many gives its shadow
	uint WetArgs[4];       // dispatch over the cells between Lo and Hi, two by two along x
	uint ShadowArgs[4];
	uint Lo[4], Hi[4];     // of the cells with liquid
} S;
layout(set = 1, binding = 20, std430) buffer FreeBuffer { uint FreeSlot[]; };
layout(set = 1, binding = 24, std430) LIQUID_STATE buffer LiveBuffer { uint Live[]; };    // the slots of the drops alive, one after another

// D.Liquid: 0 gravity, viscosity (m2/s), friction on solids, most drops | 1 light stopped per meter, w index of refraction
// 2 color of what scatters in it, w how much per meter | 3 light it gives, w roughness | 4 foam (below 0: the crust instead, how much of it a second), seconds it lasts, entity, size of a drop
// 5 color of the obstacles of the graph, w how opaque they are (0: not drawn)

ivec3 GridSize() { return D.Size.xyz + 1; }   // (one more: the faces of the far walls)
int At(ivec3 c) { ivec3 n = GridSize(); return (c.z * n.y + c.y) * n.x + c.x; }
bool InBox(ivec3 c) { return all(greaterThanEqual(c, ivec3(0))) && all(lessThan(c, D.Size.xyz)); }
// Outside: a wall, or the air where that side is open
float KindOutside(ivec3 c) {
	for (int a = 0; a < 3; a++) {
		if (c[a] < 0) return (D.Counts.z >> (2 * a) & 1) != 0 ? kAir : kSolid;
		if (c[a] >= D.Size[a]) return (D.Counts.z >> (2 * a + 1) & 1) != 0 ? kAir : kSolid;
	}
	return kAir;
}
float KindOf(float y) { return y >= kAround ? kLiquid : y; }
float KindAt(ivec3 c) { return InBox(c) ? KindOf(Cell[At(c)].y) : KindOutside(c); }
ivec3 Axis(int a) { return ivec3(a == 0, a == 1, a == 2); }
