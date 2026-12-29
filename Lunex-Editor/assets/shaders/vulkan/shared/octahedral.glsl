// Octahedral map of directions onto the square [-1, 1]^2, and the tiles of the light probe atlases built on it
// (Renderer/Vulkan/SceneRenderer/Lighting/ProbeVolume). A tile is `size` texels wide: the map inside, a border of one
// texel around it that repeats the texels across each edge, so bilinear reads never cross into the next probe.
// Shared by raster/gi/probe_update.comp (writes the tiles), raster/lib/probes.glsl (reads them), gbuffer.glsl (tangents) and
// cloud_dome.glsl (the clouds all around)

#ifndef LNX_OCTAHEDRAL
#define LNX_OCTAHEDRAL

vec2 SignNotZero(vec2 v) { return vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0); }

vec2 OctEncode(vec3 n) {
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * SignNotZero(n.xy);
}

vec3 OctDecode(vec2 e) {
	vec3 v = vec3(e, 1.0 - abs(e.x) - abs(e.y));
	if (v.z < 0.0) v.xy = (1.0 - abs(v.yx)) * SignNotZero(v.xy);
	return normalize(v);
}

// Direction of texel `t` of a tile. Border texels lie past an edge of the map: past an edge the map goes on
// mirrored (the point (1 + e, y) is the direction of (1 - e, -y)), so they hold the light of that direction
vec3 TileTexelDirection(ivec2 t, int size) {
	vec2 e = (vec2(t - 1) + 0.5) / float(size - 2) * 2.0 - 1.0;
	if (abs(e.x) > 1.0) { e.x = sign(e.x) * 2.0 - e.x; e.y = -e.y; }
	if (abs(e.y) > 1.0) { e.y = sign(e.y) * 2.0 - e.y; e.x = -e.x; }
	return OctDecode(e);
}

// Atlas uv of direction d in the tile of probe `slot` (`cols` tiles per row; `texel`: 1 / atlas size)
vec2 TileUV(int slot, int cols, int size, vec3 d, vec2 texel) {
	vec2 origin = vec2(slot % cols, slot / cols) * float(size);
	return (origin + 1.0 + (OctEncode(d) * 0.5 + 0.5) * float(size - 2)) * texel;
}

#endif
