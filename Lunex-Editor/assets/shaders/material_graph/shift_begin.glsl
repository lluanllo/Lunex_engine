// Around the code of a material graph with screen derivatives (relief), in the raster renderers: see derivatives.glsl.
// This goes after the LNX_ inputs of the renderer, whose values it takes from the pixel next to this one when it is told to

int gPass = 2, gSlot = 0;
vec2 gShiftUV, gShiftUV1;
vec3 gShiftPos, gShiftNormal;
vec4 gShiftColor;
void lnxShift(vec2 s) {
	gShiftUV = LNX_UV + dFdx(LNX_UV) * s.x + dFdy(LNX_UV) * s.y;
	gShiftUV1 = LNX_UV1 + dFdx(LNX_UV1) * s.x + dFdy(LNX_UV1) * s.y;
	gShiftPos = LNX_POS + dFdx(LNX_POS) * s.x + dFdy(LNX_POS) * s.y;
	gShiftNormal = normalize(LNX_NORMAL + dFdx(LNX_NORMAL) * s.x + dFdy(LNX_NORMAL) * s.y);
	gShiftColor = LNX_COLOR + dFdx(LNX_COLOR) * s.x + dFdy(LNX_COLOR) * s.y;
}
// (the whole lighting: not for a run of which only the derivatives count)
vec3 lnxLightOnce(vec3 albedo, float metallic, float roughness, float specular, vec3 N, float ao) {
	return gPass == 2 ? lnx_light(albedo, metallic, roughness, specular, N, ao) : vec3(0.0);
}

#undef LNX_UV
#undef LNX_UV1
#undef LNX_POS
#undef LNX_NORMAL
#undef LNX_COLOR
#define LNX_UV gShiftUV
#define LNX_UV1 gShiftUV1
#define LNX_POS gShiftPos
#define LNX_NORMAL gShiftNormal
#define LNX_COLOR gShiftColor
#define lnx_light lnxLightOnce
#include "derivatives.glsl"
