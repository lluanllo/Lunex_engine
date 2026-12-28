// Inputs from mesh.vert and outputs of a material's fragment stage.
// Opaque materials fill the G-buffer (gbuffer.glsl), lit later by scene/lighting.frag;
// FORWARD ones (glass, blended graph materials) shade themselves into the HDR image. DECAL ones paint over the G-buffer (decal.glsl).

#ifndef FORWARD
#include "gbuffer.glsl"
#endif
#ifdef DECAL
#include "decal.glsl"
#else

#ifdef VOXEL
#include "voxel_inputs.glsl"
#else
layout(location = 0) in vec3 vPos;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUV;
layout(location = 3) in vec3 vTangent;
layout(location = 4) in vec3 vBitangent;
layout(location = 7) in vec2 vUV1;        // second UV set
layout(location = 8) in vec4 vColor;      // vertex color
layout(location = 9) flat in int vInstance;   // into Inst (common.glsl)
#endif

#ifdef FORWARD
layout(location = 0) out vec4 oColor;
layout(location = 1) out int oEntity;
#else
layout(location = 0) out vec4 oEmission;
layout(location = 1) out int oEntity;
layout(location = 2) out vec4 oNormalRough;
layout(location = 3) out vec4 oSurface;
layout(location = 4) out vec4 oAlbedo;
layout(location = 5) out ivec4 oLobes;
layout(location = 6) out vec2 oVelocity;
layout(location = 5) in vec4 vClip;
layout(location = 6) in vec4 vPrevClip;
void WriteGBuffer(GSurface s) {
	oEmission = vec4(max(s.Emission, vec3(0.0)), clamp(s.Aniso, 0.0, 1.0));
	oNormalRough = vec4(s.N, s.Roughness);
	oSurface = vec4(clamp(s.F0, 0.0, 1.0), clamp(s.AO, 0.0, 1.0));
	oAlbedo = vec4(clamp(s.Albedo, 0.0, 1.0), clamp(s.Metallic, 0.0, 1.0));
	oLobes = PackLobes(s);
	oVelocity = (vClip.xy / vClip.w - vPrevClip.xy / vPrevClip.w) * 0.5;   // screen uv moved since last frame
}
#endif
#endif
