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

DynaMo ships three skill drafts in `mcp/skills`: `animation-analysis`, `animation-principles`, which depends on it, and `walk-cycle`, which depends on both. Load each with `--skill`. They contain guidance only and no script. Their effect on the quality of an animation has not been measured.

### Animation tools

| Tool | Purpose |
|---|---|
| `read_rig` | Bones, slots, images, constraints and controls of a rig, the channels that can be keyed, and its clips. Without an argument it returns the only rig or a list of rigs |
| `read_clip` | Length, frame rate, loop, events and keys by frame |
| `read_poses` | Start, end and heading of bones on up to 120 frames, evaluated with constraints on the master rig with its setup skin. `constraints_without_effect` names the constraints that could not be solved on a frame, such as an IK whose bones have an uneven scale or shear |
| `submit_analysis` | Records the action, view, character, style, rig findings, missing parts, deformation and plan of a clip |
| `view_frames` | One picture with up to 12 frames of a clip or plan, or the setup of a rig |
| `preview_warp` | Stages a warp on one image with controls that drive it. A plain image becomes a mesh |
| `preview_animation` | Stages keys for a clip, or a new clip with keys, on a private copy |
| `apply_plan` | Applies the current plan. Available with `--allow-apply` only |

The tools use whole frames, degrees for rotation and shear, and channel names such as `move_x`, `rotation`, `image` and `target_x`. `preview_animation` takes `clip` or `new_clip`, up to 256 ordered `steps` and `join_loop`. A step has `keys` with `part`, `channel`, `frame`, `value` and an optional `curve` (`smooth`, `linear` or `stepped`), or `remove`, or `copy` with `from`, `until`, `to`, `sides` (`same`, `opposite` or `mirrored`) and `parts`. A step writes or copies up to 2000 keys and a message has up to 1 MiB. Bone translation follows the axes of the parent, and `read_rig` gives their direction as `move_x_direction`. Smooth curves come from the same calculation as in the editor.

`simplify` on `preview_animation` thins out the finished proposal. DynaMo removes the least important keys first and fits the curves between the others to the original values. It then plays both versions on the default look of the rig and compares every bone end and mesh point on every frame. No point may be further away than `movement`, which is half a percent of the size of the rig by default. Keys on the frames in `keep`, the first and last key of a channel and the ends of the loop stay. Keys that were in the clip before stay unchanged unless `existing` is true. The answer has the counts before and after and the largest change. The core function is `reduce_clip_keys`, which **Reduce Keys** in the editor uses as well.

`preview_warp` takes an `image` and 1 to 8 `controls`, each with a `name` and `points`. A point has a place such as `top left` and a move in `x` and `y`, both as seen in the setup pose. The host converts them to the axes of the image. It uses the first enabled warp of three by three points of the mesh, or adds a smooth one, and creates the missing points, the controls and their drives. A plain image gets an even mesh of six by six cells on its bone, and skins and characters that show it use the mesh from then on. Pass the plan as `setup_plan` to `preview_animation` to key the controls before Apply. Both then form one group of commands. The setup stays available for further attempts until Apply or the next warp. `read_poses` returns the bounds of mesh images named in `parts`.

`view_frames` answers with a PNG picture of at most 1500 by 1100 pixels and a text that names the frames, the columns and the visible area. All frames share one camera that fits the character, or the bones and images in `focus`. `character` selects a character of the rig with its skin and overrides, and `bones` draws the bones. The pictures are drawn on the CPU without a window, with the blending, tints, meshes, draw order and masks of the viewport. They are previews: edges and texture filtering differ slightly from the GPU. Images that cannot be read are listed in `missing_images` and drawn as plain shapes. The pictures go to the connected agent and with it to the service it runs on.

An agent has to analyze a clip before it proposes keys for it. In each session it reads the rig with `read_rig` and answers every point of `submit_analysis` for that clip, or `preview_animation` is refused. A guessed view needs a question to the animator. The host returns the answers so that they can be shown. It cannot check that they are true or that the animator was asked.

Pass the returned `plan` number to `view_frames`, `read_clip` and `read_poses` to inspect the result before Apply. One plan is open at a time, and a refused proposal also withdraws the plan before it. Apply commits one `EditAnimationKeys` or `CreateObject` command, and a new clip gets its lasting identity then, in `created`.

The session reads the project file when it starts. It does not see unsaved work in the editor or later changes of the file, and Apply refuses a file with another revision. Apart from warps, setup poses, meshes, weights, constraints and new parts cannot be edited.

### Open project of a running editor

Start the editor with `--mcp`, or `foundation_headless mcp --live`, to work on the project that is open in DynaMo. The process has no window. It connects when a tool is called, so it can start before the editor. The animator turns on **Allow agents to connect** in the [Agent panel](../design/AGENT_PANEL.md) and allows each program.

| Tool | Purpose |
|---|---|
| `propose_plan` | Sends the current plan with a `title` to the panel as a card. Replaces `apply_plan`, which this mode does not have |
| `read_proposals` | State of the proposals of this connection: `waiting`, `outdated`, `applied` or `discarded` |
| `read_skill` | Text of a skill, or the list. With an allowed connection these are the skills that are on in the panel. Also available for a project file |

The other tools are the same. Every call first compares the revision with the editor and fetches the project when it changed. That withdraws the current plan and a staged warp. The analysis of a clip stays valid, unless another project was opened. `view_frames` needs the Images permission and a saved project.

The connection is a Unix domain socket in a folder that belongs to the user with mode `0700`. Both sides also check the user of the other process. Requests are JSON lines: `hello`, `project`, `skills`, `analysis`, `propose` and `proposals`. `submit_analysis` also shows the analysis in the panel. Before Allow a line can have 4 KiB, afterwards 16 MiB. Proposals carry a closed list of commands (`create`, `rename`, `rig_update` and `keys`), at most 512, and the editor validates them on a copy before it shows a card. Other programs of the same user can ask too, so the name in the panel is information and not authentication. Windows is not implemented.

Use `--allow-apply` only when the connected client may write the selected project. Run this mode with a single project writer. The plan ID authorizes the client to apply the exact staged plan, subject to the stored document revision. It does not represent human approval. With Python enabled, `--allow-skill-script NAME` grants trusted code execution to the named startup-selected manifest. The script inherits host OS permissions even during preview. Transaction validation covers project commands.
