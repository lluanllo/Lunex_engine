// The World Volume in a grid fitted to the view (froxels): columns of FOG_TILE x FOG_TILE pixels, slices that
// grow with the distance (slice s ends at reach * ((s + 1) / slices)^2 along the ray, measured from the near plane).
// Volumes/FroxelFog fills it in raster/volume/fog_*.comp:
//   reach    2D: how far the farthest surface seen through each column is (light is not computed behind it)
//   light    light the medium scatters toward the viewer per unit of scattering, a 1 = computed
//   history  the same, averaged over the last frames
//   fog      rgb light gathered from the viewer to the end of the slice, a mean transmittance
// Needs frame.glsl and FOG_GRID (ivec4: columns, rows, slices, pixels per column), FOG_GL_DEPTH (depth holds GL z)

vec3 WorldAt(vec2 uv, float d) {
	float z = FOG_GL_DEPTH ? d * 2.0 - 1.0 : d;
	vec4 w = F.InvViewProj * vec4(uv * 2.0 - 1.0, z, 1.0);
	return w.xyz / w.w;
}
bool FogOn() { return F.VolAbsorb.w > 0.5; }
float FogReach() { return F.VolEmission.w; }
float FogDensity(vec3 p) { return min(exp(-F.VolHeight.y * (p.y - F.VolHeight.x)), 1.0); }

float FogSliceStart(float slice) { float x = slice / float(FOG_GRID.z); return FogReach() * x * x; }
float FogSliceOf(float t) { return sqrt(clamp(t / FogReach(), 0.0, 1.0)) * float(FOG_GRID.z); }
// Screen uv of a point of the grid (columns; the last ones may go past the edge of the image)
vec2 FogColumnUV(vec2 column) { return column * float(FOG_GRID.w) * F.Viewport.zw; }

#ifdef FOG_READ
// The fog from the viewer to a distance t along the ray of uv: light, mean transmittance.
// Columns that end before t hold no light up to there: the pixel takes the others (no edges of near objects
// in the fog behind them, no light of a room through its wall)
vec4 FogTo(vec2 uv, float t) {
	float s = FogSliceOf(t);
	float from = FogSliceStart(min(floor(s), float(FOG_GRID.z - 1)));
	float z = (max(s, 1.0) - 0.5) / float(FOG_GRID.z);   // texel k holds the fog up to the end of slice k
	vec2 grid = vec2(FOG_GRID.xy);
	vec2 g = uv * F.Viewport.xy / float(FOG_GRID.w) - 0.5;
	vec2 base = floor(g), f = g - base;
	vec4 sum = vec4(0.0);
	float wsum = 0.0;
	for (int i = 0; i < 4; i++) {
		vec2 o = vec2(i & 1, i >> 1);
		vec2 column = clamp(base + o, vec2(0.0), grid - 1.0);
		vec2 w2 = mix(1.0 - f, f, o);
		float w = w2.x * w2.y * (texelFetch(tFogReach, ivec2(column), 0).r >= from ? 1.0 : 1e-4) + 1e-7;
		sum += textureLod(tFog, vec3((column + 0.5) / grid, z), 0.0) * w;
		wsum += w;
	}
	return mix(vec4(0.0, 0.0, 0.0, 1.0), sum / wsum, min(s, 1.0));
}
#endif
