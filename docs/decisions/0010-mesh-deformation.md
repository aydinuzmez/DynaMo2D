# ADR 0010 — Mesh deformation

Status: Accepted for version 5 persistence, CPU evaluation and desktop mesh rendering. Batched production viewport compute is implemented. CPU reference and device-scoped staging remain separate.

A mesh definition owns immutable rest positions, UVs, indexed topology and resolved influences. Authoring references use stable mesh, vertex, face and bone identities. A character can bind compatible shared geometry or supply its own geometry and bind transforms. Runtime output belongs to the instance. Attachments will keep slot selection and image ownership under the existing rig and asset resolver.

The CPU reference takes rest positions in mesh-local coordinates. For each influence it computes the bone-local bind position with the inverse bind bone transform composed with the mesh-to-bind transform. The current evaluated bone transform maps that point to the output space. Normalize positive authoring weights at compilation without removing influences. Reflection, shear and non-uniform scale use the complete affine map. Vertex offsets are mesh-local and enter before skinning.

Resolve definitions and instance overrides, then sample the existing animation system. Resolve controls and driven contributions before FK and constraints. Evaluate mesh-local offsets and pre-skin operations before skinning. Apply compatible post-skin operations before emitting vertices. For nested warps, compose the child map into the parent map once. Coordinate spaces constrain valid stack reorderings.

The proposed dependency graph uses stable references during authoring and dense immutable indices at runtime. Compile a deterministic topological order with stable-ID tie breaking. Reject cycles on the transaction path and propagate dirty state in the same order. Render and picking should consume matching final geometry. GPU acceleration can consume the same compiled weights and use CPU picking without synchronous GPU readback.

The existing region-only compiled pose and renderer output, closed animation channel metadata, and strict versioned codecs are integration points. Keep old region projects on their existing path. Extend the project journal and schema before exposing persistent editing, and add the first real deformation animation binding before generalizing the channel vocabulary.

## Production decision

The render encoder submits compute and indexed drawing in the same command buffer. The compute pass writes the position fields of the ordinary draw vertices. This preserves painter order and existing material batching. CPU positions serve picking and fallback. Profiling maps timestamps asynchronously and does not read vertex data. The independent equivalence test reads the same position buffer used by drawing and checks that unrelated vertices, UVs, and tint remain intact.

## Nonlinear editing and selective evaluation

Temporary rest positions enter the same CPU pose pipeline as authored rest positions. The viewport iterates a local inverse from the previous valid edit state, sampling the actual stack. It preserves the last stable result if evaluation becomes singular, crosses a local orientation change, fails to converge, or violates rest topology. Preview draws use the resulting CPU coordinates on edited attachments. Persistent edits keep stable identities and go through one project transaction.

The compiled rig records reverse subscribers for control-driven properties and bone-transform versions. Each ordered constraint captures the local, parent, child and target versions it reads before publishing new local versions. On-demand FK versions provide intermediate inputs and final outputs. The compiled plan stores reverse edges in flat arrays. A pose keeps version values and a reserved priority queue, scheduling consumers only when a published value changes. Grouped channel outputs, FFD, affine, nested warp and skinning remain per-instance caches. The independently scheduled sequential reference remains available for equivalence tests.
