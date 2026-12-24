# Core project API

- `foundation/math.hpp` provides value math, affine conversion, inversion and bounds.
- `foundation/project.hpp` provides owner-thread queries, command execution, guarded transactions, undo, redo, committed events, runtime snapshots, history accounting and asset presence checks. The `undo_description()` and `redo_description()` queries return the name of the next step, such as Edit Slot, or an empty view when its history stack is empty.
- `foundation/project_format.hpp` provides ID codecs, deterministic JSON and filesystem load and save. Link the optional `foundation_format` target for this adapter.

Select a `Project`, read its `id()` and `revision()`, and supply both in `EditContext` for edits from external clients. Inspect records through `object()`, `asset()`, `children()`, `traversal()`, and `world_transform()`. Use `runtime_snapshot()` for an immutable, dense evaluation view. Check every `ProjectResult` and treat receipt IDs as the authoritative identities of created records.

The [headless request schema](schemas/project-edit.schema.json) describes the implemented JSON command shapes. The wire reader expects the revision as an unsigned integer token. Clients must preserve full 64-bit precision. The [command](../architecture/COMMAND_SYSTEM.md) and [event](../architecture/EVENT_SYSTEM.md) documents describe semantics beyond the schema.

## Rig API

Inspect rig types through `Project::object` and persistent IDs. `compile_rig(const Project&, ObjectId)` returns a shared definition with its document ID, revision, ordered bones, slots, skins and constraints. Construct a `RigPose`, apply transient bone, target, slot or skin inputs, then call `evaluate` and inspect `local`, `world`, `regions` and `diagnostics`.

Authoring uses `CreateObject::rig`, `UpdateRig`, `DuplicateBone`, and the existing transform, rename, reparent, asset and delete commands. Guard edits with `EditContext`. Typed creation and rig reference fields can refer to earlier typed creates in a group via `rig_transaction_ref`. Failed groups publish no committed change. `RigPose::commit_overrides` commits explicit bone overrides to setup as one guarded group.

## Linked character assets

Use a skeleton root ID as the persistent embedded rig identity. `CreateObject` with `CharacterDefinition` links a new character. `UpdateRig` replaces its sparse override maps. Remove a key or clear one optional property to inherit it. A bone setup override can replace the full affine or specify translation, rotation in radians and signed scale independently. Region offsets compose after the inherited region transform, and an image override references the owning project's asset registry. Constraint overrides can replace mix and bend. Skin selection is per character.

`Project::rig_revision`, `Project::rig_dependents` and `ProjectChange::changed_rigs` support revision checks and invalidation. `DuplicateRig` copies and remaps a rig's internal IDs. `MakeUnique` bakes overrides into an embedded copy and retains the character ID. For an external source, the format adapter prepares a validated copy and portable image references before submitting the same command. Both use project transactions and reuse image registrations.

`CharacterRigCache::resolve` returns a shared immutable definition, skin ID and region overrides. Pass those values to separate `RigPose` constructors for independent evaluation. Use `ProjectFormat::load_rig_dependency` to acquire a pinned external snapshot and `refresh_rig_dependency` to validate and commit a new pin. The dependent editor never needs to write the source file. `ProjectFormat::save_as` writes a validated relocated copy and returns the loaded-equivalent session while leaving the source unchanged.

## Animation assets and sampling

AnimationDefinition is a typed root. Use CreateObject and UpdateRig to author clips, tracks, curves and events, EditAnimationKeys for atomic key batches, and DuplicateAnimation to copy a clip. Project::animation_key_watermark exposes the current clip-local identity allocation bound. Clip binding uses persistent rig and node IDs. Current v4 projects serialize all animation authoring data and preserve the v1–v3 formats.

Compile with compile_animation, inspect the returned clip and key times, and give its shared definition to independent AnimationPlayback clocks. Sample an ordered span of AnimationLayer values through AnimationMixer against a compatible RigPose. RigPose exposes world transforms, diagnostics and render regions for arbitrary times. The CLI command sample-animation prints bone world transforms for a clip, tick and optional embedded linked character.

## CPU deformation

The headless deformation header exposes `compile_mesh`, `CompiledMesh::skin`, `compile_warp` and `CompiledWarp::evaluate`. These functions compile caller-owned geometry and evaluate into caller-provided buffers. See [CPU deformation](../architecture/DEFORMATION.md) for identity, space, buffer and error contracts.

## Persistent deformation authoring

Create and edit version 5 rig records through `CreateObject` and `UpdateRig`. `EditMeshVertices` applies a stable-ID batch guarded by topology revision for position, UV and weight edits. `SplitMeshEdge`, `SplitMeshFace` and `FlipMeshEdge` guard topology and preserve compatible element identities. `SplitMeshEdge` takes a `fraction` between the endpoints, 0.5 by default. `SplitMeshFace` puts a vertex inside a face. Both interpolate UV and weights. When the corners hold setup FFD offsets, the new vertex gets an FFD binding with its share. Animation keys of the corners are not copied to it. Use the normal document revision guard for edits prepared from a preview. `mesh_from_region` returns a command group for textured conversion. `paint_mesh_weights` returns a staged edit and accepts locked bone IDs. `triangulate_mesh_boundary` is a pure geometry helper for ordered simple boundaries and supported interior points.

