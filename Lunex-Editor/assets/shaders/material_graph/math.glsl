// Material graph library: Math, Vector Math, Map Range and the blend modes of the Mix node

float lnx_safe_div(float a, float b) { return b != 0.0 ? a / b : 0.0; }
float lnx_smin(float a, float b, float c) {
	if (c != 0.0) { float h = max(c - abs(a - b), 0.0) / c; return min(a, b) - h * h * h * c * (1.0 / 6.0); }
	return min(a, b);
}

float lnx_math(int op, float a, float b, float c) {
	switch (op) {
		case 0: return a + b;
		case 1: return a - b;
		case 2: return a * b;
		case 3: return lnx_safe_div(a, b);
		case 4: return a * b + c;
		case 5: {
			if (a >= 0.0) return pow(a, b);
			float fb = floor(b);
			if (fb == b) return (mod(fb, 2.0) == 0.0) ? pow(-a, b) : -pow(-a, b);
			return 0.0;
		}
		case 6: return (a > 0.0 && b > 0.0 && b != 1.0) ? log(a) / log(b) : 0.0;
		case 7: return a > 0.0 ? sqrt(a) : 0.0;
		case 8: return a > 0.0 ? inversesqrt(a) : 0.0;
		case 9: return abs(a);
		case 10: return exp(a);
		case 11: return min(a, b);
		case 12: return max(a, b);
		case 13: return a < b ? 1.0 : 0.0;
		case 14: return a > b ? 1.0 : 0.0;
		case 15: return sign(a);
		case 16: return abs(a - b) <= max(c, 1e-5) ? 1.0 : 0.0;
		case 17: return lnx_smin(a, b, c);
		case 18: return -lnx_smin(-a, -b, c);
		case 19: return floor(a + 0.5);
		case 20: return floor(a);
		case 21: return ceil(a);
		case 22: return trunc(a);
		case 23: return a - floor(a);
		case 24: return b != 0.0 ? a - b * trunc(a / b) : 0.0;
		case 25: return b != 0.0 ? a - b * floor(a / b) : 0.0;
		case 26: { float range = b - c; return range != 0.0 ? a - range * floor((a - c) / range) : c; }
		case 27: return b != 0.0 ? floor(a / b) * b : 0.0;
		case 28: return b != 0.0 ? abs(fract((a - b) / (b * 2.0)) * b * 2.0 - b) : 0.0;
		case 29: return sin(a);
		case 30: return cos(a);
		case 31: return tan(a);
		case 32: return asin(clamp(a, -1.0, 1.0));
		case 33: return acos(clamp(a, -1.0, 1.0));
		case 34: return atan(a);
		case 35: return atan(a, b);
		case 36: return sinh(a);
		case 37: return cosh(a);
		case 38: return tanh(a);
		case 39: return radians(a);
		case 40: return degrees(a);
	}
	return 0.0;
}

vec3 lnx_vmath(int op, vec3 a, vec3 b, vec3 c, float s) {
	switch (op) {
		case 0: return a + b;
		case 1: return a - b;
		case 2: return a * b;
		case 3: return lnx_safe_div3(a, b);
		case 4: return a * b + c;
		case 5: return cross(a, b);
		case 6: { float l = dot(b, b); return l != 0.0 ? b * (dot(a, b) / l) : vec3(0.0); }
		case 7: return reflect(a, normalize(b));
		case 11: return a * s;
		case 12: return length(a) != 0.0 ? normalize(a) : vec3(0.0);
		case 13: return abs(a);
		case 14: return min(a, b);
		case 15: return max(a, b);
		case 16: return floor(a);
		case 17: return ceil(a);
		case 18: return a - floor(a);
		case 19: return vec3(b.x != 0.0 ? mod(a.x, b.x) : 0.0, b.y != 0.0 ? mod(a.y, b.y) : 0.0, b.z != 0.0 ? mod(a.z, b.z) : 0.0);
		case 20: return floor(lnx_safe_div3(a, b)) * b;
		case 21: return sin(a);
		case 22: return cos(a);
		case 23: return tan(a);
	}
	return vec3(0.0);
}

float lnx_vmath_value(int op, vec3 a, vec3 b) {
	if (op == 8) return dot(a, b);
	if (op == 9) return distance(a, b);
	if (op == 10) return length(a);
	return 0.0;
}

