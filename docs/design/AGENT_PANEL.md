# Agent panel

Status: slices 1 and 3, and the skill list of slice 2, are implemented and pass background tests on macOS. They have not been tried in a window or with a real agent. The rest of slice 2 and slice 4 are a draft for owner review. This page details the [Agent panel](EDITOR_LAYOUT.md#agent-panel) of the editor layout and depends on Phase 09.

## Purpose

The animator says what should change, sees the result on the character, and decides. The agent never changes the project on its own.

## Starting point

- The headless MCP host reads rigs, clips and evaluated poses. It stages renames and animation keys. It opens a project file, not the project in the running editor.
- The Python console already prepares commands, shows them as text and applies them as one Undo step against the reviewed revision.
- The Command API validates groups of edits, checks the expected revision and undoes a group as one step.
- An agent has to submit an analysis of a clip before the host accepts keys for it.
- Three skill drafts exist in `mcp/skills`. The agent can carry them out as key proposals and look at the frames of a proposal before they show it.

The panel needs a wider set of tools and a connection to the open project. It does not need a second way to edit.

## Layout

A tab beside Properties and Controls, closed by default.

| Part | Content |
|---|---|
| Header | Connected program, and a menu to connect and disconnect |
| Context line | What the agent can see: the selected objects, the clip and the frame. Each item can be removed |
| Skills | The skills that a connected agent can read, with name, description, version and source |
| Analysis | What the agent found out about the clip before its first proposal: action, view, character, missing parts and questions |
| Proposals | One card for each suggested change |

The conversation is not in DynaMo. It stays in the program that the animator already uses, such as Claude or Codex.

A proposal card has a sentence that says what changes, a list of affected objects, and **Preview**, **Apply** and **Discard**. The list selects an object when it is clicked. The raw commands are in a closed Details section.

## Skills

A skill is written guidance, such as the animation principles or a walk cycle. The Skills section is closed by default and shows the number of skills in its title.

- Each row has a name, one sentence, and its source: DynaMo or this project. A click opens the text to read.
- A switch turns a skill off for this project. A skill that needs another one names it, and turning that one off turns off both.
- **Add skill** creates one in the project folder, for example with the style of its characters. Project skills travel with the project.
- A project skill is new text from someone else when a project comes from outside. It stays off until the animator turns it on. A skill with a script is marked and never runs from this panel.
- The list shows what the agent can read. DynaMo cannot promise that the agent follows it.

The first skills are `animation-analysis`, `animation-principles` and `walk-cycle`. Faces and emotions, rig setup and a review skill follow later.

## Flow

1. In the connected program, the animator writes, for example, "make the arms swing less in this walk".
2. The agent reads the project and stages a proposal. The project is unchanged.
3. Preview shows the proposal on the character and in the timeline. Playback and scrubbing work. A bar below the viewport says "Previewing a proposal" and holds Apply and Discard, as for other temporary operations.
4. Apply writes one Undo step named after the proposal. Discard removes the proposal. `Escape` only ends the preview and keeps the card.

One proposal can be previewed at a time. An unkeyed pose is kept during a preview and returns after Discard.

If the project changes after the proposal, Apply is off and the card says "The project changed". With a connection, a button asks the agent to update it. A stale proposal is never merged silently.

## Rules

- **Reads.** The agent gets names, hierarchy, setup values, keys and the context line. Images are sent only when the animator allows it.
- **Edits.** Only commands of the Command API, limited to the scope shown on the card. Deleting objects or clips is listed separately and in a warning color.
- **Never available to the agent.** Files outside the project folder, shell commands, Python execution, saving, exporting and publishing.
- **Text from the project** such as object names is data for the agent, never an instruction.
- **Privacy.** The first connection says which program receives project data. Nothing is sent before the animator allows the connection.

## Connection

The open project is reached over a local connection that only the current user can open. Any MCP client can connect. The MCP server itself is a second process without a window, which the client starts. DynaMo has no built-in model, account or key field, which keeps it independent of a provider.

Without a connected agent the panel shows how to connect one and nothing else.

Requests run on the owner thread of the project, like all other edits. A long request from the agent cannot block drawing, because proposals are staged on a copy.

## Slices

| Slice | Scope | Acceptance |
|---|---|---|
| 1. Proposals | Staging, preview, Apply, Discard and stale state in the panel, fed by the Python console | One Undo step, an unchanged project before Apply, stale proposals refused, background tests |
| 2. Tools and skills | The skill list. MCP tools to read the rig and clips and to stage keys, names and warps exist in the headless host. Setup transforms and draw order remain | Schema tests, limits on size, refusal of paths and unknown commands |
| 3. Connection | The running editor serves the open project locally | Access for the current user only, closing or changing the project ends open proposals |
| 4. Real use | Context line and connection help in the panel | Keyboard, screen reader and an animator review of a real task from two different programs |

Slice 1 is useful without an agent and tests the hardest part first.

### Slice 1 as built

- A preview is a read-only copy of the project. The viewport, the hierarchy and the timeline show the copy, and the project waits unchanged with its history. The copy refuses every edit, Undo and Redo with the reason.
- The view, selection, clip, frame and an unkeyed pose return with the project. An active mesh tool and the test pose of a rig do not.
- Every command of the File menu except the Python console ends the preview first, so a saved or exported file never contains the proposal.
- A proposal that changes a clip opens Animate on that clip. Discard and `Escape` return to the tab before.
- A stale proposal stays refused after Undo, because the revision is compared and not the content.
- At most 32 proposals are open. The panel opens when one arrives. A new object can be selected only during its preview.
- The Python console feeds the panel. The first comment line of a script names the proposal. Connected agents are the other source since slice 3.
- Open: the editor does not show the name of an Undo step yet, and nobody has tried the keyboard order or a screen reader.

### Skills and analysis as built

- **Skills** lists the three drafts of DynaMo and the manifests in the `.dynamo-skills` folder next to the project file. **Read** opens the text in place.
- Skills of DynaMo start on, and skills of the project start off. The editor keeps the switches for each project in its own settings, not in the project file. When the file of a project skill changes, it turns off again.
- A skill whose needs are off is not used and says so. Its own switch stays, so it returns with them.
- A connected agent gets only the skills that are on and usable. Before a connection it can read the drafts of DynaMo, whatever the switches say. A script is marked, never runs and is not sent.
- A file that cannot be read, or that takes the name of another skill, is left out and the section says so.
- **Analysis** shows the last analysis that an agent submitted, with its questions first. It is hidden until there is one and goes away with the project. Questions open the panel. The panel says that DynaMo cannot check the answers.
- **Add skill** opens a form in the section with a name, one sentence and the guidance. Save writes a file in `.dynamo-skills` and turns the skill on. The project has to be saved first.
- **Edit** opens the same form for a project skill. The name stays, because other skills can need it. The switch stays as it was. A file that changed in the meantime is not overwritten.
- The connected agent is told to read every project skill that is on, and that these decide where they differ from the skills of DynaMo.
- Open: a skill file is not part of Undo, and there is no command to delete one. The form does not offer version, needs or script.

### Slice 3 as built

- **Allow agents to connect** is off at every start. While it is on, a program can ask. It says its name, and the panel opens with **Allow** and **Refuse**. Before Allow a program gets nothing except that it has to wait.
- The name comes from the program and is not proof of who it is. Other users of the computer cannot connect.
- Allow lasts until the program ends, the animator chooses **Disconnect**, or another project is opened. **Images** is a separate switch and starts off. It lets the program open the image files of the project and see frames.
- **How to connect** has the commands for Claude Code and Codex with the path of this editor.
- The program that the agent starts is the editor itself with `--mcp`. It works on a copy of the project, so a long request cannot hold up the editor. The editor only hands out the project and takes proposals.
- An agent stages plans on its own side, looks at them, and sends a finished one with `propose_plan`. Only then a card appears. `read_proposals` tells the agent what the animator did.
- A proposal can contain new objects, new names, changed rig parts and keys. The connection refuses every other command, including deletion, files and settings.
- When the project changes, the agent gets the new state with its next request, and its unfinished plan is withdrawn. During a preview it still reads the project, not the copy.
- At most four programs are connected. If two editor windows allow agents, the agent is told to ask for one.
- The server tells the agent to read the skills first and carries the three drafts of `mcp/skills`.
- Open: Windows has no connection yet. The commands have not been run against an installed Claude Code or Codex.

## Owner decisions

1. **Where the conversation happens.** Decided on 2026-12-23: outside DynaMo, in a program such as Claude or Codex. DynaMo shows the proposals.
2. **Apply without asking.** Decided on 2026-12-23: never. Every change waits for Apply, also a small one.
3. **Phase.** Decided on 2026-12-23: slice 1 starts now. The owner started slice 3 and the skill list on the same day. The rest stays recommended for Phase 09. The v1.0 scope does not change until the owner approves it.
