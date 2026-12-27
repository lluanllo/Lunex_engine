// Light that reaches a point in the air (fog, smoke) and turns toward the viewer.
// Needs frame.glsl and shading.glsl

// Henyey-Greenstein: share of the light that turns by acos(c) (c = 1 keeps going forward)
float Phase(float c, float g) {
	float g2 = g * g;
	return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}

// What comes to p from everywhere (the phase spreads it over every direction). From the light probes where they are
// ready: the sky only through openings, and what the surfaces send; two opposite sides of p add up to all of it. Else
// the blurriest mip of the environment, indoors too
vec3 AirAmbient(vec3 p) {
	vec3 sky = SkySeen(vec3(0.0, 1.0, 0.0), F.EnvParams.w);
	if (F.ProbeGrid.w < 0.5) return sky;
	const vec3 axis = vec3(0.57735);   // (as far from up as from the sides: neither counts more)
	vec3 a, b;
	vec4 reflected;
	float ta = ProbeLight(p, axis, vec3(0.0), axis, a, reflected), tb = ProbeLight(p, -axis, vec3(0.0), -axis, b, reflected);
	return 0.5 * (mix(sky, a, ta) + mix(sky, b, tb));
}

// Light arriving at p from the lights (with the phase toward the viewer along rd). piece: the piece of view ray p
// stands for, from p - rd * piece.x to p + rd * piece.y, piece.z the square of its width; 0 for a point.
// Next to a lamp one point of a long piece would find the lamp or miss it: there each light is taken at a point of
// its own, chosen by how much of its 1 / distance^2 falls on it (equiangular sampling), as far along as p is
// gAirFrom: where the light of the last LightAt came from, each light by its brightness
vec3 gAirFrom;
vec3 LightAt(vec3 p, vec3 rd, float g, vec3 piece) {
	gAirFrom = vec3(0.0);
	float len = piece.x + piece.y;
	vec3 sum = vec3(0.0);
	uint firstLight;
	int lightCount = ClusterLights(p, firstLight);   // p is on a view ray: on screen
	for (int k = 0; k < lightCount; k++) {
		int i = ClusterLight(firstLight, k);
		Light l = L[i];
		int type = int(l.DirType.w);
		vec3 Ld, q = p;
		float att = 1.0, dist = 1e4;
		if (type == 0) {
			Ld = normalize(-l.DirType.xyz);
			if (i == F.Counts.z && F.ShadowParams.x > 0.5) att = SunShadowTap(p);
			att *= CloudShadow(i, p) * SmokeShadow(i, p);
		}
		else {
			vec3 d = l.PosRange.xyz - p;
			dist = length(d);
			float inverseSquare = 1.0 / (dist * dist + piece.z + 1e-4);
			if (dist < 4.0 * len) {
				float along = dot(d, rd), h = sqrt(max(dist * dist - along * along, 0.0) + piece.z + 1e-4);
				float from = atan((-piece.x - along) / h), to = atan((piece.y - along) / h);
				q = p + rd * (along + h * tan(mix(from, to, piece.x / len)));
				d = l.PosRange.xyz - q;
				dist = length(d);
				inverseSquare = (to - from) / (h * len);
			}
			float range = max(l.PosRange.w, 1e-3);
			float x = dist / range;
			if (x >= 1.0) continue;
			Ld = d / max(dist, 1e-4);
			// Same falloff as the surfaces (emissive boxes taken as points at their center)
			att = clamp(1.0 - x * x * x * x, 0.0, 1.0);
			att = att * att * inverseSquare / max(range * range * 0.01, 1.0);
			if (type == 2) {
				float k = clamp((dot(-Ld, normalize(l.DirType.xyz)) - l.Cone.y) / max(l.Cone.x - l.Cone.y, 1e-4), 0.0, 1.0);
				att *= k * k * (3.0 - 2.0 * k);
			}
			if (att > 1e-5 && l.Cone.z >= 0.0) att *= LocalShadowTap(int(l.Cone.z), type, q, l.PosRange.xyz);
		}
		if (att <= 1e-5) continue;
		att *= VolumeShadow(q, Ld, dist);
		vec3 light = l.Color.rgb * l.Color.w * att * Phase(dot(rd, Ld), g);
		sum += light;
		gAirFrom += Ld * (light.r + light.g + light.b);
	}
	return sum;
}
