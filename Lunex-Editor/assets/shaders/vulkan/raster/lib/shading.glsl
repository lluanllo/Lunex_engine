// Surface lighting
// Shared surface lighting: GGX (with its multiple scattering) + Lambert, sun shadow, ambient light (traced light
// probes where they are ready, else the HDRI: diffuse from spherical harmonics), specular occlusion, clear coat,
// sheen, subsurface
// Needs: frame.glsl (common.glsl includes it; included before by the stage). Functions only: the stage declares its
// inputs and outputs (mesh_outputs.glsl for materials, the lighting pass for the G-buffer)

// Part of a pixel that is emitted light: HDR alpha, bloom source mask
float LightFraction(vec3 emission, vec3 color) { return clamp(max(emission.r, max(emission.g, emission.b)) / max(max(color.r, max(color.g, color.b)), 1e-4), 0.0, 1.0); }

float D_GGX(float NdotH, float r) { float a = r * r; float a2 = a * a; float d = NdotH * NdotH * (a2 - 1.0) + 1.0; return a2 / (PI * d * d); }
float V_Smith(float NdotV, float NdotL, float r) { float a = r * r; float gv = NdotL * sqrt(NdotV * NdotV * (1.0 - a * a) + a * a); float gl = NdotV * sqrt(NdotL * NdotL * (1.0 - a * a) + a * a); return 0.5 / max(gv + gl, 1e-5); }
// Grazing reflectance: full for any real dielectric / metal, none for surfaces without a specular
// lobe (Diffuse, Emission...), which would otherwise get a bright rim
float F90Of(vec3 f0) { return clamp(dot(f0, vec3(16.5)), 0.0, 1.0); }
// (the cosine of two unit vectors can round to just over 1, and pow of a negative number is not a number)
vec3 F_Schlick(float c, vec3 f0) { return f0 + (F90Of(f0) - f0) * pow(clamp(1.0 - c, 0.0, 1.0), 5.0); }
// Split sum scale and bias of GGX (Karis' analytic fit): reflectance = F0 * x + F90 * y
vec2 EnvBRDF(float roughness, float NdotV) {
	vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
	float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
	return max(vec2(-1.04, 1.04) * a004 + r.zw, vec2(0.0));
}
// Multiple scattering (Fdez-Aguera): light a rough surface bounces between its microfacets, which the
// single scattering GGX loses (rough metals turn dark). Factor on the specular of the lights
vec3 SpecularEnergy(vec3 F0, float roughness, float NdotV) {
	vec2 ab = EnvBRDF(roughness, NdotV);
	return 1.0 + F0 * (1.0 / max(ab.x + ab.y, 1e-3) - 1.0);
}
// Ambient occlusion seen by a reflection (Lagarde): open surfaces keep their reflections, rough ones in creases lose them
float SpecularOcclusion(float NdotV, float ao, float roughness) {
	return clamp(pow(NdotV + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
}
float D_Charlie(float r, float NdotH) { float inv = 1.0 / max(r, 0.05); float s2 = 1.0 - NdotH * NdotH; return (2.0 + inv) * pow(max(s2, 0.0), inv * 0.5) / (2.0 * PI); }
float V_Neubelt(float NdotV, float NdotL) { return 1.0 / (4.0 * (NdotL + NdotV - NdotL * NdotV) + 1e-4); }
float Channel(vec4 s, int c) { return c == 0 ? s.r : c == 1 ? s.g : c == 2 ? s.b : s.a; }

vec2 EnvUV(vec3 d) {
	float c = cos(F.EnvParams.y), s = sin(F.EnvParams.y);
	d = vec3(c * d.x - s * d.z, d.y, s * d.x + c * d.z);
	return vec2(atan(d.z, d.x) / (2.0 * PI) + 0.5, acos(clamp(d.y, -1.0, 1.0)) / PI);
}
vec3 Env(vec3 d, float lod) {
	if (F.EnvParams.z < 0.5) return mix(vec3(0.25, 0.22, 0.2), vec3(0.45, 0.6, 0.85), clamp(d.y * 0.5 + 0.5, 0.0, 1.0)) * 0.6;
	return textureLod(uEnv, EnvUV(d), lod).rgb * F.EnvParams.x;
}

// The environment with the clouds of the sky over it (shared/cloud_dome.glsl): what surfaces reflect. Env alone is the sky behind them
#include "../../shared/cloud_dome.glsl"
layout(set = 0, binding = 29) uniform sampler3D uCloudDome;
layout(set = 0, binding = 30) uniform sampler3D uCloudAmbient;
vec3 SkySeen(vec3 d, float lod) {
	vec3 sky = Env(d, lod);
	if (F.CloudInfo.z < 0.5) return sky;
	float texel = F.EnvParams.z < 0.5 ? 0.0 : PI / float(textureSize(uEnv, 0).x);   // half of what one covers
	vec4 clouds = DomeClouds(uCloudDome, d, texel * exp2(lod));
	return sky * clouds.a + clouds.rgb;
}

// Specular light of the environment along the GGX lobe of (N, V, roughness), filtered importance sampling
// (Krivanek & Colbert): a few directions of the lobe, each read from the mip as wide as the part of the lobe
// it stands for. The lobe stretches at grazing angles like the real one; it turns per pixel (temporal
// anti-aliasing smooths it). Mirror-like surfaces read their reflection straight
vec3 EnvSpecularLight(vec3 N, vec3 V, float roughness) {
	vec3 R = reflect(-V, N);
	if (F.EnvParams.z < 0.5 || roughness < 0.06) return SkySeen(R, roughness * F.EnvParams.w);
	const int kSamples = 8;
	float a = roughness * roughness, a2 = a * a;
	vec3 T = normalize(cross(abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), N));
	vec3 B = cross(N, T);
	vec2 size = vec2(textureSize(uEnv, 0));
	float texelAngle = (2.0 * PI / size.x) * (PI / size.y);   // solid angle of a texel at the horizon
	float turn = fract(52.9829189 * fract(dot(PIXEL_POS, vec2(0.06711056, 0.00583715))));
	vec3 sum = vec3(0.0);
	float weight = 0.0;
	for (int i = 0; i < kSamples; i++) {
		float u = (float(i) + 0.5) / float(kSamples);
		float phi = 2.0 * PI * fract(float(i) * 0.6180340 + turn);
		float cosT = sqrt((1.0 - u) / (1.0 + (a2 - 1.0) * u));
		float sinT = sqrt(max(1.0 - cosT * cosT, 0.0));
		vec3 H = T * (sinT * cos(phi)) + B * (sinT * sin(phi)) + N * cosT;
		float VdotH = dot(V, H);
		vec3 L = 2.0 * VdotH * H - V;
		float NdotL = dot(N, L);
		if (NdotL <= 0.0) continue;
		float pdf = D_GGX(cosT, roughness) * cosT / (4.0 * max(VdotH, 1e-4));
		float texel = texelAngle * max(sqrt(max(1.0 - L.y * L.y, 0.0)), 1e-3);   // texels shrink towards the poles
		float lod = clamp(0.5 * log2(1.0 / (float(kSamples) * pdf * texel)) + 1.0, 0.0, F.EnvParams.w - 1.0);
		sum += SkySeen(L, lod) * NdotL;
		weight += NdotL;
	}
	return weight > 0.0 ? sum / weight : SkySeen(R, roughness * F.EnvParams.w);
}

// Diffuse light of the environment around n (radiance a white matte surface reflects): spherical
// harmonics of the environment (Renderer/Lighting/IrradianceSH, same basis)
vec3 EnvIrradiance(vec3 n) {
	if (F.EnvParams.z < 0.5) return Env(n, 0.0);   // the default gradient is smooth already
	float c = cos(F.EnvParams.y), s = sin(F.EnvParams.y);
	n = vec3(c * n.x - s * n.z, n.y, s * n.x + c * n.z);
	vec3 e = F.EnvSH[0].rgb * 0.282095
		+ (F.EnvSH[1].rgb * n.y + F.EnvSH[2].rgb * n.z + F.EnvSH[3].rgb * n.x) * 0.488603
		+ (F.EnvSH[4].rgb * n.x * n.y + F.EnvSH[5].rgb * n.y * n.z + F.EnvSH[7].rgb * n.x * n.z) * 1.092548
		+ F.EnvSH[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0))
		+ F.EnvSH[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
	return max(e, vec3(0.0)) * F.EnvParams.x;
}

// The same with the clouds: an overcast sky is darker above and even all around
vec3 SkyIrradiance(vec3 n) {
	vec3 e = EnvIrradiance(n);
	return F.CloudInfo.z < 0.5 ? e : max(e + textureLod(uCloudAmbient, vec3(DomeUV(n, float(textureSize(uCloudAmbient, 0).x)), 0.5), 0.0).rgb, vec3(0.0));
}

#include "sun_shadow.glsl"

// Sun light the clouds let reach p (volume/cloud_shadow.comp); 1 around the map and over the clouds
layout(set = 0, binding = 22) uniform sampler3D uCloudShadow;
float CloudShadow(int light, vec3 p) {
	if (F.CloudSun.w <= 0.0 || light != int(F.CloudInfo.x) || p.y >= F.CloudInfo.y) return 1.0;
	vec2 at = p.xz + F.CloudSun.xz * (F.CloudMap.w - p.y) / max(F.CloudSun.y, 0.08);
	vec2 uv = (at - F.CloudMap.xy) * F.CloudMap.z;
	float inside = 1.0 - smoothstep(0.4, 0.5, max(abs(uv.x), abs(uv.y)));
	float over = clamp((p.y - F.CloudMap.w) / max(F.CloudInfo.y - F.CloudMap.w, 1.0), 0.0, 1.0);
	return mix(1.0, textureLod(uCloudShadow, vec3(uv + 0.5, 0.5), 0.0).r, F.CloudSun.w * inside * (1.0 - over));
}
// Sun light that smoke (gas domains, particles) lets reach p. The map holds, along each ray of the light, how much light the
// smoke stops and where: the sums of its depth and of its square, so that p can be in the middle of it too
layout(set = 0, binding = 28) uniform sampler2D uSmokeShadow;
float SmokeShadow(int light, vec3 p) {
	if (F.SmokeInfo.y < 0.5 || light != int(F.SmokeInfo.x)) return 1.0;
	vec3 q = (F.SmokeMap * vec4(p, 1.0)).xyz;
	if (max(abs(q.x), abs(q.y)) >= 1.0) return 1.0;
	vec3 m = textureLod(uSmokeShadow, q.xy * 0.5 + 0.5, 0.0).rgb;
	if (m.x < 1e-4) return 1.0;
	float middle = m.y / m.x, spread = sqrt(max(m.z / m.x - middle * middle, F.SmokeInfo.z * F.SmokeInfo.z));
	return exp(-m.x / (1.0 + exp(clamp(1.7 * (middle - q.z) / spread, -40.0, 40.0))));
}
#include "probes.glsl"

// Local volumes (smoke, clouds, particle media): they shade what is behind them from the lights
#define VOLUME_BUFFER_BINDING 18
#define VOLUME_ATLAS_BINDING 19
int volumeCount() { return int(F.VolHeight.z + 0.5); }
#include "../../shared/local_volumes.glsl"

// How much light the local volumes let through from p toward a light dist away (a few steps through each).
// Light media scatter much of it on toward p instead of stopping it (what the path tracer's bounces find):
// part of the light goes as through a thinner medium, the more the lighter the medium
float VolumeShadow(vec3 p, vec3 dir, float dist) {
	if (volumeCount() == 0) return 1.0;
	float a[MAX_VOLUMES], b[MAX_VOLUMES];
	uint mask = volumeSpans(p, dir, dist, a, b);
	float depth = 0.0, scattered = 0.0;
	for (int i = 0; i < MAX_VOLUMES; i++) {
		if ((mask & (1u << uint(i))) == 0u) continue;
		float dt = (b[i] - a[i]) / 5.0;
		for (int k = 0; k < 5; k++) {
			vec4 s = volumeSample(i, p + dir * (a[i] + (float(k) + 0.5) * dt));
			depth += s.a * dt;
			scattered += (s.r + s.g + s.b) * (dt / 3.0);
		}
	}
	float albedo = depth > 1e-6 ? clamp(scattered / depth, 0.0, 1.0) : 0.0;
	return mix(exp(-depth), exp(-0.25 * depth), 0.7 * albedo * albedo);
}

// Tile of a local light's shadow that holds p (point and area lights: the cube face p falls on)
// and where p falls in it; false when p is outside what the light's shadow covers (lit)
bool LocalShadowCoord(int first, int type, vec3 p, vec3 lightPos, out int idx, out vec2 uv, out float depth) {
	idx = first;
	if (type != 2) {
		vec3 d = p - lightPos;
		vec3 a = abs(d);
		if (a.x >= a.y && a.x >= a.z) idx += d.x > 0.0 ? 0 : 1;
		else if (a.y >= a.z) idx += d.y > 0.0 ? 2 : 3;
		else idx += d.z > 0.0 ? 4 : 5;
	}
	vec4 lp = LS[idx].VP * vec4(p, 1.0);
	vec3 s = lp.xyz / lp.w;
	uv = s.xy * 0.5 + 0.5;
	depth = s.z * 0.5 + 0.5;
	if (depth >= 1.0 || lp.w <= 0.0) return false;
	return !(type == 2 && (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))));
}

