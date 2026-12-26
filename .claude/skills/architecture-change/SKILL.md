---
name: architecture-change
description: Design a significant Lunex engine API or subsystem change before implementation, especially changes spanning modules, serialization, lifecycle, ECS, threading, or editor/runtime boundaries.
---
# Architecture change workflow
1. State the problem, user-visible behavior and acceptance criteria.
2. Query Graphify if a graph exists; use Haiku Explore to locate concrete files, symbols, call sites and module dependencies.
3. Read the actual declarations and implementations that establish current behavior. A graph is an index, not proof of implementation.
4. Ask the Opus architecture reviewer for a short design review when there are cross-module effects or non-trivial trade-offs.
5. Define ownership/lifetime, threading, error handling, serialization/version migration, editor/runtime split, backend differences and compatibility.
6. Prefer one coherent API over parallel duplicate systems. Explain why existing APIs cannot be extended before creating new abstractions.
7. Write a short ADR in the repository's existing architecture-doc location (discover it first). Include decision, alternatives, consequences and migration.
8. Delegate a bounded implementation to Sonnet. Build and test through `/build-verify`.
