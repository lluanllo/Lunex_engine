// The shapes of a simulation graph (Simulation/SimTypes.h, ShapeOp: change both): steps over a stack of distances
// Needs: D (gas_common.glsl), Noise

const int kShapeDepth = 8;

float SolidAt(ShapeOp o, vec3 g) {
	vec3 p = (o.ToShape * vec4(g, 1.0)).xyz;
	if (o.Extra.w > 0.0) {
		// (one that goes fast fills the way it makes in this step, not only where it is)
		vec3 way = mat3(o.ToShape) * o.Extra.xyz * (min(o.Extra.w, D.Step.x * 1.1) / D.Step.y);
		p += way * clamp(-dot(p, way) / max(dot(way, way), 1e-9), 0.0, 1.0);
	}
	vec3 h = o.Size.xyz;
	float d;
	int kind = int(o.Size.w);
	if (kind == 0) d = (length(p / h) - 1.0) * min(h.x, min(h.y, h.z));
	else if (kind == 1) { vec3 q = abs(p) - h + o.Mix.z; d = length(max(q, vec3(0.0))) + min(max(q.x, max(q.y, q.z)), 0.0) - o.Mix.z; }
	else if (kind == 2) { vec2 q = vec2((length(p.xz / h.xz) - 1.0) * min(h.x, h.z), abs(p.y) - h.y) + o.Mix.z; d = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - o.Mix.z; }
	else if (kind == 3) { float l = max(h.y - h.x, 0.0); p.y -= clamp(p.y, -l, l); d = length(p) - h.x; }
	else if (kind == 4) d = max(dot(normalize(vec2(2.0 * h.y, h.x)), vec2(length(p.xz), p.y - h.y)), -p.y - h.y);
	else d = length(vec2(length(p.xz) - h.x, p.y)) - h.y;
	return d * o.Mix.w;
}
float JoinOf(float a, float b, float k) {
	if (k <= 0.0) return min(a, b);
	float h = max(k - abs(a - b), 0.0) / k;
	return min(a, b) - h * h * k * 0.25;
}

// Meters to the surface at g (cells), negative inside; how fast what is nearest goes (m/s, the grid's axes)
float ShapesAt(int first, int count, vec3 g, out vec3 speed) {
	float s[kShapeDepth];
	int top = -1;
	float nearest = 1e9;
	speed = vec3(0.0);
	for (int i = first; i < first + count; i++) {
		ShapeOp o = D.Shapes[i];
		int kind = int(o.Size.w);
		if (kind <= 5) {
			float d = SolidAt(o, g);
			if (d < nearest) { nearest = d; speed = o.Extra.xyz; }
			if (o.Mix.y > 0.5 && top >= 0) s[top] = JoinOf(s[top], d, o.Mix.x);
			else if (top + 1 < kShapeDepth) s[++top] = d;
		}
		else if (top < 0) continue;
		else if (kind <= 10) {
			if (top < 1) continue;
			float b = s[top--];
			s[top] = kind == 8 ? JoinOf(s[top], b, o.Mix.x) : kind == 9 ? -JoinOf(-s[top], b, o.Mix.x) : -JoinOf(-s[top], -b, o.Mix.x);
		}
		else if (kind == 11) {
			vec3 q = (o.ToShape * vec4(g, 1.0)).xyz * o.Extra.x + vec3(0.0, -o.Extra.z * 1.3, 0.0) + o.Extra.y;
			s[top] += o.Mix.x * (mix(0.9, 0.55, o.Extra.w) * Noise(q) + mix(0.1, 0.45, o.Extra.w) * Noise(q * 2.3 + o.Extra.z) - 0.5);
		}
		else if (kind == 12) s[top] = abs(s[top]) - o.Mix.x * 0.5;
		else s[top] -= o.Mix.x;
	}
	return top >= 0 ? s[top] : 1e9;
}
