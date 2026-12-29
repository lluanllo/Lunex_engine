// Contact shadows: a short ray from the surface towards the light through the depth buffer. It catches
// what the shadow map is too coarse for (feet on the floor, small objects, creases). Screen passes only.
// Needs: frame.glsl (F.ContactShadow: x length in world units (0 = off), y thickness of what the depth
// buffer shows, z strength, w 1 = thin things are thin)

// Distance along the view of a depth buffer value (GL clip space z)
float ViewDistance(float ndcZ) {
	if (F.Proj[3][3] > 0.5) return (F.Proj[3][2] - ndcZ) / F.Proj[2][2];   // orthographic
	return F.Proj[3][2] / (ndcZ + F.Proj[2][2]);
}

// Whether what is seen at `at` is as deep as `behind`: nothing says how thick it is, but a leaf or a blade of grass is not
// thicker than wide. `radius`: pixels of `behind` there
bool IsDeep(sampler2D depth, ivec2 at, float scene, float behind, float radius, ivec2 size) {
	const int r = clamp(int(radius * 0.5 + 0.5), 1, 64);
	const float far_ = scene + behind * 1.5;
	bvec2 thin = bvec2(true);
	for (int s = -1; s <= 1; s += 2) {
		thin.x = thin.x && ViewDistance(texelFetch(depth, clamp(at + ivec2(s * r, 0), ivec2(0), size - 1), 0).r * 2.0 - 1.0) > far_;
		thin.y = thin.y && ViewDistance(texelFetch(depth, clamp(at + ivec2(0, s * r), ivec2(0), size - 1), 0).r * 2.0 - 1.0) > far_;
	}
	return !any(thin);
}

// 1 = lit, 0 = something in front of P towards L (P on a surface of normal N; L: direction to the light)
float ContactShadow(sampler2D depth, vec3 P, vec3 N, vec3 L) {
	float len = F.ContactShadow.x;
	if (len <= 0.0) return 1.0;
	vec4 c0 = F.ViewProj * vec4(P, 1.0);
	if (c0.w <= 0.0) return 1.0;
	float start = ViewDistance(c0.z / c0.w);
	// World size of a pixel there: the depth buffer only knows the surface to about that, more the more
	// the surface is seen edge-on
	float pixel = (F.Proj[3][3] > 0.5 ? 2.0 / F.Proj[1][1] : 2.0 * start / F.Proj[1][1]) * F.Viewport.w;
	float NdotV = abs(dot(N, ViewDir(P)));
	float bias = 0.005 + pixel * 2.0 / max(NdotV, 0.1);
	// A ray a few pixels long finds nothing the shadow map did not: fade it out
	vec4 c1 = F.ViewProj * vec4(P + L * len, 1.0);
	float pixels = c1.w > 0.0 ? length((c1.xy / c1.w - c0.xy / c0.w) * 0.5 * F.Viewport.xy) : 1e3;
	float reach = smoothstep(3.0, 8.0, pixels);
	if (reach <= 0.0) return 1.0;

	const int kSteps = 16;
	// Per pixel offset of the samples, another each frame when there is temporal anti-aliasing to hide the steps
	float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 57.0 * F.Jitter.xy * F.Viewport.xy, vec2(0.06711056, 0.00583715))));
	float thickness = F.ContactShadow.y + bias;
	for (int i = 0; i < kSteps; i++) {
		float t = (float(i) + jitter) / float(kSteps);
		vec4 c = F.ViewProj * vec4(P + L * (t * len), 1.0);
		if (c.w <= 0.0) break;
		vec3 ndc = c.xyz / c.w;
		vec2 uv = ndc.xy * 0.5 + 0.5;
		if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) break;
		const ivec2 at = ivec2(uv * F.Viewport.xy);
		float scene = ViewDistance(texelFetch(depth, at, 0).r * 2.0 - 1.0);
		float behind = ViewDistance(ndc.z) - scene;
		// Behind what the pixel shows, but not so far that it passes behind it
		if (behind > bias && behind < thickness && (F.ContactShadow.w < 0.5 || IsDeep(depth, at, scene, behind, behind / max(pixel, 1e-6), ivec2(F.Viewport.xy)))) {
			// Hits far along the ray and near the screen edge fade out
			vec2 edge = min(uv, 1.0 - uv) * 20.0;
			float fade = (1.0 - t * t) * clamp(min(edge.x, edge.y), 0.0, 1.0) * reach;
			return 1.0 - F.ContactShadow.z * fade;
		}
	}
	return 1.0;
}
