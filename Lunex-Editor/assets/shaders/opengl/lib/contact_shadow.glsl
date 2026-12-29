// Contact shadows (OpenGL deferred lighting): a short ray from the surface towards the sun through the depth
// buffer. It catches what the shadow map is too coarse for (feet on the floor, small objects, creases).
// Same method as the Vulkan raster (vulkan/raster/lib/contact_shadow.glsl).
// Needs, from the stage: the camera (u_ViewProjection, u_Projection, u_View, u_ViewPos), gDepth, and u_ContactLength
// (world, 0 = off), u_ContactThickness (world), u_ContactStrength. Defines LNX_CONTACT_SHADOWS, which makes
// direct_lighting.glsl apply it to the sun.
#define LNX_CONTACT_SHADOWS

// Distance along the view of a depth buffer value (clip space z)
float ContactViewDistance(float ndcZ) {
	if (u_Projection[3][3] > 0.5) return (u_Projection[3][2] - ndcZ) / u_Projection[2][2];   // orthographic
	return u_Projection[3][2] / (ndcZ + u_Projection[2][2]);
}

// Whether what is seen at `at` is as deep as `behind`: nothing says how thick it is, but a leaf or a blade of grass is not
// thicker than wide. `radius`: pixels of `behind` there
bool ContactIsDeep(sampler2D depth, ivec2 at, float scene, float behind, float radius, ivec2 size) {
	const int r = clamp(int(radius * 0.5 + 0.5), 1, 64);
	const float far_ = scene + behind * 1.5;
	bvec2 thin = bvec2(true);
	for (int s = -1; s <= 1; s += 2) {
		thin.x = thin.x && ContactViewDistance(texelFetch(depth, clamp(at + ivec2(s * r, 0), ivec2(0), size - 1), 0).r * 2.0 - 1.0) > far_;
		thin.y = thin.y && ContactViewDistance(texelFetch(depth, clamp(at + ivec2(0, s * r), ivec2(0), size - 1), 0).r * 2.0 - 1.0) > far_;
	}
	return !any(thin);
}

// 1 = lit, 0 = something in front of P towards L (P on a surface of normal N; L: direction to the light)
float SunContactShadow(vec3 P, vec3 N, vec3 L) {
	float len = u_ContactLength;
	if (len <= 0.0) return 1.0;
	vec2 size = vec2(textureSize(gDepth, 0));
	P += N * 0.01;
	vec4 c0 = u_ViewProjection * vec4(P, 1.0);
	if (c0.w <= 0.0) return 1.0;
	float start = ContactViewDistance(c0.z / c0.w);
	// World size of a pixel there: the depth buffer only knows the surface to about that, more the more it
	// is seen edge-on
	float pixel = (u_Projection[3][3] > 0.5 ? 2.0 / u_Projection[1][1] : 2.0 * start / u_Projection[1][1]) / size.y;
	vec3 toEye = u_Projection[3][3] > 0.5 ? vec3(u_View[0][2], u_View[1][2], u_View[2][2]) : u_ViewPos - P;
	float NdotV = abs(dot(N, normalize(toEye)));
	float bias = 0.005 + pixel * 2.0 / max(NdotV, 0.1);
	// A ray a few pixels long finds nothing the shadow map did not: fade it out
	vec4 c1 = u_ViewProjection * vec4(P + L * len, 1.0);
	float pixels = c1.w > 0.0 ? length((c1.xy / c1.w - c0.xy / c0.w) * 0.5 * size) : 1e3;
	float reach = smoothstep(3.0, 8.0, pixels);
	if (reach <= 0.0) return 1.0;

	const int kSteps = 16;
	float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	float thickness = u_ContactThickness + bias;
	for (int i = 0; i < kSteps; i++) {
		float t = (float(i) + jitter) / float(kSteps);
		vec4 c = u_ViewProjection * vec4(P + L * (t * len), 1.0);
		if (c.w <= 0.0) break;
		vec3 ndc = c.xyz / c.w;
		vec2 uv = ndc.xy * 0.5 + 0.5;
		if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) break;
		ivec2 at = ivec2(uv * size);
		float scene = ContactViewDistance(texelFetch(gDepth, at, 0).r * 2.0 - 1.0);
		float behind = ContactViewDistance(ndc.z) - scene;
		if (behind > bias && behind < thickness && (u_ContactStrength < 0.0 || ContactIsDeep(gDepth, at, scene, behind, behind / max(pixel, 1e-6), ivec2(size)))) {
			vec2 edge = min(uv, 1.0 - uv) * 20.0;
			float fade = (1.0 - t * t) * clamp(min(edge.x, edge.y), 0.0, 1.0) * reach;
			return 1.0 - abs(u_ContactStrength) * fade;
		}
	}
	return 1.0;
}
