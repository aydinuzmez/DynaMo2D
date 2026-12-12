# Python and MCP integration

Python bindings will wrap typed Core API queries and command submission through pybind11. MCP will expose allowlisted project resources and schema-validated tools through a separate adapter. Both will use the same command submission path as the editor. Foundation provides dependency switches and this contract pending implementation.

Query clients will receive immutable, revision-tagged scene snapshots with stable object IDs. The command layer will check schema version, identifier validity, parameters, permissions, and the expected revision. A group of edits will validate and commit atomically as a single undo entry. Undo and redo will use recorded command or state deltas and verify the relevant revision.

AI changes will produce a proposed transaction with a human-readable diff. Desktop users will be able to review it before applying. A headless host will support a dry run and an explicit apply policy for automation. Destructive operations will require separate scoped authorization. MCP tool handlers will expose domain commands only. Filesystem access will be scoped to configured project roots.

Transport and script workers will enqueue work on the session owner. The owner will return copied query results or commit results. Python integration must define GIL ownership at the binding boundary and avoid holding it while waiting for queued work.

## Implemented Phase 02 contract

The public project API now provides inspection, stable lookups, hierarchy and world-transform queries, guarded command groups, undo and redo, revision reads and committed change subscriptions. Headless JSON requests require document ID and expected revision. Future Python and MCP mutations should require both and resolve the target from the current host session. Discard stale plans and re-inspect before retrying. Hosts decide permissions and allowlisted assets and paths. A pending UI review can retain commands outside the document until approved.

The [public API](../api/CORE_API.md) and [machine-readable command schema](../api/schemas/project-edit.schema.json) describe the implemented contract. Review UI, transport authorization, Python bindings and MCP serving are still planned. Hosts must avoid exposing arbitrary paths, raw native handles or shell execution.

## Rig automation

The [project edit schema](../api/schemas/project-edit.schema.json) describes typed rig payloads and explicit `rig_update` and `duplicate_bone` commands. A rig reference may use `{"created": 0}` to address an earlier typed create by zero-based command index within the same request. The project resolves aliases before committing stable IDs. Use document identity and expected revision for optimistic concurrency. Future Python and MCP adapters can expose compiled rig inspection and pose diagnostics without requiring a displayed viewport. Interactive pose edits remain local until an explicit setup commit.
