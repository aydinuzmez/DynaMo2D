# Animation channel extensibility audit

| Area | Existing contract | Readiness finding |
| --- | --- | --- |
| Identity and binding | Stable source rig, target ObjectId, clip-local key identity | Stable when timelines reorder and hierarchy changes preserve IDs. New deformers need persistent target identities before binding. |
| Values and interpolation | Numeric scalar and discrete string key values. Linear, stepped and normalized cubic easing. Color and vectors currently use scalar component channels. | Sparse mesh data, control grids and structured events need typed channel payloads and property-specific interpolation. Keep the scalar fast path. |
| Channel metadata | Enum ordinals, numeric range tests in runtime and validation, fixed name array in the editor | Confirmed extension blocker for independently defined channels. Before introducing one, centralize stable channel descriptors for target domain, value type, default/interpolation semantics and codec ID. Keep existing wire IDs stable. |
| Semantic composition | Setup-relative bone channels, absolute slots/constraints and ordered layers | Driven parameters require documented dependency and evaluation stages. Decide during Phase 06. |
| Serialization and compilation | JSON v4 with validated bounded channels. Compilation resolves indices against the captured rig revision. | New representations need explicit schema evolution and compiled channel dispatch. Avoid string dispatch per frame. Compatibility failures should remain explicit. |
| Editing and presentation | One project journal, atomic EditAnimationKeys, stable selection IDs, graph and timeline read the same clip | Extend the presentation from the same descriptors when new value types arrive. Structured values will need domain-specific editors. |
| Runtime constraints | Dense pose buffers and FK/constraint ordering remain independent of UI and renderer | Deformation, dirty dependency propagation and selective invalidation require a deliberate next-phase design. |

The audit records the enum/range coupling and structured value limitations. The existing channel behavior was retained during stabilization. Implement future channel dispatch only alongside the first real new target so its design can be tested against a concrete workload.

## Phase 06 implementation

The editor, rig validation and animation compiler share a channel metadata table. Existing v4 scalar and discrete channel IDs retain their values. New v5 scalar channels address persistent FFD vertex bindings, warp strengths and control points, and semantic rig controls. The runtime resolves targets to indices at compile time, and the existing journal, interpolation and layer machinery handle their keys. Sparse FFD records preserve mesh and vertex identity without storing evaluated geometry in the clip. Structured values and native vector controls remain open.
