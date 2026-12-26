// What the force fields of the scene do at a point: the same as Physics/Fields/ForceField.cpp (change both).
// Start from kNoEffect and add each field to it

struct ForceField {
	mat4 ToArea;     // from the world to its unit shape (-0.5..0.5)
	vec4 Axis;       // w: 0 wind 1 push 2 attract 3 vortex 4 turbulence 5 thick
	vec4 Middle;     // w: 0 everywhere 1 box 2 sphere 3 cone
	vec4 Power;      // strength; pull and lift of a vortex; falloff
	vec4 Gust;       // share of the gusts, features per metre, seconds
};
struct FieldEffect { vec3 Air; float Blow; vec3 Push; float Thick; };

float FieldWeight(ForceField f, vec3 p) {
	int area = int(f.Middle.w);
	if (area == 0) return 1.0;
	vec3 q = 2.0 * (f.ToArea * vec4(p, 1.0)).xyz;
	float d;
	if (area == 1) d = max(abs(q.x), max(abs(q.y), abs(q.z)));
	else if (area == 2) d = length(q);
	else {
		float along = 0.5 - 0.5 * q.z;
		if (along < 0.0) return 0.0;
		d = max(along, length(q.xy) / mix(0.34, 1.0, along));
	}
	return d >= 1.0 ? 0.0 : mix(1.0, 1.0 - d, f.Power.w);
}
float FieldGust(ForceField f, vec3 p) {
	float k = 6.2831853 * f.Gust.y, w = k * max(abs(f.Power.x), 1.0) * 0.6, t = f.Gust.z;
	float along = dot(p, f.Axis.xyz) * k;
	vec3 side = (p - f.Axis.xyz * dot(p, f.Axis.xyz)) * k;
	return 0.5 * sin(along - w * t + 0.7 * sin(side.x + side.z)) + 0.3 * sin(along * 0.37 - w * 0.41 * t + side.y + 1.3)
		+ 0.2 * sin(along * 2.3 - w * 2.1 * t + side.x * 1.7 - side.z * 1.1 + 4.1);
}
vec3 FieldFlow(vec3 a) { return vec3(sin(a.z) + 0.8 * cos(a.y), 0.9 * sin(a.x) + cos(a.z), 0.8 * sin(a.y) + 0.9 * cos(a.x)); }
vec3 FieldEddies(vec3 q, float t) {
	vec3 r = vec3(0.8 * q.x + 0.6 * q.z, q.y, 0.8 * q.z - 0.6 * q.x);
	vec3 s = FieldFlow(r * 2.17 - vec3(0.53, -0.37, 0.41) * t);
	return 0.55 * FieldFlow(q + vec3(0.31, 0.23, -0.27) * t) + 0.35 * vec3(0.8 * s.x - 0.6 * s.z, s.y, 0.6 * s.x + 0.8 * s.z);   // (turned back)
}

const FieldEffect kNoEffect = FieldEffect(vec3(0.0), 0.0, vec3(0.0), 0.0);
void AddField(ForceField f, vec3 p, inout FieldEffect e) {
	float w = FieldWeight(f, p);
	if (w <= 0.0) return;
	int kind = int(f.Axis.w);
	vec3 axis = f.Axis.xyz, to = p - f.Middle.xyz;
	float strength = f.Power.x * w;
	if (kind == 0) { e.Air += axis * strength * (1.0 + f.Gust.x * FieldGust(f, p)); e.Blow = 1.0; }
	else if (kind == 1) e.Push += axis * strength;
	else if (kind == 2) {
		float r = length(to);
		if (r > 1e-4) e.Push -= to / r * strength * min(r * 4.0, 1.0);
	}
	else if (kind == 3) {
		vec3 o = to - axis * dot(to, axis);
		float r = length(o);
		vec3 away = r > 1e-4 ? o / r : vec3(0.0);
		e.Air += (cross(axis, away) * strength - away * f.Power.y * w) * min(r * 2.0, 1.0) + axis * f.Power.z * w;
		e.Blow = 1.0;
	}
	else if (kind == 4) { e.Air += FieldEddies(to * 6.2831853 * f.Gust.y, f.Gust.z * 2.0) * strength; e.Blow = 1.0; }
	else e.Thick += max(strength, 0.0);
}
vec3 FieldMove(FieldEffect e, vec3 v, float follow, float dt) {
	v += e.Push * dt;
	if (e.Blow > 0.0) v += (e.Air - v) * (1.0 - exp(-follow * e.Blow * dt));
	return v * exp(-e.Thick * dt);
}
