# ADR 0005 — Viewport rendering and previews

Retain the Dawn surface lifecycle and keep the authoring core graphics-independent. The editor extracts display records, resolves asset images using Qt's existing PNG handler and owns selection, camera and drag previews. A drag captures a document revision and publishes one transform command at release. The renderer consumes ordered, read-only geometry and caches GPU resources per device.

Use CPU affine expansion and CPU reverse-order picking for the initial workloads. Batch only consecutive compatible draws. Subtree invalidation and the existing touched-record journal remain sufficient for committed edits. Full runtime snapshots are unnecessary during pointer motion.
