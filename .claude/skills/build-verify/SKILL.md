---
name: build-verify
description: Discover and execute the correct Lunex build/test workflow for a changed target, then report actual verification evidence.
---
# Build and verify Lunex
1. Inspect the repository's Premake scripts, Visual Studio solutions/projects, scripts, README and CI. Do not invent a build command.
2. Determine the narrowest affected target and required configuration (Debug/Release, x64, backend, editor/runtime).
3. Build the narrow target first. Capture the first useful compiler/linker error rather than flooding context with the full log.
4. Run relevant unit/integration tests and runtime smoke tests where available.
5. For shader changes, run the real shader compiler/cache path. For Vulkan changes, enable validation and inspect validation output. For RHI-shared changes, verify each claimed backend.
6. If a GUI test cannot be run in this environment, separate build verification from visual/runtime verification and state the gap.
7. Return exact command, target/configuration, result, relevant warnings, and next verification step. Never claim success without observing it.
