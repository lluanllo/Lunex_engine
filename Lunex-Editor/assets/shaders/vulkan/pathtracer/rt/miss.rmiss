// Miss: the ray left the scene
// Compiled with: PT_TRACE, REORDER (with reordering), PT_COUNT (ray counters)

#include "../lib/common.glsl"

layout(location = 0) rayPayloadInEXT HitPayload payload;
void main() { payload.t = -1.0; }