// Local shadow of a point in the air (volumes): one comparison inside the tile
float LocalShadowTap(int first, int type, vec3 p, vec3 lightPos) {
	int idx; vec2 uv; float depth;
	if (!LocalShadowCoord(first, type, p, lightPos, idx, uv, depth)) return 1.0;
	vec4 rect = LS[idx].Rect;
	return texture(uLocalShadow, vec3(rect.xy + clamp(uv, 0.0, 1.0) * rect.zw, depth));
}

// Point / spot / area shadow: PCF kept inside the light's tile. spread: filter step in texels
float LocalShadowAt(int first, int type, vec3 P, vec3 N, vec3 lightPos, float spread) {
	// The cube face is chosen from the offset point: choosing it from P made the lookup fall
	// outside its tile along the face borders and left lit lines on the floor
	vec3 p = P + N * (0.01 + length(P - lightPos) * 0.006);   // normal offset grows with the texel footprint
	int idx; vec2 uv; float depth;
	if (!LocalShadowCoord(first, type, p, lightPos, idx, uv, depth)) return 1.0;
	vec4 rect = LS[idx].Rect;
	vec2 t = 1.0 / vec2(textureSize(uLocalShadow, 0));
	vec2 lo = rect.xy + t, hi = rect.xy + rect.zw - t;
	vec2 c = rect.xy + uv * rect.zw;
	float sum = 0.0;
	if (type != 3) {
		for (int y = -1; y <= 1; y++)
			for (int x = -1; x <= 1; x++)
				sum += texture(uLocalShadow, vec3(clamp(c + vec2(x, y) * t, lo, hi), depth));
		return sum / 9.0;
	}
	// Area light: wide disk rotated per pixel
	float angle = fract(52.9829189 * fract(dot(PIXEL_POS, vec2(0.06711056, 0.00583715)))) * 6.2831853;
	for (int i = 0; i < 16; i++) {
		float r = sqrt((float(i) + 0.5) / 16.0) * spread;
		float th = float(i) * 2.39996323 + angle;
		sum += texture(uLocalShadow, vec3(clamp(c + vec2(cos(th), sin(th)) * r * t, lo, hi), depth));
	}
	return sum / 16.0;
}

