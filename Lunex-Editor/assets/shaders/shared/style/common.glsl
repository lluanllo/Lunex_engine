// What every shader of the user (.lushader, Renderer/Style) can use, the same on every graphics API. The renderer
// declares LnxValues (Renderer/Style/StyleFrame.h) before it; style/end.glsl takes the names away after the user's code.

#define Time (LnxValues[0].x)                      // seconds
#define Resolution (LnxValues[0].yz)               // of the image, in pixels
#define PixelSize (1.0 / LnxValues[0].yz)          // of one, in uv
#define CameraPosition (LnxValues[9].xyz)
#define ViewProjection mat4(LnxValues[5], LnxValues[6], LnxValues[7], LnxValues[8])

float Luminance(vec3 color) { return dot(color, vec3(0.2126, 0.7152, 0.0722)); }

// 0..1 in `count` flat tones; `soft` (0..1) melts the edges between them
float Steps(float x, float count, float soft) {
	count = max(floor(count + 0.5), 1.0);
	x = clamp(x, 0.0, 1.0) * count;
	float tone = floor(x);
	tone += smoothstep(1.0 - max(soft, 1e-4), 1.0, x - tone);
	return clamp(tone / count, 0.0, 1.0);
}
float Steps(float x, float count) { return Steps(x, count, 0.0); }

vec2 Rotate(vec2 p, float degrees) {
	float a = radians(degrees), c = cos(a), s = sin(a);
	return vec2(c * p.x - s * p.y, s * p.x + c * p.y);
}

// The same number, 0..1, for the same place
float Random(vec2 p) {
	vec3 q = fract(vec3(p.xyx) * 0.1031);
	q += dot(q, q.yzx + 33.33);
	return fract((q.x + q.y) * q.z);
}
// Smooth, 0..1
float Noise(vec2 p) {
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(Random(i), Random(i + vec2(1.0, 0.0)), f.x), mix(Random(i + vec2(0.0, 1.0)), Random(i + vec2(1.0, 1.0)), f.x), f.y);
}
float Fbm(vec2 p) {
	float sum = 0.0, weight = 0.5;
	for (int i = 0; i < 5; i++) { sum += Noise(p) * weight; p = Rotate(p, 37.0) * 2.03 + 11.7; weight *= 0.5; }
	return sum / 0.96875;
}

// Lines and dots drawn on the image: 1 on the ink. pixel: where; spacing: pixels from one to the next; ink: how much of
// it they cover, 0..1
float Lines(vec2 pixel, float degrees, float spacing, float ink) {
	float d = abs(fract(Rotate(pixel, degrees).y / spacing) - 0.5) * 2.0, edge = 2.0 / spacing;
	return ink <= 0.0 ? 0.0 : 1.0 - smoothstep(ink - edge * 0.5, ink + edge * 0.5, d);
}
float Dots(vec2 pixel, float degrees, float spacing, float ink) {
	vec2 q = fract(Rotate(pixel, degrees) / spacing) - 0.5;
	float edge = 1.0 / spacing, r = sqrt(clamp(ink, 0.0, 1.0)) * 0.7072;
	return ink <= 0.0 ? 0.0 : 1.0 - smoothstep(r - edge, r + edge, length(q));
}

vec3 ToHsv(vec3 c) {
	vec4 p = c.g < c.b ? vec4(c.bg, -1.0, 2.0 / 3.0) : vec4(c.gb, 0.0, -1.0 / 3.0);
	vec4 q = c.r < p.x ? vec4(p.xyw, c.r) : vec4(c.r, p.yzx);
	float d = q.x - min(q.w, q.y);
	return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + 1e-10)), d / (q.x + 1e-10), q.x);
}
vec3 FromHsv(vec3 c) {
	vec3 p = abs(fract(c.xxx + vec3(1.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
	return c.z * mix(vec3(1.0), clamp(p - 1.0, 0.0, 1.0), c.y);
}
