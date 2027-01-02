// What a drop leaves in the cells around it
void Leave(Drop d) {
	mat3 change = mat3(d.Way.w, d.B.x, d.B.y, d.B.z, d.B.w, d.C.x, d.C.y, d.C.z, d.C.w);   // columns: of x, of y, of z
	vec3 x = d.At.xyz;
	for (int a = 0; a < 4; a++) {
		// (the last one: weight at the middle of the cells)
		vec3 at = x - 0.5;
		if (a < 3) at[a] += 0.5;
		ivec3 lo = ivec3(floor(at));
		vec3 f = at - vec3(lo);
		for (int i = 0; i < 8; i++) {
			ivec3 o = ivec3(i & 1, i >> 1 & 1, i >> 2), c = lo + o;
			if (any(lessThan(c, ivec3(0))) || any(greaterThan(c, D.Size.xyz))) continue;
			vec3 w3 = mix(1.0 - f, f, vec3(o));
			float w = w3.x * w3.y * w3.z;
			int cell = At(c) * kLeft;
			if (a == 3) { atomicAdd(Left[cell + 7], int(w * kFixed)); continue; }
			float speed = d.Way[a] + dot(change[a], vec3(o) - f);
			atomicAdd(Left[cell + 2 * a], int(w * speed * kFixed));
			atomicAdd(Left[cell + 2 * a + 1], int(w * kFixed));
		}
	}
	ivec3 c = ivec3(floor(x));
	if (InBox(c)) atomicAdd(Left[At(c) * kLeft + 6], 1);
}
