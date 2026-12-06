// Text glyphs of Renderer2D. The atlas holds a signed distance in alpha (0.5 on the outline):
// coverage from how fast it changes on screen, sharp at any size and distance
#version 450 core

#ifdef VERTEX
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec4 a_Color;
layout(location = 2) in vec2 a_TexCoord;
layout(location = 3) in float a_TexIndex;
layout(location = 4) in int a_EntityID;

layout(std140, binding = 0) uniform Camera {
	mat4 u_ViewProjection;
};

layout(location = 0) out vec4 v_Color;
layout(location = 1) out vec2 v_TexCoord;
layout(location = 2) out flat int v_TexIndex;
layout(location = 3) out flat int v_EntityID;

void main() {
	v_Color = a_Color;
	v_TexCoord = a_TexCoord;
	v_TexIndex = int(a_TexIndex + 0.5);
	v_EntityID = a_EntityID;
	gl_Position = u_ViewProjection * vec4(a_Position, 1.0);
}

#elif defined(FRAGMENT)

layout(location = 0) out vec4 o_Color;
layout(location = 1) out int o_EntityID;

layout(location = 0) in vec4 v_Color;
layout(location = 1) in vec2 v_TexCoord;
layout(location = 2) in flat int v_TexIndex;
layout(location = 3) in flat int v_EntityID;

layout(binding = 0) uniform sampler2D u_Textures[32];

// (atlases have one level: no derivatives needed inside the switch)
#define T(i) case i: d = textureLod(u_Textures[i], v_TexCoord, 0.0).a; break;

void main() {
	float d = 0.0;
	switch (v_TexIndex) {
		T(0) T(1) T(2) T(3) T(4) T(5) T(6) T(7) T(8) T(9) T(10) T(11) T(12) T(13) T(14) T(15)
		T(16) T(17) T(18) T(19) T(20) T(21) T(22) T(23) T(24) T(25) T(26) T(27) T(28) T(29) T(30) T(31)
	}
	float coverage = clamp((d - 0.5) / max(fwidth(d), 1e-4) + 0.5, 0.0, 1.0);
	if (coverage * v_Color.a < 0.01) discard;
	o_Color = vec4(v_Color.rgb, v_Color.a * coverage);
	o_EntityID = v_EntityID;
}

#endif