// Box area light (emissive meshes). E: irradiance per unit radiance at P (horizon aware); specular through
// the representative point on the box nearest to the reflection ray (GGX widened to the light's size)
struct BoxLight { vec3 L; vec3 Ls; float E; float Spec; float SpecRough; float Size; float Distance; float Solid; };
BoxLight EvalBoxLight(vec3 P, vec3 N, vec3 V, float roughness, vec3 C, vec3 ax, vec3 ay, float hz, float range) {
	BoxLight b;
	float hx = length(ax), hy = length(ay);
	vec3 ux = ax / hx, uy = ay / hy, uz = cross(ux, uy);
	vec3 d = C - P;
	float d2 = max(dot(d, d), 1e-4);
	float dist = sqrt(d2);
	b.L = d / dist;
	b.Distance = dist;
	// Area of the box seen from P, then its solid angle (saturates to a full hemisphere)
	float A = 4.0 * (hx * hy * abs(dot(b.L, uz)) + hy * hz * abs(dot(b.L, ux)) + hz * hx * abs(dot(b.L, uy)));
	float x = dist / max(range, 1e-3);
	float window = clamp(1.0 - x * x * x * x, 0.0, 1.0);
	window *= window;
	float solid = A / (d2 + A / PI);
	float s = sqrt(clamp(solid / PI, 0.0, 1.0));
	b.Size = sqrt(A / PI);
	b.E = solid * window * pow(clamp((dot(N, b.L) + s) / (1.0 + s), 0.0, 1.0), 1.0 + s);
	vec3 R = reflect(-V, N);
	vec3 q = R * max(dot(d, R), 0.0) - d;
	q = ux * clamp(dot(q, ux), -hx, hx) + uy * clamp(dot(q, uy), -hy, hy) + uz * clamp(dot(q, uz), -hz, hz);
	vec3 ls = d + q;
	float ds = max(length(ls), 1e-3);
	b.Ls = ls / ds;
	float a = roughness * roughness;
	float aw = clamp(a + b.Size / (2.0 * ds), 1e-3, 1.0);
	b.Solid = solid * window;
	b.Spec = b.Solid * (a / aw) * (a / aw);
	b.SpecRough = roughness;
	return b;
}

