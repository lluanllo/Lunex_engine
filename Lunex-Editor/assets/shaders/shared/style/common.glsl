// What every shader of the user (.lushader, Renderer/Style) can use, the same on every graphics API. The renderer
// declares LnxValues (Renderer/Style/StyleFrame.h) before it; style/end.glsl takes the names away after the user's code.

#define Time (LnxValues[0].x)                      // seconds
#define Resolution (LnxValues[0].yz)               // of the image, in pixels
#define PixelSize (1.0 / LnxValues[0].yz)          // of one, in uv
#define CameraPosition (LnxValues[9].xyz)
#define ViewProjection mat4(LnxValues[5], LnxValues[6], LnxValues[7], LnxValues[8])

#include "tools.glsl"
#include "names.glsl"
