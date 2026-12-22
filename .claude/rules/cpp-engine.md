---
paths:
  - "**/*.h"
  - "**/*.hpp"
  - "**/*.cpp"
  - "**/*.cc"
  - "**/*.cxx"
---
# C++ implementation rules
- Match the existing language standard and formatting; do not upgrade the standard or add compiler flags without checking all supported toolchains.
- Follow existing ownership, reflection/serialization, ECS registration, module export, and error-handling conventions.
- Prefer RAII and explicit lifetime/ownership. Do not introduce owning raw pointers, hidden global state, or unbounded per-frame allocations.
- Check thread-safety and object lifetime across editor/runtime, async loading, hot reload, and shutdown paths.
- Keep public headers minimal; avoid exposing backend-specific types outside the appropriate abstraction boundary.
- Add regression tests for lifecycle, serialization, and edge cases when possible.
