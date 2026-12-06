// Light transport: everything a stage that follows paths needs, in order.
// The ray generation stages and the inline compute passes start with this file.

#include "common.glsl"
#include "cache.glsl"
#include "bsdf.glsl"
#include "caustics.glsl"
#include "lights.glsl"
#include "raygen.glsl"
#include "path.glsl"
#include "medium.glsl"
