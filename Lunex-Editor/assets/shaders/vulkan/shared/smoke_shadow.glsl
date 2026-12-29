// How much of the light of the sun gets through the smoke to p (see Volumes/SmokeShadowMap)
// Needs: F.SmokeMap, F.SmokeInfo, uSmokeShadow

float SmokeShadow(int light, vec3 p) {
	if (F.SmokeInfo.y < 0.5 || light != int(F.SmokeInfo.x)) return 1.0;
	vec3 q = (F.SmokeMap * vec4(p, 1.0)).xyz;
	if (max(abs(q.x), abs(q.y)) >= 1.0) return 1.0;
	vec3 m = textureLod(uSmokeShadow, q.xy * 0.5 + 0.5, 0.0).rgb;
	if (m.x < 1e-4) return 1.0;
	float middle = m.y / m.x, spread = sqrt(max(m.z / m.x - middle * middle, F.SmokeInfo.z * F.SmokeInfo.z));
	return exp(-m.x / (1.0 + exp(clamp(1.7 * (middle - q.z) / spread, -40.0, 40.0))));
}
