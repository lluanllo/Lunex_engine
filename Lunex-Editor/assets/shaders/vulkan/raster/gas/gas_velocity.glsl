// Velocity on the faces of the cells, read at any position (cells): one component at a time, each has its own faces
vec3 VelocityAt(sampler3D v, vec3 g) {
	vec3 n = 1.0 / vec3(D.Size.xyz);
	return vec3(texture(v, (g + vec3(0.5, 0.0, 0.0)) * n).x, texture(v, (g + vec3(0.0, 0.5, 0.0)) * n).y, texture(v, (g + vec3(0.0, 0.0, 0.5)) * n).z);
}
// Where the gas at g was a step before (midpoint)
vec3 Back(sampler3D v, vec3 g, float cellsPerSpeed) {
	vec3 middle = g - 0.5 * cellsPerSpeed * VelocityAt(v, g);
	return g - cellsPerSpeed * VelocityAt(v, middle);
}
