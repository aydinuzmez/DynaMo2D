# Rendering architecture

Qt Widgets embeds a native QWindow. The macOS adapter attaches a CAMetalLayer and the Windows adapter supplies an HWND. Dawn selects the explicit hardware backend. The editor owns the camera, selection, asset resolution and transform previews. It presents read-only geometry to the renderer through `render::Geometry`, `render::Camera` and `render::Images`. The renderer owns GPU resources and never edits the project.

On topology changes the adapter extracts a deterministic parent-first snapshot. On regular object commits it refreshes affected descendants using the world-transform cache. Drag previews use temporary transforms over the affected subtree. The Phase 02 project JSON and command API remain unchanged. A loaded asset reference is drawn as a default-sized quad. Demo materials and mesh topology are transient editor data.

A pre-edit audit measured an approximately 100-node branch edit plus reevaluation at 22.1, 34.9 and 47.8 µs in 1,000-, 10,000- and 100,000-object scenes. Commands stage touched records and edges. Preview movement does not rebuild a runtime snapshot or publish a transaction. See [resource management](GPU_RESOURCE_MANAGEMENT.md) and [performance](../development/PERFORMANCE_BASELINE.md).

The renderer keeps a single painter-ordered indexed pass, with editor overlays submitted in order around the scene. Clipping splits textured batches at mask boundaries. A stencil polygon gates fragments through the inclusive end slot in evaluated painter order. Inverse clipping keeps fragments outside the polygon. The first valid mask in draw order owns an overlapping interval within each rig instance. Desktop GPU verification is complete for Metal only.
