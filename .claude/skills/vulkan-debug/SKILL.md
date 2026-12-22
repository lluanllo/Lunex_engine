---
name: vulkan-debug
description: Diagnose Vulkan validation errors, synchronization hazards, descriptor/resource lifetime problems, rendering corruption, or backend-specific behavior in Lunex.
---
# Vulkan debugging workflow
1. Reproduce the issue with the smallest scene and note device, driver, build, validation-layer settings and exact frame/operation.
2. Capture the first validation error and nearby messages. Ignore cascades until the first invalid use is understood.
3. Trace the resource from creation through descriptor/binding, command recording, submission, synchronization and destruction.
4. Check image layouts, access masks, stage masks, queue-family ownership, barriers, descriptor lifetime, buffer alignment, format support and host/GPU synchronization.
5. Compare against the RHI abstraction and OpenGL behavior only where relevant; do not assume one backend's semantics apply to the other.
6. Propose the minimal correction and a regression test. Use Opus graphics specialist for subtle hazards or architectural fixes.
7. Re-run validation and confirm the original diagnostic is gone. Report remaining warnings separately.
