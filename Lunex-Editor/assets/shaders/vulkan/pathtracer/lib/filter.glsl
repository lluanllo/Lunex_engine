// Denoiser, second version: packed guides and shared memory helpers
// Needs: compute.glsl (included before by the stage)

// Normal (11 + 11 bits) and roughness (7) as a float that is never a NaN or a denormal (bit 30 is 0, bit 29 is 1) | distance (0 = sky, negative = behind glass, in a mirror)
// (the lowest 8 bits of the distance are the hash of the surface)
vec2 packFilterGuide(vec4 guide, float hash) {
	if (guide.w <= 0.0) return vec2(uintBitsToFloat(1u << 29), 0.0);
	vec2 o = clamp(octEncode(guideNormal(guide)) * 0.5 + 0.5, 0.0, 1.0);
	uint bits = uint(o.x * 2047.0 + 0.5) | (uint(o.y * 2047.0 + 0.5) << 11) | ((guide.w < 0.6 ? 127u : uint(clamp(guide.y, 0.0, 1.0) * 126.0 + 0.5)) << 22) | (1u << 29);
	float z = uintBitsToFloat((floatBitsToUint(max(guide.z, 1e-6)) & 0xFFFFFF00u) | uint(hash - 1.0));
	return vec2(uintBitsToFloat(bits), fract(guide.w) > 0.1 && guide.w > 0.6 ? -z : z);
}
float filterHash(float z) { return z == 0.0 ? 0.0 : float(floatBitsToUint(z) & 255u) + 1.0; }
vec3 filterNormal(float g) { uint b = floatBitsToUint(g); return octDecode(vec2(float(b & 2047u), float((b >> 11) & 2047u)) / 2047.0 * 2.0 - 1.0); }
float filterRough(float g) { return min(float((floatBitsToUint(g) >> 22) & 127u) / 126.0, 1.0); }
bool filterVolume(float g) { return ((floatBitsToUint(g) >> 22) & 127u) == 127u; }
float comp(vec3 c) { float l = luma(c); return l / (1.0 + l); }
// Lengths of the histories (whole numbers up to 127) with the surface they belong to (4 + 4 bits)
vec2 packBook(float lenD, float lenS, float hash) { uint h = uint(max(hash - 1.0, 0.0)); return clamp(floor(vec2(lenD, lenS) + 0.5), vec2(1.0), vec2(127.0)) + 128.0 * vec2(float(h & 15u), float(h >> 4)); }
float bookHash(vec2 b) { return b.x <= 0.0 ? 0.0 : floor(b.x / 128.0) + 16.0 * floor(b.y / 128.0) + 1.0; }
vec2 bookLengths(vec2 b) { return mod(b, 128.0); }