The headless editor can create typed deformation records and execute `mesh_edit_vertices`, `mesh_split_edge`, `mesh_split_face` and `mesh_flip_edge`. With `"refresh": true`, the edit, split and `mesh_remove_elements` commands also rebuild the triangles inside the outline: a removed vertex leaves no hole, and its FFD binding, keys and own weights go with it. `mesh_reshape` (`ReshapeMesh`) gives a mesh other points and faces in one edit. Each entry of `points` names a `vertex` to keep or a new `position`, and `triangles` holds places in that list. New points take UV, weights and setup FFD offsets from the mesh as it was there. Points that are not kept go away with their FFD bindings, keys and linked weights. New points on an own edge divide it. `mesh_edit_edges` (`EditMeshEdges`) adds and removes own edges, which every rebuild of the triangles keeps. `mesh_flip_edge` turns an own edge, and `TriangulateMesh` keeps those that fit. They are saved with the project as `edges` of a mesh and are not part of the runtime package. `mesh_fill_points` proposes even places inside a mesh, and `mesh_shares` and `mesh_uv_map` read the mesh at a place. `sample-animation` includes active final mesh positions and topology revisions when available. These are independent runtime outputs and never change the saved document. [Mesh and rig command schema](schemas/project-edit.schema.json)

The topology commands `AddMeshVertex`, `AddMeshFace`, `RemoveMeshElements` and `TriangulateMesh` use guarded document transactions. New element identities come from the project allocator. `UpdateRig` can edit setup properties but rejects direct rewrites of topology. Removing a mesh vertex with a live FFD binding is rejected until the dependent binding and tracks are explicitly resolved. [Updated command schema](schemas/project-edit.schema.json)

`RigPose::inspect_mesh_stages` returns a snapshot of an active attachment's intermediate mesh-local positions and final posed positions. Inspection evaluates a copy of the pose to preserve playback caches and live editor state.

### Weight preview sampling

`RigPose::sample_mesh_weight_preview` samples one vertex against staged influences and the evaluated pose. The attachment must come from the same compiled rig. The vertex uses the attachment’s compiled dense index. Invalid input returns an empty optional. The preview leaves project and pose state untouched. To persist paint, submit a topology-guarded `EditMeshVertices` transaction.

### Character mesh weights

Update `CharacterDefinition::mesh_weights` with `UpdateRig` and an expected document revision. A mesh entry contains its topology revision and a sparse map of replacement rows by stable vertex ID. Each row contains stable bind bone IDs and nonnegative weights with a finite positive total, or an empty list for rigid skinning. Remove rows to restore inherited weights and omit empty mesh entries. External references are checked against their pinned source on resolution.

### Transient deformation and warp diagnostics

`RigPose::preview_ffd_points` and `preview_warp_points` accept editor-owned offsets keyed by stable binding IDs. A Setup warp can also preview an unbound cell using its warp ID and row-major cell index. Clear preview inputs to restore evaluated project or animation values. Persist edits through the project journal or animation staging API. `recomputed_warp_stages` returns attachment and warp ID pairs in child-first execution order for the last evaluation.

### Rig evaluation diagnostics

`preview_mesh_rest` supplies transient stable-vertex replacements for a single mesh at a time. The pose reuses compiled topology and skinning data. It samples nonlinear stages at the replacement rest positions. Project validation remains the caller’s responsibility before a persistent edit. The recomputation accessors report stable bone and constraint IDs, driven target/channel pairs, attachment/warp pairs and executed stack stages. `reevaluate_full` invalidates all evaluation caches for numerical reference comparisons.

For constrained rigs, `recomputed_bones` returns stable IDs of executed FK versions in evaluation order. The same bone ID may appear for distinct ordered versions. `skipped_fk_versions` counts versions that did not execute. `reused_constraints`, `reused_stack_stages` and `reused_warp_stages` distinguish cached results from solver work. The full reference uses a sequential FK and constraint pass.

`OrderObjects` moves a nonempty ordered list of persistent object IDs into one destination parent. Use `before` to name an unmoved destination sibling or use a zero ID to append. The command accepts multiple roots and rejects duplicate IDs, selected ancestor–descendant pairs, foreign anchors and cycles. Cross-parent moves use the existing local- or world-preserving reparent semantics. The CLI exposes the same operation as `order_objects` in [the edit request schema](schemas/project-edit.schema.json). `Project::ordered_children` returns presentation order. Canonical ID traversal remains available through `children` and `traversal`.

The `duplicate_hierarchy` edit command accepts `ids` for disjoint hierarchy roots and an optional `name` when copying a single root. In one transaction it returns the new root identities first, then the remaining copied objects. References inside the copied selection use new IDs. References outside the selection continue to identify their source objects.

`Project::asset_ids()` lists registered assets in stable ID order, including assets that have no current users. Inspect an ID with `Project::asset()` and change an assignment with the existing `AssignAsset` command.

### Transient Inspector inputs

`AnimationMixer::sample` accepts `AnimationPreviewValue` entries keyed by a persistent target and existing channel. Numeric channels use the scalar member. The attachment channel uses the optional string, including the empty string when authored as a key. Preview entries layer over the sampled pose and do not write the clip. Commit keys through the animation command path.

`RigPose::preview_drives` replaces transient response scale and offset by drive ID. `RigPose::preview_lengths` replaces pose-local bone lengths by bone ID and invalidates the constraint pose cache. `bone_length` returns the effective length for a compiled bone index. `RigPose::preview_stack` supplies Setup strength by mesh and operation ID for stages without a track binding. Pass an empty input to restore normal evaluation. These inputs are per pose and leave the compiled rig immutable.
