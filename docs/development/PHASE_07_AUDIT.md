# Phase 07 editor audit

Historical snapshot. See the [verification report](PHASE_07_VERIFICATION.md) for the current state. Initial audit after the verified macOS Phase 06 closeout. The native editor is built around a single Qt main window and a Dawn viewport. The project journal remains the authoritative model.

| Area | Starting classification | Evidence and gap |
|---|---|---|
| Window and panels | Functional but requiring refinement | The hierarchy and animation areas are native docks. The hierarchy includes a read-only selection summary. Both docks start hidden. There are no named layouts or persistent workspace controls. |
| Menus and input | Functional but requiring refinement | File, View, Rig, Animation and Mesh actions use the shared registry. Mode, navigation and deformation tools are exposed through menus or shortcuts. Persistent shortcut editing and a contextual toolbar are missing. |
| Viewport and selection | Functional but requiring refinement | Picking, transform and deformation gestures use document IDs and transient previews. Viewport object and deformation sub-element selections, tree selection and animation selection have distinct owners. The tree follows selection by refresh rather than a shared model. |
| Hierarchy and inspection | Incomplete | The tree uses an item widget with revision-based rebuilding. Commands for common rig operations exist. Search, filters, incremental model/view structure and reusable editable inspector controls are incomplete. |
| Rig assets and project | Functional but requiring refinement | Embedded and external rigs, linked characters, override editing, portable Save As and validation have working entry points. Recent projects, persistent recovery and a dedicated asset browser are missing. |
| Animation | Functional but requiring refinement | Animation is a dock with track widgets, Dopesheet and Graph tabs, shared clip model, playback and Auto Key. More complete channel filtering, curve visibility, timeline navigation and selection synchronization are needed. |
| Mesh, FFD, weights and warp | Functional but requiring refinement | Direct textured viewport manipulation, nonlinear preview and undo are verified. The mesh values, topology, weight, and lattice dialogs still expose operations that need integrated authoring controls. |
| Deformer Stack, Controls and Driven Parameters | Functional but requiring refinement | The authoritative systems are implemented and accessible through dialogs and menu actions. Docked inspection, authored property controls and interactive response editing are incomplete. |
| Graphics and engine regressions | Production-ready within prior verification scope | Phase 06 verified native Metal rendering and CPU/GPU deformation and authoritative history on macOS. Historical reference editor 4.3.00 interactions, Windows, and display scanout remain not verified. |
| Diagnostics and preferences | Incomplete | Status messages and modal errors exist. Unified searchable diagnostics, managed preferences and workspace recovery are missing. |

The initial presentation increment names the existing docks, separates the selection summary from the hierarchy, and adds persistent layouts before deeper model/view or authoring changes. It keeps workspace state outside project serialization and uses the established action registry for authoring tools. The supplied reference editor baseline and its version provenance remain authoritative.
