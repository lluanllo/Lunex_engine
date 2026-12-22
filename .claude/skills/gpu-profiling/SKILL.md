---
name: gpu-profiling
description: Establish a trustworthy CPU/GPU performance baseline and investigate bottlenecks in Lunex rendering or runtime systems.
---
# GPU and engine profiling workflow
1. Define the question: frame time, CPU submission, GPU pass, memory, stutter, throughput, or scaling.
2. Record hardware, driver, API, build mode, resolution, scene, camera, entity count, warm-up, sample count and synchronization settings.
3. Capture a baseline over repeated runs; report median and spread, not a single best frame.
4. Use existing profiler instrumentation, timestamps, RenderDoc or other installed tools. Do not introduce an expensive profiling framework just for one measurement without approval.
5. Separate CPU, GPU, memory bandwidth, synchronization, allocation, shader compilation, streaming and driver costs.
6. Ask Opus performance auditor for high-risk or ambiguous bottlenecks; use Sonnet for routine instrumentation and small fixes.
7. Change one major variable at a time, repeat the same workload and compare. Keep the benchmark scene and script with the result.
8. Do not claim a speedup unless the measured result is repeatable and the workload is equivalent.
