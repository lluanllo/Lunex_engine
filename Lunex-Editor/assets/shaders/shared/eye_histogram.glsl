// How many samples of an HDR image fall in each stop of luminance (Renderer/PostProcess/EyeAdaptation.h). Compute.
// One sample every 4 pixels, between two of them each way; the middle of the image counts more, as in a camera.
// Needs: tHDR, Bins[] and P (ivec2 Samples; float MinStop, MaxStop)

layout(local_size_x = 16, local_size_y = 16) in;

const uint kBins = 128u;
shared uint sBins[kBins];

void main() {
	if (gl_LocalInvocationIndex < kBins) sBins[gl_LocalInvocationIndex] = 0u;
	barrier();
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (all(lessThan(p, P.Samples))) {
		const vec2 uv = (vec2(p) + 0.5) / vec2(P.Samples);
		const float l = dot(textureLod(tHDR, uv, 0.0).rgb, vec3(0.2126, 0.7152, 0.0722));
		// (not a number, or black: the first bin)
		const float stop = l > 0.0 && !isinf(l) ? log2(l) : P.MinStop;
		const uint bin = uint(clamp((stop - P.MinStop) / (P.MaxStop - P.MinStop), 0.0, 0.9999) * float(kBins));
		const vec2 c = uv * 2.0 - 1.0;
		atomicAdd(sBins[bin], 1u + uint(3.0 * exp(-2.0 * dot(c, c)) + 0.5));
	}
	barrier();
	if (gl_LocalInvocationIndex < kBins && sBins[gl_LocalInvocationIndex] > 0u) atomicAdd(Bins[gl_LocalInvocationIndex], sBins[gl_LocalInvocationIndex]);
}
