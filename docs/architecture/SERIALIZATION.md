# Serialization

Version 1 is human-readable UTF-8 JSON. The root carries `format: "foundation-project"`, integer version and revision, document ID, metadata, settings, objects, assets and the historical allocation scopes. Objects and assets are sorted by persistent ID. Allocation scopes are written in the order in which they were issued. Files from earlier versions list them in numeric order, which readers accept as the issue order. Keys have stable lexical ordering. References use hexadecimal IDs or JSON null. Affine arrays retain the full 2 × 2 linear part and translation.

The format adapter uses the pinned MIT-licensed nlohmann JSON port. It rejects malformed or duplicate members, unsupported versions, invalid IDs, bad references, disallowed paths and hierarchy cycles. Reads and writes are limited to 256 MiB and input nesting to depth 64. Load builds a new document and validates before publishing it to the caller. A valid file starts with empty history and a clean checkpoint.

Save writes and closes a staged file on the destination volume, then replaces the old file with a filesystem rename. A write or rename failure leaves the existing project untouched. The API assumes one writer per file and does not guarantee power-loss durability or coordinate competing processes. Project names and extensions are chosen by callers. Runtime export will use a separate format.

For future versions, dispatch by the version field, parse with the matching schema, migrate to the current validated in-memory model and write the current version on explicit save. Unknown versions fail before editing.

## Version 2 rig records

Project files with typed rig records use version 2. Those records add a `rig` object with a `kind` discriminator and type-specific fields. Setup transforms, stable references and relative assets remain in the project representation. Version 1 files continue loading without migration, and saving a document without typed rig records still writes version 1. Runtime indices, pose overrides, history and editor selection stay out of the file. Aliases are request-only. The loader validates typed references and the complete hierarchy before returning a document.

## Version 3 linked characters and asset paths

A character record stores its skeleton root ID, selected skin, optional external pin, and sparse bone, region and constraint overrides. An external reference uses the record's asset ID for file location and checks the source document ID and revision before resolving its skeleton ID. Scope-qualified reference IDs survive all loads. Version 3 writes a per-rig stamp on skeleton roots. Save As may add a `linked` flag to relative paths that travel to a parent directory.

Version 1 and 2 files load with the same document, object and asset IDs. A legacy rig can be referenced directly without rewriting its bones, slots or skins. The writer emits v1 without rig records, v2 for legacy rig-only projects, and v3 when characters or linked paths require it. Only v3 persists per-rig stamps. All versions exclude runtime pose buffers and undo history.

## Version 4 animation data

An animation root adds a payload with its embedded rig ID, duration in ticks, authoring fps, optional loop pair, tracks, event markers and clip-local identity watermark. Track keys have stable integer IDs, ordered ticks, a typed value, outgoing interpolation and four normalized control coordinates. Event payloads support null, boolean, number or text. Older versions load through their existing adapters. A project without clips retains its v1, v2 or v3 encoding as appropriate. Playback, transient poses and timelines are excluded.

## Version 5 deformation records

Documents with mesh geometry, mesh attachments, FFD vertex bindings, warp lattices and points, rig controls, driven curves, stack strength bindings, or character control overrides use version 5. The writer keeps older projects at the minimum format they need. The reader accepts earlier versions and rejects deformation records in older envelopes. Existing v4 channel numbers keep their meaning.

A mesh is a skeleton child. It stores stable vertex and triangle IDs, topology revision, mesh-to-bind transform, bind palette, UVs, weights, metadata, and optional operation order. A mesh attachment is a textured slot child referencing a mesh from the same skeleton. Legacy skin entry names remain valid and may resolve to regions or meshes. The established relative asset mechanism supports Save As. Character control overrides are sparse maps keyed by control ID.

A sparse FFD record binds its object ID to a vertex of its parent mesh. Warp-point objects bind to cells of a warp lattice. Driven relations refer to control and target IDs plus a typed property and ordered response keys. Animation keys are stored in the existing clip and command structures. Compiled influence arrays, pose buffers, interactive previews, GPU resources and history remain transient.

## Version 6 presentation order

An explicitly ordered sibling may have an unsigned `sibling_order` rank in its object record. Objects in the file remain sorted by persistent ID. Within a parent, ranked siblings precede unranked siblings. Equal ranks and unranked siblings follow the issue order of their allocation scopes, then the sequence in their IDs, so objects from later sessions come later. Documents from versions 1–5 load with all siblings initially unranked and retain their order. The writer emits version 6 when a record has an explicit rank.

### Attachment UV transforms

Mesh attachment records may carry a normalized affine `uv_transform`. Omission means identity and the writer omits the identity field. Character appearance entries can carry an optional replacement affine for a mesh attachment, independently of its image and placement overrides. Older project files load with their original UV mapping. Applications predating this optional field may reject files that contain it. Make Unique materializes the effective affine on the resulting attachment. The affine is independent of mesh topology revision because it maps mesh UV coordinates and contains no stable vertex references.

### Slot secondary tint

A slot may carry optional linear RGB `secondary_tint` with three finite components in [0,1]. Omission means black. The writer omits black and retains the existing format version selection. Existing projects load with neutral secondary tint. Older readers may reject files containing the optional property.

A slot child can store a `bounding_box_attachment` with 3–256 ordered finite local vertices. Skin mappings and stepped slot attachment keys select the active polygon. The format version ceiling is unchanged. Readers predating this typed record may reject projects containing it.

A `reference_image` root may carry an optional `loose` flag for artwork that is not attached to a bone yet. Omission means false and the writer omits false. The format version ceiling is unchanged. Older readers may reject files containing the flag.

A `clipping_attachment` slot child stores an ordered local polygon, a same-rig end slot ID, and an inverse flag. Skin mappings and stepped slot attachment keys activate it. The format version ceiling is unchanged. Older readers may reject the new typed record.

Region and mesh attachments may store optional ordered image sequence frames, zero-based index, rate and mode. Static attachments omit these fields. The format ceiling remains unchanged; older readers may reject sequence-bearing attachments.

Mesh attachments may persist an optional direct source attachment and independent animated FFD and sequence inheritance flags. The format ceiling is unchanged. Older readers may reject files carrying these fields.

Skin records may carry optional bone and constraint membership ID lists. Empty lists are omitted and the project format ceiling is unchanged. Older readers may reject files carrying membership.

Path attachments may store ordered stable knot IDs, independent anchor and handle control weights, and an open or closed flag. The format ceiling is unchanged. Older readers may reject the new record type.

Path constraints persist an ordered bone list, path attachment reference, distance/percentage position and spacing, tangent flag and independent mixes. The format ceiling is unchanged; older readers may reject the new constraint kind.
