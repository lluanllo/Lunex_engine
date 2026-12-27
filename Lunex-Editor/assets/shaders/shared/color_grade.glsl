// Colour grading of the linear image, exposed and before the tone mapping (Renderer/PostProcess/ColorGrade.h).
// white.xyz: gain of each cone response, white.w: saturation. shadows, mids, highlights .rgb: gain of the dark, the
// middle and the bright tones; shadows.w: contrast; mids.w: 0 = nothing to do

vec3 GradeColor(vec3 color, vec4 white, vec4 shadows, vec4 mids, vec4 highlights) {
	if (mids.w == 0.0) return color;
	const float kGrey = 0.18;
	// Linear sRGB to the responses of the eye (CAT02) and back
	const mat3 toCones = mat3(0.3904104, 0.0709145, 0.0231390, 0.5499170, 0.9631296, 0.1280152, 0.0089037, 0.0013584, 0.9362766);
	const mat3 fromCones = mat3(2.8587655, -0.2104296, -0.0418795, -1.6289669, 1.1583880, -0.1181260, -0.0248226, 0.0003204, 1.0686301);
	color = max(fromCones * (toCones * color * white.xyz), vec3(0.0));
	if (shadows.w != 1.0) color = kGrey * pow(color / kGrey, vec3(shadows.w));
	float light = dot(color, vec3(0.2126, 0.7152, 0.0722));
	color = max(mix(vec3(light), color, white.w), vec3(0.0));
	// How dark or bright, in stops from the middle grey
	float stops = log2(max(light, 1e-6) / kGrey);
	float dark = 1.0 - smoothstep(-4.0, 0.0, stops), bright = smoothstep(0.0, 3.0, stops);
	return color * (shadows.rgb * dark + mids.rgb * (1.0 - dark - bright) + highlights.rgb * bright);
}
