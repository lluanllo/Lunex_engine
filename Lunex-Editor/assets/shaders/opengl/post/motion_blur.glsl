#version 450 core

/**
 * PostProcess - Motion blur (MotionBlurPass)
 *
 * Each pixel gathers the HDR image along the way it moved on the screen while the shutter was
 * open. A mesh pixel moves with the camera and with its entity: the G-buffer gives its world
 * position and entity, the motion table what each moving entity did since last frame. The rest
 * (sky) moves only with the camera: reprojected from the depth.
 * Same blur as the Vulkan raster (vulkan/raster/post/motion_blur.frag).
 */

#ifdef VERTEX

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoords;

layout(location = 0) out vec2 v_TexCoords;

void main() {
	v_TexCoords = a_TexCoords;
	gl_Position = vec4(a_Position, 1.0);
}

#elif defined(FRAGMENT)

layout(location = 0) out vec4 FragColor;
layout(location = 0) in vec2 v_TexCoords;

layout(binding = 0) uniform sampler2D u_Color;
layout(binding = 1) uniform sampler2D gPositionSpecular;
layout(binding = 2) uniform isampler2D gEntityID;
layout(binding = 3) uniform sampler2D gDepth;

layout(std140, binding = 0) uniform MotionBlurParams {
	mat4 u_PrevViewProj;
	mat4 u_Reproject;       // this frame's clip space to last frame's (pixels without a mesh)
	vec4 u_Blur;            // texel xy, shutter (fraction of the frame), longest blur (uv)
	int  u_Samples;
	int  u_TableMask;       // motion table size - 1 (-1: no mesh moved)
	int  u_Pad0, u_Pad1;
};

// Open addressing table of the entities that moved since last frame (MeshMotionTable)
struct MotionEntry {
	ivec4 Key;               // x: entity ID (kEmpty: free slot)
	mat4 PreviousFromCurrent;
};
layout(std430, binding = 6) readonly buffer MotionTable {
	MotionEntry u_Motion[];
};
const int kEmpty = int(0x80000000);

float IGN(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }

// Same hash as MeshMotionTable::Slot
int Slot(int entity) { return int((uint(entity) * 2654435761u) >> 8u) & u_TableMask; }

mat4 EntityMotion(int entity) {
	if (u_TableMask < 0 || entity < 0) return mat4(1.0);
	int slot = Slot(entity);
	for (int probe = 0; probe <= u_TableMask; probe++) {
		int key = u_Motion[slot].Key.x;
		if (key == entity) return u_Motion[slot].PreviousFromCurrent;
		if (key == kEmpty) break;
		slot = (slot + 1) & u_TableMask;
	}
	return mat4(1.0);
}

// Screen uv moved since last frame
vec2 Velocity(vec2 uv, float depth) {
	vec4 prev;
	if (depth < 1.0) {
		vec3 world = textureLod(gPositionSpecular, uv, 0.0).xyz;
		int entity = texelFetch(gEntityID, ivec2(uv * vec2(textureSize(gEntityID, 0))), 0).r;
		prev = u_PrevViewProj * (EntityMotion(entity) * vec4(world, 1.0));
	}
	else prev = u_Reproject * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
	if (prev.w <= 1e-6) return vec2(0.0);
	return uv - (prev.xy / prev.w * 0.5 + 0.5);
}

void main() {
	vec2 uv = v_TexCoords;
	vec4 center = textureLod(u_Color, uv, 0.0);
	float depth = textureLod(gDepth, uv, 0.0).r;
	vec2 v = Velocity(uv, depth) * u_Blur.z;
	float len = length(v);
	if (len > u_Blur.w) v *= u_Blur.w / len;
	float pixels = length(v / u_Blur.xy);
	if (pixels < 0.5) { FragColor = center; return; }

	int n = clamp(u_Samples, 2, 64);
	float jitter = IGN(gl_FragCoord.xy) - 0.5;
	vec4 sum = center;
	float weight = 1.0;
	for (int i = 0; i < n; i++) {
		float t = (float(i) + 0.5 + jitter) / float(n) - 0.5;   // shutter centered on the frame
		vec2 s = uv + v * t;
		float sd = textureLod(gDepth, s, 0.0).r;
		// A still mesh in front does not smear over what moves behind it
		float w = 1.0;
		if (sd < depth) w = clamp(length(Velocity(s, sd) * u_Blur.z / u_Blur.xy) / pixels, 0.0, 1.0);
		sum += textureLod(u_Color, s, 0.0) * w;
		weight += w;
	}
	FragColor = sum / weight;
}

#endif
