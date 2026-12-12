# ADR 0006 — Rig definitions and evaluation

The project remains the authoritative registry. A typed payload on a project node identifies rig definitions. Parent edges and setup transforms reuse the existing hierarchy. The journal owns edits to these records. An immutable compiled rig owns dense runtime indices. Each pose instance owns its own overrides and evaluated transforms. Rendering consumes evaluated data.

## Trade-offs

A single registry lets existing edit guards, rollback, identity and notifications cover cross-record references. Rig structural edits validate staged registry data before committing. Ordinary transform edits keep their incremental path. The runtime compiles once per definition revision and uses contiguous pose arrays and subtree spans. Constrained poses rebuild input FK for deterministic restarts and propagate affected subtrees after each solver. Future profiling can guide finer invalidation without altering project identity or file format.