float lnx_map_range(float v, float fmin, float fmax, float tmin, float tmax, float steps, int interp, bool clampResult) {
	float t = fmax != fmin ? (v - fmin) / (fmax - fmin) : 0.0;
	if (interp == 1) t = steps > 0.0 ? floor(t * (steps + 1.0)) / steps : 0.0;
	else if (interp == 2) { t = clamp(t, 0.0, 1.0); t = t * t * (3.0 - 2.0 * t); }
	else if (interp == 3) { t = clamp(t, 0.0, 1.0); t = t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }
	float r = tmin + t * (tmax - tmin);
	if (clampResult && interp < 2) r = clamp(r, min(tmin, tmax), max(tmin, tmax));
	return r;
}

vec3 lnx_blend3(int mode, float t, vec3 a, vec3 b) {
	float tm = 1.0 - t;
	switch (mode) {
		case 0: return mix(a, b, t);
		case 1: return mix(a, min(a, b), t);
		case 2: return mix(a, a * b, t);
		case 3: {
			vec3 tmp = tm + t * b;
			return vec3(tmp.x <= 0.0 ? 0.0 : clamp(1.0 - (1.0 - a.x) / tmp.x, 0.0, 1.0),
			            tmp.y <= 0.0 ? 0.0 : clamp(1.0 - (1.0 - a.y) / tmp.y, 0.0, 1.0),
			            tmp.z <= 0.0 ? 0.0 : clamp(1.0 - (1.0 - a.z) / tmp.z, 0.0, 1.0));
		}
		case 4: return mix(a, max(a, b), t);
		case 5: return 1.0 - (tm + t * (1.0 - b)) * (1.0 - a);
		case 6: {
			vec3 tmp = 1.0 - t * b;
			return vec3(a.x == 0.0 ? 0.0 : (tmp.x <= 0.0 ? 1.0 : min(a.x / tmp.x, 1.0)),
			            a.y == 0.0 ? 0.0 : (tmp.y <= 0.0 ? 1.0 : min(a.y / tmp.y, 1.0)),
			            a.z == 0.0 ? 0.0 : (tmp.z <= 0.0 ? 1.0 : min(a.z / tmp.z, 1.0)));
		}
		case 7: return a + t * b;
		case 8: {
			vec3 r;
			for (int i = 0; i < 3; i++)
				r[i] = a[i] < 0.5 ? a[i] * (tm + 2.0 * t * b[i]) : 1.0 - (tm + 2.0 * t * (1.0 - b[i])) * (1.0 - a[i]);
			return r;
		}
		case 9: { vec3 scr = 1.0 - (1.0 - b) * (1.0 - a); return tm * a + t * ((1.0 - a) * b * a + a * scr); }
		case 10: return a + t * (2.0 * b - 1.0);
		case 11: return mix(a, abs(a - b), t);
		case 12: return max(mix(a, a + b - 2.0 * a * b, t), vec3(0.0));
		case 13: return a - t * b;
		case 14: return vec3(b.x != 0.0 ? tm * a.x + t * a.x / b.x : a.x, b.y != 0.0 ? tm * a.y + t * a.y / b.y : a.y, b.z != 0.0 ? tm * a.z + t * a.z / b.z : a.z);
		case 15: { vec3 hb = lnx_rgb2hsv(b); if (hb.y == 0.0) return a; vec3 ha = lnx_rgb2hsv(a); ha.x = hb.x; return mix(a, lnx_hsv2rgb(ha), t); }
		case 16: { vec3 ha = lnx_rgb2hsv(a); if (ha.y == 0.0) return a; ha.y = mix(ha.y, lnx_rgb2hsv(b).y, t); return lnx_hsv2rgb(ha); }
		case 17: { vec3 hb = lnx_rgb2hsv(b); hb.z = lnx_rgb2hsv(a).z; return mix(a, lnx_hsv2rgb(hb), t); }
		case 18: { vec3 ha = lnx_rgb2hsv(a); ha.z = mix(ha.z, lnx_rgb2hsv(b).z, t); return lnx_hsv2rgb(ha); }
	}
	return a;
}

vec4 lnx_blend(int mode, float t, vec4 a, vec4 b, bool clampResult) {
	vec3 r = lnx_blend3(mode, clamp(t, 0.0, 1.0), a.rgb, b.rgb);
	if (clampResult) r = clamp(r, 0.0, 1.0);
	return vec4(r, a.a);
}
// ---------------- end of library ----------------
