# Render batching

Geometry expansion produces a shared vertex stream and 32-bit index stream. Consecutive entries with identical texture, blend and filtering can share a draw. The renderer preserves painter order across incompatible materials and overlays. Static index data uploads again only when the index stream changes. Compatible bind groups and pipelines are reused across frames.

The current path rebuilds the submitted geometry on redraw. Per-object GPU buffers and unordered material sorting are unnecessary. Future optimization can cache static geometry or use instancing if measured project workloads justify it.