// Extra lobes (set by graph materials before calling Shade)
float gCoat = 0.0, gCoatRough = 0.03; vec3 gCoatTint = vec3(1.0);
float gSheen = 0.0, gSheenRough = 0.5; vec3 gSheenTint = vec3(1.0);
vec4 gSubsurface = vec4(0.0);
float gSunShadow = 1.0;
// Normal of the face itself, without smoothing nor relief: how the light meets what is in the shadow maps
// (0: not known, the shading normal is used)
vec3 gFaceN = vec3(0.0);
vec3 FaceNormal(vec3 N) { return dot(gFaceN, gFaceN) > 0.5 ? gFaceN : N; }
// A face that is edge-on to the sun or looks away from it is in its own shadow, and there the shadow map only has
// stripes. It shows where the smoothed normal says otherwise by far (elsewhere the light is as good as gone, and this
// would show the faces of a round object). Light that goes through the surface does reach the other side
float FaceShadow(vec3 N, vec3 L) {
	if (dot(gFaceN, gFaceN) < 0.5 || gSubsurface.a > 0.0) return 1.0;
	float face = dot(gFaceN, L);
	return mix(1.0, smoothstep(0.0, 0.06, face), smoothstep(0.1, 0.3, dot(N, L) - face));
}
// Contact shadow towards the sun (deferred lighting: lib/contact_shadow.glsl; 1 elsewhere)
float gSunContact = 1.0;
// Screen-space ambient occlusion (deferred lighting; 1 elsewhere): besides the ambient light, it darkens the
// diffuse light of emissive surfaces, wide lights whose shadow maps miss the small contact shadows
float gAreaOcclusion = 1.0;
float gAniso = 0.0; vec3 gTangent = vec3(1.0, 0.0, 0.0);
// Out of Shade: the ambient reflection it added and that reflection's weight (the screen-space reflections
// replace it where they hit)
vec3 gReflection = vec3(0.0), gReflectionWeight = vec3(0.0);

