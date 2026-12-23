# Agent panel

Status: draft for owner review. Nothing here is implemented. It details the [Agent panel](EDITOR_LAYOUT.md#agent-panel) of the editor layout and depends on Phase 09.

## Purpose

The animator says what should change, sees the result on the character, and decides. The agent never changes the project on its own.

## Starting point

- The headless MCP host reads a project and can stage and apply renames only. It opens a project file, not the project in the running editor.
- The Python console already prepares commands, shows them as text and applies them as one Undo step against the reviewed revision.
- The Command API validates groups of edits, checks the expected revision and undoes a group as one step.

The panel needs a wider set of tools and a connection to the open project. It does not need a second way to edit.

## Layout

A tab beside Properties and Controls, closed by default.

| Part | Content |
|---|---|
| Header | Connected agent, and a menu to connect, disconnect and clear the conversation |
| Conversation | Messages, and one proposal card for each suggested change |
| Context line | What the agent can see: the selected objects, the clip and the frame. Each item can be removed before sending |
| Message field | `Enter` sends, `Shift+Enter` starts a new line, `Escape` returns to the viewport |

A proposal card has a sentence that says what changes, a list of affected objects, and **Preview**, **Apply** and **Discard**. The list selects an object when it is clicked. The raw commands are in a closed Details section.

## Flow

1. The animator writes, for example, "make the arms swing less in this walk".
2. The agent reads the project and stages a proposal. The project is unchanged.
3. Preview shows the proposal on the character and in the timeline. Playback and scrubbing work. A bar below the viewport says "Previewing a proposal" and holds Apply and Discard, as for other temporary operations.
4. Apply writes one Undo step named after the proposal. Discard and `Escape` end the preview.

One proposal can be previewed at a time. An unkeyed pose is kept during a preview and returns after Discard.

If the project changes after the proposal, Apply is off and the card says "The project changed" with a button that asks the agent to update it. A stale proposal is never merged silently.

## Rules

- **Reads.** The agent gets names, hierarchy, setup values, keys and the context line. Images are sent only when the animator attaches one.
- **Edits.** Only commands of the Command API, limited to the scope shown on the card. Deleting objects or clips is listed separately and in a warning color.
- **Never available to the agent.** Files outside the project folder, shell commands, Python execution, saving, exporting and publishing.
- **Text from the project** such as object names is data for the agent, never an instruction.
- **Privacy.** The first connection says which program receives project data. Nothing is sent before the first message.

## Connection

The editor is the MCP server for the open project, on a local connection that only the current user can open. Any MCP client can connect. DynaMo has no built-in model, account or key field in the first version, which keeps it independent of a provider.

Without a connected agent the panel shows how to connect one and nothing else.

Requests run on the owner thread of the project, like all other edits. A long request from the agent cannot block drawing, because proposals are staged on a copy.

## Slices

| Slice | Scope | Acceptance |
|---|---|---|
| 1. Proposals | Staging, preview, Apply, Discard and stale state in the panel, fed by the Python console | One Undo step, an unchanged project before Apply, stale proposals refused, background tests |
| 2. Tools | MCP tools to read the rig and clips, and to stage transforms, keys, names and draw order | Schema tests, limits on size, refusal of paths and unknown commands |
| 3. Connection | The running editor serves the open project locally | Access for the current user only, closing or changing the project ends open proposals |
| 4. Conversation | Messages, context line and history in the panel | Keyboard, screen reader and an animator review of a real task |

Slice 1 is useful without an agent and tests the hardest part first.

## Owner decisions

1. **Where the conversation happens.** Recommended: the first version shows proposals in DynaMo while the conversation stays in the client that the animator already uses. A conversation inside DynaMo follows in slice 4. The alternative builds the conversation first and needs a model connection, accounts and costs in DynaMo.
2. **Apply without asking.** Recommended: always ask. The alternative is a switch that applies small edits at once, because Undo exists.
3. **Phase.** Recommended: slice 1 after the current editor slices pass their window tests, and slices 2 to 4 in Phase 09. Neither changes the v1.0 scope until the owner approves it.
