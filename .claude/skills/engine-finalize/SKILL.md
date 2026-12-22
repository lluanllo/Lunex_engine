---
name: engine-finalize
description: Finish a Lunex engine coding task or milestone: verify evidence, update docs, refresh the Graphify project map incrementally, inspect the diff, and leave a concise handoff.
---
# Finalize an engine task
1. Check `git status --short` and `git diff --stat`; inspect the diff for unrelated edits, generated files, accidental binaries and secrets.
2. Verify that the reported builds/tests/benchmarks were actually run. If not, state exactly what remains unverified.
3. If public contracts, architecture, build steps or important behaviour changed, update the matching document in `docs/AI/` and run `python scripts/CheckDocs.py --docs`. Do not write long narrative status reports.
4. If source, headers, shaders, build files or architecture docs changed and Graphify is installed:
   - Run `graphify update .` from the engine repository root: it updates the graph, or creates it when there is none, without an LLM. `.graphifyignore` limits it to Lunex's own source.
   - Check it with `python scripts/CheckDocs.py --graph`.
   - Keep graph output out of the conversation; report only whether it refreshed and the concise summary/report path.
   - Do not rebuild the full graph for a documentation-only typo or a no-op task.
5. Check `git status --short` again and note any Graphify output that should be ignored or committed according to the project's policy.
6. Return a compact handoff: completed, changed files, verification evidence, known limitations, Graphify status, next step. Do not commit or push unless explicitly requested.