// Anisotropic GGX (Burley): highlight stretched along T. Returns D * V
float AnisoDV(vec3 N, vec3 V, vec3 L, vec3 H, float NdotV, float NdotL, float NdotH, float roughness, float aniso, vec3 T) {
	vec3 B = cross(N, T);
	float a = roughness * roughness;
	float aspect = sqrt(1.0 - 0.9 * aniso);
	float ax = max(a / aspect, 0.002), ay = max(a * aspect, 0.002);
	float TdotH = dot(T, H), BdotH = dot(B, H);
	float f = TdotH * TdotH / (ax * ax) + BdotH * BdotH / (ay * ay) + NdotH * NdotH;
	float D = 1.0 / (PI * ax * ay * f * f);
	float lv = NdotL * length(vec3(ax * dot(T, V), ay * dot(B, V), NdotV));
	float ll = NdotV * length(vec3(ax * dot(T, L), ay * dot(B, L), NdotL));
	return D * 0.5 / max(lv + ll, 1e-5);
}
// Reflection of the environment: normal bent so that it stretches across the tangent
vec3 AnisoReflect(vec3 N, vec3 V, float roughness, float aniso, vec3 T) {
	vec3 B = cross(N, T);
	vec3 bent = cross(cross(B, V), B);
	float k = aniso * clamp(5.0 * roughness, 0.0, 1.0) * 0.85;
	return reflect(-V, dot(bent, bent) > 1e-6 ? normalize(mix(N, normalize(bent), k)) : N);
}

