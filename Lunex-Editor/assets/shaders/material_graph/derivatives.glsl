// Screen derivatives of a material graph, without those of the card (which compare the pixels of a 2x2 block: an edge
// between two blocks is missed, and one inside is seen twice): the graph runs shifted one pixel in x and in y, then at
// the point itself
// Needs: gPass (0, 1: shifted; 2: the point) and gSlot (0 before each run)
vec4 gDeriv[24];
int lnxSlot() { int s = min(gSlot, 23); gSlot++; return s; }
vec4 lnxDerivative(vec4 v, int axis) {
	int s = lnxSlot();
	if (gPass == axis) { gDeriv[s] = v; return vec4(0.0); }
	return gPass == 2 ? gDeriv[s] - v : vec4(0.0);
}
float lnxDx(float v) { return lnxDerivative(vec4(v), 0).x; }
vec2 lnxDx(vec2 v) { return lnxDerivative(vec4(v, 0.0, 0.0), 0).xy; }
vec3 lnxDx(vec3 v) { return lnxDerivative(vec4(v, 0.0), 0).xyz; }
vec4 lnxDx(vec4 v) { return lnxDerivative(v, 0); }
float lnxDy(float v) { return lnxDerivative(vec4(v), 1).x; }
vec2 lnxDy(vec2 v) { return lnxDerivative(vec4(v, 0.0, 0.0), 1).xy; }
vec3 lnxDy(vec3 v) { return lnxDerivative(vec4(v, 0.0), 1).xyz; }
vec4 lnxDy(vec4 v) { return lnxDerivative(v, 1); }
float lnxFw(float v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec2 lnxFw(vec2 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec3 lnxFw(vec3 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
vec4 lnxFw(vec4 v) { return abs(lnxDx(v)) + abs(lnxDy(v)); }
#define dFdx lnxDx
#define dFdy lnxDy
#define fwidth lnxFw
#define dFdxFine lnxDx
#define dFdyFine lnxDy
#define dFdxCoarse lnxDx
#define dFdyCoarse lnxDy
#define fwidthFine lnxFw
#define fwidthCoarse lnxFw
