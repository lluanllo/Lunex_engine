// The walls of the gas: what each face of a cell lets through. tB = velocity to correct, tC = solids (their velocity, w 1 inside)
bool IsOpen(int axis, int side) { return (D.Counts.z & (1 << (2 * axis + side))) != 0; }
// Velocity through the lower face of c along a (c[a] may be Size[a]: the upper side of the box). fixedByWall: nothing
// but a solid or a closed side decides it
float FaceVelocity(ivec3 c, int a, out bool fixedByWall) {
	fixedByWall = true;
	ivec3 before = c;
	before[a]--;
	bool first = c[a] == 0, last = c[a] == D.Size[a];
	if (first || last) {
		ivec3 inside = last ? before : c;
		vec4 solid = texelFetch(tC, inside, 0);
		if (solid.w > 0.5) return solid[a];
		if (!IsOpen(a, last ? 1 : 0)) return 0.0;
		fixedByWall = false;
		return texelFetch(tB, inside, 0)[a];   // (it leaves as it came: the grid keeps no upper side)
	}
	vec4 here = texelFetch(tC, c, 0), there = texelFetch(tC, before, 0);
	if (here.w > 0.5 && there.w > 0.5) return 0.5 * (here[a] + there[a]);
	if (here.w > 0.5) return here[a];
	if (there.w > 0.5) return there[a];
	fixedByWall = false;
	return texelFetch(tB, c, 0)[a];
}
