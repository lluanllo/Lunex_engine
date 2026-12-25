// Material graph library: Image textures: colour spaces, bicubic filtering, box / sphere / tube projections

// (a renderer that draws smaller than it shows defines its own, with a mip bias)
#ifndef LNX_TEXTURE
#define LNX_TEXTURE(s, uv) texture(s, uv)
#endif

// ---------------- Image texture (Blender: interpolation, projection, extension, color space, alpha) ----------------
vec3 lnx_srgb_to_linear(vec3 c) {
	c = max(c, vec3(0.0));
	return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

// Bicubic B-spline filtering with 4 bilinear taps
vec4 lnx_texture_bicubic(sampler2D s, vec2 uv) {
	vec2 size = vec2(textureSize(s, 0));
	vec2 st = uv * size - 0.5;
	vec2 i = floor(st), f = st - i;
	vec2 f2 = f * f, f3 = f2 * f;
	vec2 w0 = (1.0 / 6.0) * (-f3 + 3.0 * f2 - 3.0 * f + 1.0);
	vec2 w1 = (1.0 / 6.0) * (3.0 * f3 - 6.0 * f2 + 4.0);
	vec2 w2 = (1.0 / 6.0) * (-3.0 * f3 + 3.0 * f2 + 3.0 * f + 1.0);
	vec2 w3 = (1.0 / 6.0) * f3;
	vec2 g0 = w0 + w1, g1 = w2 + w3;
	vec2 h0 = (w1 / g0) - 0.5 + i, h1 = (w3 / g1) + 1.5 + i;
	vec4 t00 = LNX_TEXTURE(s, (vec2(h0.x, h0.y) + 0.5) / size), t10 = LNX_TEXTURE(s, (vec2(h1.x, h0.y) + 0.5) / size);
	vec4 t01 = LNX_TEXTURE(s, (vec2(h0.x, h1.y) + 0.5) / size), t11 = LNX_TEXTURE(s, (vec2(h1.x, h1.y) + 0.5) / size);
	return g0.y * (g0.x * t00 + g1.x * t10) + g1.y * (g0.x * t01 + g1.x * t11);
}

// ext: 0 Repeat, 1 Extend, 2 Clip, 3 Mirror   interp: 0 Linear, 1 Closest, 2 Cubic
vec4 lnx_image_sample(sampler2D s, vec2 uv, int ext, int interp) {
	vec2 raw = uv;
	if (ext == 1) uv = clamp(uv, 0.0, 1.0);
	else if (ext == 3) uv = 1.0 - abs(fract(uv * 0.5) * 2.0 - 1.0);
	vec4 c;
	if (interp == 1) {
		vec2 sz = vec2(textureSize(s, 0));
		vec2 p = (ext == 0) ? fract(uv) : clamp(uv, 0.0, 0.99999);
		c = texelFetch(s, ivec2(p * sz), 0);
	}
	else if (interp == 2) c = lnx_texture_bicubic(s, uv);
	else c = LNX_TEXTURE(s, uv);
	if (ext == 2 && (any(lessThan(raw, vec2(0.0))) || any(greaterThan(raw, vec2(1.0))))) c = vec4(0.0);
	return c;
}

// proj: 0 Flat, 1 Box (triplanar), 2 Sphere, 3 Tube
vec4 lnx_image(sampler2D s, vec3 co, int proj, float blend, int ext, int interp) {
	if (proj == 1) {
		vec3 n = abs(normalize(LNX_NORMAL));
		vec3 w = pow(n, vec3(mix(32.0, 1.0, clamp(blend, 0.0, 1.0))));
		w /= max(w.x + w.y + w.z, 1e-5);
		return lnx_image_sample(s, co.yz, ext, interp) * w.x + lnx_image_sample(s, co.xz, ext, interp) * w.y + lnx_image_sample(s, co.xy, ext, interp) * w.z;
	}
	vec2 uv = co.xy;
	if (proj == 2) {
		vec3 d = co - vec3(0.5);
		uv = vec2(atan(d.y, d.x) / 6.28318530718 + 0.5, atan(d.z, length(d.xy)) / 3.14159265359 + 0.5);
	}
	else if (proj == 3) {
		vec3 d = co - vec3(0.5);
		uv = vec2(atan(d.y, d.x) / 6.28318530718 + 0.5, co.z);
	}
	return lnx_image_sample(s, uv, ext, interp);
}

// colorspace: 0 sRGB, 1 Linear, 2 Non-Color   alpha: 0 Straight, 1 Premultiplied, 2 Channel Packed, 3 None
vec4 lnx_image_post(vec4 c, int colorspace, int alpha) {
	if (alpha == 1 && c.a > 1e-5) c.rgb /= c.a;
	if (alpha == 3) c.a = 1.0;
	if (colorspace == 0) c.rgb = lnx_srgb_to_linear(c.rgb);
	return c;
}
