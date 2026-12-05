// Miss of shadow rays: the light is visible
// Compiled with: PT_TRACE, REORDER (with reordering), PT_COUNT (ray counters)

#include "../lib/common.glsl"

layout(location = 1) rayPayloadInEXT ShadowPayload shadow;
void main() { shadow.hit = 0; }