// (a lighting shader of the user goes here: Renderer/Style/StyleSource)
// @LNX_STYLE@

vec3 Shade(vec3 P, vec3 N, vec3 V, vec3 albedo, vec3 F0, float metallic, float roughness, float ao) {
#ifdef LNX_STYLE
	Surface styled = Surface(P, N, V, albedo, F0, metallic, roughness, ao, gl_FragCoord.xy * LnxValues[0].w);
#endif
	float NdotV = max(dot(N, V), 1e-4);
	vec3 faceN = FaceNormal(N);
	vec3 Lo = vec3(0.0);
	gSunShadow = 1.0;
	vec3 energy = SpecularEnergy(F0, roughness, NdotV);
	uint firstLight;
	int lightCount = ClusterLights(P, firstLight);
	for (int k = 0; k < lightCount; k++) {
		int i = ClusterLight(firstLight, k);
		Light l = L[i];
		int type = int(l.DirType.w);
		vec3 Ld;
		float att = 1.0;
		if (type == 0) Ld = normalize(-l.DirType.xyz);
		else {
			vec3 d = l.PosRange.xyz - P;
			float dist = length(d);
			Ld = d / max(dist, 1e-4);
			float range = max(l.PosRange.w, 1e-3);
			float x = dist / range;
			if (type == 3) {
				// Emissive mesh
				if (x >= 1.0) continue;
				BoxLight b = EvalBoxLight(P, N, V, roughness, l.PosRange.xyz, l.DirType.xyz, l.Axis.xyz, l.Cone.x, range);
				float shadow = 1.0;
				if (l.Cone.z >= 0.0 && b.E + b.Spec > 1e-5) shadow = LocalShadowAt(int(l.Cone.z), 3, P, faceN, l.PosRange.xyz, 2.0 + 14.0 * clamp(b.Size / b.Distance, 0.0, 1.0));
#ifdef LNX_STYLE_LIGHT
				Lo += LNX_STYLE_LIGHT(styled, LightRay(b.L, l.Color.rgb * l.Color.w * b.Solid / PI, shadow, AREA));
				continue;
#endif
				vec3 Le = l.Color.rgb * l.Color.w * shadow;
				vec3 H = normalize(V + b.Ls);
				float NdotLs = max(dot(N, b.Ls), 0.0);
				vec3 Fs = F_Schlick(max(dot(V, H), 0.0), F0);
				Lo += (1.0 - Fs) * (1.0 - metallic) * albedo / PI * b.E * Le * gAreaOcclusion;
				if (NdotLs > 0.0) {
					// Mirror-like reflections of the emitter come from SSR when it is on
					float keep = F.Counts.w != 0 ? 1.0 - (1.0 - roughness) * (1.0 - roughness) : 1.0;
					float dv = gAniso > 0.0 ? AnisoDV(N, V, b.Ls, H, NdotV, NdotLs, max(dot(N, H), 0.0), b.SpecRough, gAniso, gTangent)
						: D_GGX(max(dot(N, H), 0.0), b.SpecRough) * V_Smith(NdotV, NdotLs, b.SpecRough);
					Lo += dv * Fs * energy * b.Spec * NdotLs * Le * keep;
					if (gCoat > 0.0) {
						float cr = max(gCoatRough, 0.03);
						float ca = cr * cr, caw = clamp(ca + b.Size / (2.0 * b.Distance), 1e-3, 1.0);
						float coatSpec = b.Solid * (ca / caw) * (ca / caw);
						Lo += D_GGX(max(dot(N, H), 0.0), cr) * V_Smith(NdotV, NdotLs, cr) * F_Schlick(max(dot(V, H), 0.0), vec3(0.04)).x * gCoat * coatSpec * NdotLs * Le;
					}
				}
				continue;
			}
			// Same falloff as the OpenGL renderer: inverse square windowed by the range
			att = clamp(1.0 - x * x * x * x, 0.0, 1.0);
			att = att * att / (dist * dist + 1e-4) / max(range * range * 0.01, 1.0);
			if (type == 2) {
				float cd = dot(-Ld, normalize(l.DirType.xyz));
				float k = clamp((cd - l.Cone.y) / max(l.Cone.x - l.Cone.y, 1e-4), 0.0, 1.0);
				att *= k * k * (3.0 - 2.0 * k);
			}
		}
		if (att <= 0.0) continue;
		float NdotLraw = dot(N, Ld);
		bool sun = i == F.Counts.z;
		// Facing away (and no light through the surface): nothing to light, no shadow to look up. The sun's shadow
		// still darkens the ambient light where there are no light probes
#ifndef LNX_STYLE_LIGHT   // (a light of the user may reach them)
		if (NdotLraw <= 0.0 && gSubsurface.a <= 0.0 && !(sun && F.ProbeGrid.w < 0.5)) continue;
#endif
		vec3 radiance = l.Color.rgb * l.Color.w * att;
		float shadow = 1.0;
		if (sun && F.ShadowParams.x > 0.5) { shadow = FaceShadow(N, Ld); if (shadow > 0.0) shadow *= SunShadow(P, faceN, Ld) * gSunContact; gSunShadow = shadow; }
		// (a light too faint here to matter needs no shadow)
		else if (type != 0 && l.Cone.z >= 0.0 && max(radiance.r, max(radiance.g, radiance.b)) > 1e-4) shadow = LocalShadowAt(int(l.Cone.z), type, P, faceN, l.PosRange.xyz, 1.0);
		if (type == 0) shadow *= CloudShadow(i, P) * SmokeShadow(i, P);
		if (volumeCount() > 0) shadow *= VolumeShadow(P, Ld, type == 0 ? 1e4 : length(l.PosRange.xyz - P));
#ifdef LNX_STYLE_LIGHT
		Lo += LNX_STYLE_LIGHT(styled, LightRay(Ld, radiance / PI, shadow, type));
		continue;
#endif
		radiance *= shadow;
		// Subsurface: wrapped diffuse through the surface
		if (gSubsurface.a > 0.0) {
			float wrap = max((NdotLraw + 0.5) / 1.5, 0.0) - max(NdotLraw, 0.0);
			Lo += albedo * gSubsurface.rgb * gSubsurface.a * max(wrap, 0.0) * radiance / PI;
		}
		float NdotL = max(NdotLraw, 0.0);
		if (NdotL <= 0.0) continue;
		vec3 H = normalize(V + Ld);
		float NdotH = max(dot(N, H), 0.0), VdotH = max(dot(V, H), 0.0);
		vec3 Fs = F_Schlick(VdotH, F0);
		float dv = gAniso > 0.0 ? AnisoDV(N, V, Ld, H, NdotV, NdotL, NdotH, roughness, gAniso, gTangent) : D_GGX(NdotH, roughness) * V_Smith(NdotV, NdotL, roughness);
		vec3 spec = dv * Fs * energy;
		vec3 kd = (1.0 - Fs) * (1.0 - metallic);
		vec3 base = kd * albedo / PI + spec;
		if (gSheen > 0.0) base += gSheen * gSheenTint * D_Charlie(gSheenRough, NdotH) * V_Neubelt(NdotV, NdotL);
		if (gCoat > 0.0) {
			float Fc = F_Schlick(VdotH, vec3(0.04)).x * gCoat;
			float cr = max(gCoatRough, 0.03);
			base = base * gCoatTint * (1.0 - Fc) + vec3(D_GGX(NdotH, cr) * V_Smith(NdotV, NdotL, cr) * Fc);
		}
		Lo += base * radiance * NdotL;
	}
	// Ambient light: specular along the GGX lobe, with the multiple scattering (Fdez-Aguera) and the specular
	// occlusion; diffuse what the specular left. From the light probes where they are ready (bounced light, the sky
	// only through openings: sharp from the HDRI where the probe saw it); else from the HDRI alone (its spherical
	// harmonics), darker inside the sun shadow
	vec2 ab = EnvBRDF(roughness, NdotV);
	vec3 FssEss = F0 * ab.x + F90Of(F0) * ab.y;
	float Ems = 1.0 - (ab.x + ab.y);
	vec3 Favg = F0 + (F90Of(F0) - F0) / 21.0;
	vec3 FmsEms = Ems * FssEss * Favg / (1.0 - Ems * Favg);
	vec3 irradiance = SkyIrradiance(N);
	vec3 R = gAniso > 0.0 ? AnisoReflect(N, V, roughness, gAniso, gTangent) : reflect(-V, N);
	vec3 probeIrradiance;
	vec4 probeReflected;
	float probes = ProbeLight(P, N, V, R, probeIrradiance, probeReflected);
	// The HDRI's reflection: where the probes are not, or saw the sky
	vec3 envSpecular = vec3(0.0);
	if (probes < 1.0 || probeReflected.a > 1e-3)
		envSpecular = gAniso > 0.0 ? SkySeen(R, roughness * F.EnvParams.w) : EnvSpecularLight(N, V, roughness);
	if (probes > 0.0) {
		irradiance = mix(irradiance, probeIrradiance, probes);
		// Wide lobes gather the light around them
		vec3 traced = mix(probeReflected.rgb + probeReflected.a * envSpecular, probeIrradiance, smoothstep(0.45, 0.85, roughness));
		envSpecular = mix(envSpecular, traced, probes);
	}
	vec3 diffuseIBL = irradiance * albedo * max(1.0 - FssEss - FmsEms, vec3(0.0)) * (1.0 - metallic);
	vec3 specIBL = envSpecular * FssEss + FmsEms * irradiance;
	float specOcclusion = SpecularOcclusion(NdotV, ao, roughness);
	vec3 ambient = diffuseIBL * ao + specIBL * specOcclusion;
#ifdef LNX_STYLE_AMBIENT
	ambient = LNX_STYLE_AMBIENT(styled, irradiance, specIBL);
	gReflectionWeight = gReflection = vec3(0.0);   // (its reflections are its own: none of the screen)
#else
	gReflectionWeight = FssEss * specOcclusion;
	gReflection = envSpecular * gReflectionWeight;
	if (gSheen > 0.0) ambient += gSheen * gSheenTint * irradiance * 0.15 * ao;
	if (gCoat > 0.0) {
		float Fc = F_Schlick(NdotV, vec3(0.04)).x * gCoat;
		vec3 coat = EnvSpecularLight(N, V, max(gCoatRough, 0.03));
		coat = mix(coat, probeReflected.rgb + probeReflected.a * coat, probes);
		vec3 under = gCoatTint * (1.0 - Fc);
		ambient = ambient * under + coat * Fc * ao;
		gReflectionWeight = gReflectionWeight * under + Fc * ao;
		gReflection = gReflection * under + coat * Fc * ao;
	}
	// (the probes saw the sun's shadow themselves)
	if (F.Counts.z >= 0) {
		float sunSide = mix(mix(0.35, 1.0, gSunShadow), 1.0, probes);
		ambient *= sunSide;
		gReflectionWeight *= sunSide;
		gReflection *= sunSide;
	}
#endif
#ifdef LNX_STYLE_FINISH
	return LNX_STYLE_FINISH(styled, Lo + ambient);
#endif
	return Lo + ambient;
}
