// Fragment:
// Depth of field: gathers a disk as big as the blur of each pixel (circle of confusion from the depth)

#version 450
layout(location = 0) in vec2 vNDC;
layout(location = 0) out vec4 oColor;
layout(set = 0, binding = 0) uniform sampler2D tColor;
layout(set = 0, binding = 1) uniform sampler2D tDepth;
layout(push_constant) uniform Push { vec4 A; vec4 B; vec4 C; ivec4 Flags; } P;   // A: texel xy, focus, lens  B: near, far, pixels per unit of slope, max radius
float ViewZ(vec2 uv) {
	float z = textureLod(tDepth, uv, 0.0).r;
	float n = P.C.x != 0.0 ? z * 2.0 - 1.0 : z;
	if (z >= 1.0) return P.B.y;
	return 2.0 * P.B.x * P.B.y / (P.B.y + P.B.x - n * (P.B.y - P.B.x));
}
// Blur radius in pixels: negative in front of the focal plane
float Coc(float z) { return clamp(P.A.w * (z - P.A.z) / max(z, 1e-3) / P.A.z * P.B.z, -P.B.w, P.B.w); }
void main() {
	vec2 vUV = vNDC * 0.5 + 0.5;
	float zc = ViewZ(vUV), cc = Coc(zc);
	vec4 sum = textureLod(tColor, vUV, 0.0);
	float total = 1.0;
	// Around a sharp pixel: something blurred in front may cover it
	float reach = P.B.w;
	float blades = float(P.Flags.x);
	float r0 = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 6.2831853;
	const int N = 64;
	for (int i = 0; i < N; i++) {
		float r = sqrt((float(i) + 0.5) / float(N)), th = float(i) * 2.39996323 + r0;
		float shape = 1.0;
		if (blades >= 3.0) {
			float seg = 6.2831853 / blades;
			shape = cos(seg * 0.5) / cos(mod(th, seg) - seg * 0.5);
		}
		float d = r * reach;
		vec2 uv = vUV + vec2(cos(th), sin(th)) * d * shape * P.A.xy;
		float z = ViewZ(uv), c = Coc(z);
		// Background does not bleed over what is in front of it
		float size = z > zc ? min(abs(c), abs(cc) * 2.0) : abs(c);
		float w = smoothstep(d - 1.0, d + 1.0, size);
		sum += mix(sum / total, textureLod(tColor, uv, 0.0), w);
		total += 1.0;
	}
	oColor = sum / total;
}
