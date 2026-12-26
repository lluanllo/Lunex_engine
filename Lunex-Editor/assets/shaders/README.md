# Shaders of the engine

Every shader of Lunex lives here, none inside a C++ file. They are compiled at run time:
OpenGL with the driver (through SPIR-V), Vulkan with shaderc. `ShaderSource`
(`Lunex/src/Renderer/Shaders/ShaderSource.h`) reads them and expands `#include "file"`
(path relative to the including file; every file goes in once, like `#pragma once`).

## Rules

- **One folder per renderer, one subfolder per purpose.** The folder says who uses the file,
  the name says what it does.
- **The extension says what the file is.** `.glsl` is code that other files include (no `main`),
  or an OpenGL shader that holds every stage (`#type vertex` / `#type fragment`).
  `.vert` `.frag` `.comp` `.rgen` `.rmiss` are one stage of a Vulkan pipeline.
- **`lib/` holds what several stages share.** A stage includes the libraries it needs, in order,
  and then has its own code.
- **The first lines of every file say what it is** and the definitions it is compiled with
  (`Compiled with: ...`). Variants of a stage are definitions, never copies of the file.
- **Generated code** (material graphs) goes between a `*_begin.glsl` and a `*_end.glsl`
  (Vulkan) or replaces the `// @LNX_GRAPH_CODE@` line of the template (OpenGL).

## Layout

```
material_graph/              functions the code of the material nodes calls (every renderer uses them):
                             library.glsl includes core, image, noise, textures and math
opengl/                      OpenGL renderer
  deferred/                  g-buffer (geometry) and lighting; geometry is also the material graph template
  forward/                   forward meshes (mesh.glsl, material graph template of the forward path)
  shadow/                    shadow maps: sun / spot (depth), point lights (depth_point), tinted shadows
  sky/                       skybox
  post/                      bloom, composite, SSR, SSGI, lens flare, light shafts (god_rays), motion blur
  outline/                   selection outline: silhouette, blur, composite
  editor/                    editor views: wireframe shading (wire)
  2d/                        Renderer2D: quads, circles, lines, text (signed distance glyphs)
  environment/               HDRI into a cube map, irradiance and specular prefilter (image based light)
  material/                  node previews of the material editor
vulkan/
  raster/                    Vulkan scene renderer (VulkanSceneRenderer), deferred
    lib/                     set 0 of every pass: frame data, lights, environment, shadows (frame; screen-space
                             passes take it alone), + bones, materials and mesh push constants (common),
                             surface lighting and shadow lookups (shading), light probe sampling (probes) and the
                             octahedral map it and the G-buffer share (octahedral), the path tracer's caustic
                             photons (caustics),
                             G-buffer layout and packing (gbuffer), material stage inputs/outputs (mesh_outputs)
    mesh/  shadow/           meshes into the G-buffer (with motion vectors), depth only passes (shadows, selection mask)
    scene/                   deferred lighting pass, its ambient occlusion, fog and local volumes laid over the image, sky,
                             fullscreen triangle
    volume/                  fog grid of the view (fog_*.comp, lib/fog_grid.glsl), bake of the local volumes
    gi/                      light probes: the path tracer's rays (pathtracer/rt/probe.rgen) into the probe atlases
    material/                material graph begin / end, node previews
    post/                    on the HDR image: SSR (+ ssr_resolve), SSGI, TAA, god rays (+ add_filtered), depth of field, motion blur
                             (motion_vectors = what TAA, motion blur and the upscaler share),
                             upscale_motion / upscale_attributes (DLSS inputs, depth + IDs at the view's size),
                             bloom, lens flare; composite to 8 bit, FXAA
    editor/  2d/             editor overlays (grid, outline, wireframe), Renderer2D (quads, circles, lines, text)
  pathtracer/                Vulkan path tracer (VulkanPathTracer)
    lib/                     scene data, BSDF, lights, radiance cache, path state, split tracer records,
                             participating media (medium: inside objects and the air of the world);
                             transport.glsl = everything a stage that follows paths needs
    material/                hit groups of the materials: classic PBR, graph begin + hit_main
    rt/                      ray tracing pipeline stages (ray generation, miss; probe.rgen: the raster's light probes,
                             caustics.rgen: photons for this tracer and the raster)
    wavefront/               compute passes of the split tracer that trace inline (ray queries)
    denoise/                 screen space filters of the traced light (v2: the same with fewer reads)
    cache/  geometry/        radiance cache resolve, skinning
    dlss/                    DLSS ray reconstruction (denoiser + upscaler): its guides, the bloom alpha of its image
    output/                  composite, resolve (TAA / upsampling), present into the viewport
```
