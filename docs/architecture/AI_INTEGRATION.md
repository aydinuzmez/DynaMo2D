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

## Local stdio host

Build with `FOUNDATION_MCP=ON` and run `foundation_headless mcp PROJECT`. Use `--skill MANIFEST` for an explicitly selected JSON skill or `--project-skills` to discover manifests under the project's `.dynamo-skills` directory. Manifests declare a unique `name`, a `version`, a `prompt` as one text or a list of lines, an optional `description` for lists, optional exact-version `dependencies` and an optional trusted Python `script`. Discovery exposes prompts without executing scripts.

DynaMo ships two skill drafts in `mcp/skills`: `animation-principles` and `walk-cycle`, which depends on the first. Load each with `--skill`. They contain guidance only and no script. The host can still stage renames only, so an agent cannot carry them out yet, and their effect on the quality of an animation has not been measured.

Use `--allow-apply` only when the connected client may write the selected project. Run this mode with a single project writer. The plan ID authorizes the client to apply the exact staged rename batch, subject to the stored document revision. It does not represent human approval. With Python enabled, `--allow-skill-script NAME` grants trusted code execution to the named startup-selected manifest. The script inherits host OS permissions even during preview. Transaction validation covers project commands.
