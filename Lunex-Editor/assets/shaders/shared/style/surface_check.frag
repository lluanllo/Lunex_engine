#version 460
// A surface shader of the user on its own, to find its errors (Renderer/Style/StyleSource)
layout(location = 0) out vec4 oColor;
layout(set = 0, binding = 0) uniform sampler2D LnxTexture0;
layout(set = 0, binding = 1) uniform sampler2D LnxTexture1;
layout(set = 0, binding = 2) uniform sampler2D LnxTexture2;
layout(set = 0, binding = 3) uniform sampler2D LnxTexture3;
#define LNX_CAMERAPOS vec3(0.0)

// @LNX_STYLE@

void main() {
	LnxMaterial m;
	m.UV = gl_FragCoord.xy; m.Position = m.LocalPosition = m.View = m.Normal = m.Color = m.Emission = vec3(1.0);
	m.Metallic = m.Roughness = m.Alpha = m.Occlusion = 1.0;
	my_surface(m);
	oColor = vec4(m.Color + m.Emission + m.Normal, m.Alpha + m.Metallic + m.Roughness + m.Occlusion);
}
