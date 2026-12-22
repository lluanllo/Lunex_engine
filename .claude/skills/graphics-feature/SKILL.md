---
name: graphics-feature
description: Plan or implement rendering, material, shader, RenderGraph, GPU-driven, ray-tracing, path-tracing, culling, lighting, or post-processing changes in Lunex.
---
# Rendering feature workflow
1. Map the feature to existing renderer, RHI, resource, shader, editor and serialization modules. Query Graphify and inspect actual code.
2. Separate desired behavior from current implementation and identify public/editor/runtime APIs.
3. Ask Opus graphics specialist to review the design for non-trivial GPU algorithms, Vulkan synchronization, BVH/acceleration structures, resource lifetime or cross-backend changes.
4. Define data flow: CPU ownership, GPU resource layout, shader interface, passes, dependencies, barriers, formats, lifetimes and fallback behavior.
5. Implement in the smallest layer that owns the responsibility. Avoid leaking Vulkan/OpenGL types into common APIs without a deliberate abstraction decision.
6. Add a minimal reproducible test scene or test case and make the feature visible in the editor only through the established editor workflow.
7. Verify shader compilation, validation output, runtime behavior and each relevant RHI backend. Do not substitute screenshots or source inspection for runtime verification.
8. If performance is part of the goal, capture a baseline and repeatable measurements before and after.
