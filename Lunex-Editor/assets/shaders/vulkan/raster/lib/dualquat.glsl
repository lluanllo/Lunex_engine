// Dual quaternion skinning (Animation/Skin/DualQuat.h, the same code): a packed bone has its
// rotation and translation as a dual quaternion in columns 0 and 1, its scale in 2 and 3, and
// 2 instead of 1 in the last element.

bool IsDualQuat(mat4 bone) { return bone[3][3] > 1.5; }

struct DualBlend { vec4 r; vec4 d; vec4 pivot; mat3 s; };

DualBlend DualStart() { return DualBlend(vec4(0.0), vec4(0.0), vec4(0.0), mat3(0.0)); }

void DualAdd(inout DualBlend o, mat4 b, float w) {
	if (w <= 0.0) return;
	if (o.pivot == vec4(0.0)) o.pivot = b[0];
	float k = dot(o.pivot, b[0]) < 0.0 ? -w : w;   // q and -q are the same rotation
	o.r += b[0] * k;
	o.d += b[1] * k;
	o.s += mat3(b[2].x, b[2].w, b[3].x, b[2].w, b[2].y, b[3].y, b[3].x, b[3].y, b[2].z) * w;
}

mat4 DualMatrix(DualBlend o) {
	float n = length(o.r);
	if (n < 1e-12) return mat4(1.0);
	vec4 q = o.r / n, d = o.d / n;
	mat3 m = mat3(
		1.0 - 2.0 * (q.y * q.y + q.z * q.z), 2.0 * (q.x * q.y + q.w * q.z), 2.0 * (q.x * q.z - q.w * q.y),
		2.0 * (q.x * q.y - q.w * q.z), 1.0 - 2.0 * (q.x * q.x + q.z * q.z), 2.0 * (q.y * q.z + q.w * q.x),
		2.0 * (q.x * q.z + q.w * q.y), 2.0 * (q.y * q.z - q.w * q.x), 1.0 - 2.0 * (q.x * q.x + q.y * q.y)) * o.s;
	vec3 t = 2.0 * (q.w * d.xyz - d.w * q.xyz + cross(q.xyz, d.xyz));
	return mat4(vec4(m[0], 0.0), vec4(m[1], 0.0), vec4(m[2], 0.0), vec4(t, 1.0));
}
