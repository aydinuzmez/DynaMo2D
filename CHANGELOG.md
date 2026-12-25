# Changelog

## Unreleased

- Click a mesh point in Weights to change its weights on the canvas. Drag a percent or type it, and the other bones follow. Shift adds more points, a click on a bone adds that bone, and it also works in Test pose.
- While painting weights, a plain click on a bone beside the mesh chooses it. Over the mesh the click still paints, and the command key chooses the bone.
- A mesh that was chosen in another tab stays the one to paint when a bone is clicked in Weights. Bind bones and Fix weights turn Paint off again when they turned it on.
- Mesh points in Weights are small pies of their bones, and pointing at one lists the bones with their percentages.
- Weights shows all bones of the selected mesh in their own colors, or one bone after a click on it or with Paint. The mesh lies above the other artwork, and a plain image says that it needs a mesh.
- New look of the Move, Rotate, Scale and Shear handles, with slim lines, an open pivot, open heads for Y and the turn so far during Rotate.
- The editor starts in the Rig tab with Move, also when it was closed in Mesh or Weights.
- The pointer in the viewport stays a plain arrow. The tool icon beside it is removed.
- `Escape` in Mesh points or Warp grid in Animate returns to the transform tool and keeps the image selected.
- A selected image shows the handles of its bone in Animate and in a Test pose, and a drag or the arrow keys pose that bone.
- Further clicks at one place also reach the images of another character that lies behind.
- A drag anywhere in the viewport moves, turns or scales the selection with the active tool, also from empty space or from another image. A click chooses another image first, and other visible bones and targets can still be dragged directly. The change stands beside the pointer.
- Click again at the same place in the viewport to select the image behind, and once more for the next one. A label at the pointer shows the name and the place in the stack. A drag moves the chosen image, also behind others. Transparent parts of images and hidden bones do not take clicks any more, and a double click on an image keeps a selection (#313).
- Draw in the Mesh tab starts a mesh over with an outline that is clicked point by point around the whole picture. A click on the first point closes it. Undo, `Delete` and `Escape` work inside the drawing, points near the old outline snap to it and keep their weights and keys, and Apply is one undo step (#313).
- Fill also puts points on a long own mesh edge, and its parts stay own edges. A flipped own edge stays one, and Triangulate, Trace and Reset keep it where both ends stay. The bar for Trace and Reset names the points before and after, point offsets that go away and a bent picture that becomes straight. **Add a warp grid** in the Inspector opens the grid.
- Undo and Redo step through the changes of a tested pose. Before, Undo took back the last project edit instead. A pose of turned bones also stays when weights are painted, and Test pose starts with Paint off.
- Trace and Reset for a mesh in the Mesh tab give it a new outline or its four corners again. Weights carry over, and the bar says before Apply which keys and own edges would be removed (#313).
- Edges in the Mesh tab draws edges that stay: drag from one point to another, and the automatic triangles keep the line. Own edges are orange, are saved with the project and are removed with `Delete` (#313).
- Fill in the Mesh tab adds even points inside a mesh and shows them on the character before Apply. Weights and keys of the mesh stay. Trace now gives the outline only (#313).
- The Mesh tab shows only the buttons that fit the selection: Make mesh and Trace for an image, Points and Edges for a mesh. Warp grids and FFD offsets open from the Inspector, and the other mesh commands are under More Commands (#313).
- Points in the Mesh tab replaces Vertices and Add point. A click adds a point, a drag moves it, and a double click or `Delete` removes it. The picture stays still while a point slides over it, and thin lines show the triangles that a click will make (#313).
- Removing a mesh point no longer leaves a hole. Adding, moving or removing a point rebuilds the triangles inside the outline, live during a drag, and a point can be dragged past the others. Keys and weights of a removed point go with it, in one undo step (#313).
- Frame Selection shows a selected linked character as a whole, no longer zooms far into the path of a hidden bone, and says when nothing of the selection is in view.
- The agent tools name constraints that have no effect on a frame, such as an IK whose bones have an uneven scale, and name the part in a refusal. The walk skill now has a section about runs, from a trial with an agent.
- Points can be added to a mesh on which a linked character has its own weights. The character keeps its weights, and its new point takes a share of them (#313).
- Ghost images are cut by the clipping masks of their own pose, like the character (#313).
- While painting weights, hold `Cmd` (`Ctrl` on Windows) and click a bone on the character to choose the bone to paint (#313).
- `B` frames the selection in every tab. The frame includes the motion path, and a constraint is framed with its bones and its target (#319).
- The motion path follows a bone or a target while it is dragged and shows an unkeyed pose, before a key is set (#319).
- Commands with a visible button are no longer repeated in the View menu: Show Bones, Motion Path, Ghost Skeleton Poses and Use World Axes. Ghosting also left the Panels menu. The icons, the keys and the action search stay.
- Local and World, and Move, Rotate and Scale of a warp grid, form a joined bar like the brush kinds. The marks of the tool strip and the menus follow a key and the action search at once.
- In the Weights tab, Add, Subtract, Replace and Smooth form one bar that marks the chosen kind, also while painting is off. Choosing a kind starts painting. Only Paint is blue, and only Paint ends painting.
- Icon buttons beside View show and switch the bones in every tab, and the motion path and the ghosts in Animate. A right click on the ghosts opens their options (#319).
- `M` shows or hides the motion path and `O` the ghosts in Animate. The ghost row of the View menu has a check mark while the ghosts are on (#319).
- The View menu shows the rows of the open tab only. In Animate, Show Motion Path and the ghosts are at the top (#319).
- Ghost poses use the shown skin and the controls of a linked character. Before, they showed the plain rig (#319).
- Motion Path in the View button shows the way of the selected part through the open clip in Animate, with one dot per frame, larger dots at keys and a ring at the playhead. It is off at first (#319).
- Trace image follows the outline of the artwork instead of a grid of squares. Holes and separate parts stay open, long sides get points and even triangles fill the inside (#318).
- A drag from a selected image in Animate or a Test pose says that the image moves with its bone. The light near the origin of a selected image shows the image that a drag moves. A click on a tool handle beside the artwork keeps a multiple selection.
- A weight stroke that starts exactly on the edge or a corner of a bent mesh paints there. Rounding could make it miss.
- Rig, Mesh and Weights share the widths of their side panels, and the character stays at the same place when the tab changes. The Mesh tools reserve no empty row.
- In the Mesh tab a click takes the image before the bone over it, bones are faint, and the outline of the mesh has one color with and without a tool. A point tool stays on when another mesh is chosen and shows its points at once. Escape leaves the tool and keeps the mesh.
- Constraint targets work as handles. A ring lights up with its name, and X and Y in the tool strip show, change and key its position. Rings show in Rig, in Animate while no point tool is on, and in Weights while Test pose is on and Paint is off. A Transform constraint has a link mark instead of a ring, shown while it or its bone is selected. A frame with the words Test pose surrounds the picture while a pose is tested.
- In Animate and in a Test pose, a drag from an image poses its selected bone, and the light under the pointer shows that bone. A click still chooses the image. A click on a handle chooses the part below it.
- Ghost images are drawn behind the character, which keeps its own colors. Poses further away are fainter, and meshes in a ghost show the shape of their own frame.
- **Weights** shows the weights of the selected mesh as colors on the drawing, before, during and after a stroke. The painted bone is orange with its name, and Test pose shows the clean artwork while Paint is off.
- **Mesh points** can be dragged in Animate without any preparation. One key holds the shape of the whole mesh, the Animation panel shows one row per mesh, one Undo takes back a drag, and **Reset** keys the setup shape of the whole mesh. Points without a binding were red and refused the drag before.
- **Add point** in the Mesh tab makes a point where you click on the character. It stays on until Escape, a click on a line splits that line, and a new point takes its weights from its corners. The window with four numbers is gone.
- `mesh_split_face` puts a vertex inside a mesh face, and `mesh_split_edge` takes a `fraction` along the edge. New vertices keep the setup offsets of their corners.
- The arrows of Move can be dragged along the whole shaft and travel with the part.
- A mesh with bone weights shows its true place while it is dragged. The preview jumped and turned before, the result was right.
- **Warp grid** opens from the mesh that owns the warp, and the button stays on after a grid point moved.
- **Undo** and **Redo** say "Nothing to undo" or "Nothing to redo" for four seconds. A technical message stayed in the status bar before.
- Test pose and an open Warp grid no longer ask for a selection that they do not need.
- Animate no longer asks for a mesh in the status bar while bones are posed. The tooltips of the shape tools say what they need.
- The Inspector and the status bar name linked characters only when a character uses the rig.
- The results and errors of the animation commands appear in the status bar, such as a failed audio export, the keys that a paste replaced or an unkeyed pose that was dropped. They were written to a hidden line before.
- **Reduce Keys** in the Keys menu thins out the selected keys or the whole clip. A bar below the viewport sets how far the character may move from the original, the character and the Dopesheet show the result at once, and Apply is one undo step.
- Closing the editor no longer crashes after the hierarchy was linked to the character.
- A row under the pointer in the hierarchy shows its part on the character, and a part under the pointer lights its row.
- Animate lists only the bones, constraints and controls of the open clip's rig. Search still finds everything, and the other tabs list the whole project.
- The hierarchy no longer counts keys in Animate. The Animation panel shows them.
- The Animation list follows the selection. It scrolls to the selected part and marks its row in blue, in the list and beside its keys.
- The ruler, the summary row and the playback buttons stay at the top of the Dopesheet while its rows scroll.
- A bone shows all its slots at the top of the Inspector, and artwork shows its own, with small pictures of the images and the draw order. One click changes the image and keeps the selection, also as a key in Animate.
- **Slots, front to back** tells slots with the same name apart, like the hierarchy.
- Put Away (Shift+H) takes the selected parts and everything below them off the screen in every tab while they keep animating. Put Away Others leaves only the selection. Neither is saved, exported or undoable. The command on H is now called Hide in Setup.
- The Windows build compiles the MCP server again. Comparing a JSON value with a string view was ambiguous for MSVC.
- The hierarchy is calmer: one line above the rows, dim icons, eyes only where they are needed, and a grey note that tells "Hand" and "Hand Back" apart. The type filter, Expand All and Collapse All are inside the search field, Escape empties the search, and the selected row stays in view when a tab has less room.
- Rotating a bone under a turned parent keys only its rotation. A rounding error in the position used to add Local X and Local Y keys as well.
- **Undo** and **Redo** name what the step changed, such as **Undo Edit Slot** or **Undo Transform Bones**, and their buttons show the same text.
- The left panel is called **Hierarchy**. It was **Rig hierarchy**.
- Undo keeps only the changed parts of an animation, so long clips also reach 1000 steps.
- Undo keeps up to 1000 steps and 256 MiB, up from 100 steps and 64 MiB.
- **Slot Draw Order** lists the front slot at the top. The up arrow moves a slot forward, like **Draw Order Up**.
- A slot with one image takes one row in the hierarchy. Its arrow or a click on the image on the character shows the image row. **Expand all** leaves these slots closed.
- Bone names cover less of the character. A name takes the corner of its joint that covers the fewest bones, prefers the outer side of the rig, and keeps its place during playback while that place stays clear.
- Entries of **+ Add** that cannot run say on the right what they need, such as `Select a bone`.
- The Mesh tab draws the edges of the selected mesh before a tool is chosen, so a mesh made with Trace image, Simple hull or From image is visible at once.
- Trace image, Simple hull and From image in the Mesh tab also work while a slot is selected. They use the image that the slot shows.
- Duplicate gives every copied bone, slot and constraint its own name, such as `Lower Arm 2`. A second copy of the same bone is named `Arm Copy 2`.
- The character keeps its place on the screen when a bar opens or closes below the viewport.
- Trace image starts with far fewer points, and a coarse mesh covers every visible pixel instead of cutting the edges of the artwork. Raise Detail to follow the shape more closely.
- With World chosen, X and Y below the viewport show and set the world position. With Local they stay the position in the parent, like the Inspector.
- Paint stays available in Weights while a bone is selected, such as in Test pose. The selected bone becomes the bone to paint.
- Create bone works in a project without a skeleton. The first drag creates the skeleton and its bone in one step.
- Graph fits its value axis to the visible curves, including Bézier overshoot. Before, it always kept -1 to 1 in view.
- A plain click on one of several selected keys leaves only that key selected. A drag still moves them all.
- Clicking an object in the Animation list selects it on the character.
- Rotation fields take angles beyond half a turn. Before, typing -205 became -20.
- Duplicating a bone or slot keeps its images visible. The copied slots are added to the skins that show the originals.
- A project without a file asks where to save it when you drop PNG files or import a PSD, and then adds the images. Before, the drop was refused.
- Selected animation keys are edited in the Inspector instead of a window. The **Key** section shows the frame, value, interpolation and Bézier handles, each change is one undo step, and the character stays in view. A double click on a key goes straight to its value.
- The hierarchy has an **Images** folder with small pictures of the project images. Drag one, or a PNG from the file manager, into the viewport. The image stays loose where you drop it, at its own size, and one undo removes it. Drag it in the hierarchy onto a bone or slot, or use Attach to Bone, when it is ready, and it keeps its place. A folder image can also go straight onto a bone or slot row. A file from outside the project folder is copied into the project.
- The Animation panel no longer opens windows for a name or a number. New Animation creates the clip at once, and names, playback speed, audio start and crossfades are asked in a line of the panel.
- Ghost pose settings and the animation mix preview are now bars below the viewport, so every change shows on the uncovered character.
- Add Property is now a searchable list inside the Animation panel instead of a window. It stays open, so several properties can be added one after another.
- Several selected keys can now be moved by frames and spread by a factor in the Inspector. The two windows for this are gone.
- Animation events are now edited in the Inspector instead of a window. New Event puts one at the playhead, ready for its name, and time is given in frames instead of ticks. A dragged event snaps to whole frames like a key.
- The handles of an image now stay on it when a constraint, such as IK, moves its bone in Setup. Dragging such an image no longer makes it jump.
- Meshes, reference images and skins are now added without a window. A mesh attachment asks for the mesh first when the rig has several. A new skin is created at once and filled in the Inspector.
- Slot Draw Order is a list in the Inspector instead of a window. One or several slots are dragged, or moved with the arrows.
- Several PNG files dropped at once lie side by side instead of on one pile.
- New bones get distinct names. A bone below Arm is Arm 2, and the first bone of a rig is Root.
- Animations are renamed, duplicated and deleted in Animate, from the Animation menu or a right click on the clip list.
- Moving to another frame or clip no longer loses an unkeyed pose for good, and other edits leave it on the character. The status line says that it was dropped, and Undo returns to that clip, frame and pose.
- Key Whole Pose keys every bone and every channel of the clip at the playhead. Auto Key stays on or off after a restart.
- Export for Game Engine, in the project menu, writes a rig with its clips and an atlas of its textures into one folder that the Unity package reads. Exporting to the same folder again updates the files, also after the rig was renamed. The folder is remembered, sound is left out with a note, and large images get larger pages. The command line is no longer needed for this.
- New Skeleton, New Bone, Duplicate and Rename take the name in the hierarchy row instead of a window. Delete no longer asks, because Undo brings objects and mesh parts back.
- Drag Vertex UV and Drag Attachment UV open the texture beside the character instead of in a window, with its proportions kept.
- An empty project shows its first steps below the viewport.
- Connected AI agents can read rigs, clips and poses, and propose keys and new clips through MCP. The project changes only when a proposal is applied, which needs permission at startup.
- Connected AI agents can thin out the keys of a proposal, or of a clip on request. The key poses stay, and the largest change of the movement is measured.
- Connected AI agents can look at the frames of a clip or of their own proposal, drawn without a window.
- Connected AI agents can propose a warp for an image, with controls to animate it, together with the keys that use it.
- The new **Agent** panel, in the Panels menu, shows suggested changes as cards. Preview shows one on the character and in the timeline while the project stays as it is. Apply writes it as one undo step, and Discard removes it. A proposal made before a later edit cannot be applied. Scripts of the Python console arrive there too.
- AI agents such as Claude Code or Codex can connect to the project that is open in the editor and suggest changes in the Agent panel. The connection is off at the start, and you allow each program, and images separately. Not available on Windows yet.
- The Agent panel lists the skills that a connected agent can read, with a switch for each. Skills in the `.dynamo-skills` folder of a project stay off until you turn them on. **Add skill** and **Edit** write your own rules for a project in the panel. The panel also shows what the agent found out about a clip and its questions.
- An agent has to analyze the action, view, character and rig of a clip before it can propose keys for it.
- Three skill drafts for these agents cover this analysis, the animation principles and a walk cycle.
- Fixed a crash on macOS that could occur while the first frame was drawn.
- Paste Keys Mirrored gives a pose to the other side of the rig and reflects it left to right, for characters seen from the front.
- Paste Keys to Opposite Side swaps a copied pose between the left and right, or front and rear, parts of a rig. Copy the first contact pose of a walk cycle and paste it halfway to get the second one.
- Loops no longer stop for a moment where they repeat. Smooth Loop Start and End, in the Keys menu and the clip options, joins the curves of channels that start and end on the same value.
- Pasting keys onto frames that already have keys now replaces them instead of refusing the paste. The status line says how many were replaced, and one undo returns them.
- Meshes can now be bound to several bones in the editor. Bind bones in Weights lets you click the bones on the character. Auto weights gives each point to its nearest bone and blends around the joints, with the result shown while you change Blend. Both are one undo step. The older button in the Weights panel is now called Assign to Nearest Bone Start.
- Slots, clipping shapes, bounding boxes, paths and points are now added without a window. A slot goes on top of the draw order. Shapes and paths start at the size of the bone, join the skin and show at once in an empty slot. A slot that already shows something keeps it. One undo removes everything, and all settings are in the Inspector.
- Constraints are now added without a window. IK, Aim and Physics are created at once from the selected bone, with the IK target at the tip of the limb. A transform constraint asks you to click the bone to follow, and a path constraint asks only when the rig has several paths. The character stays in place, except on a path, and all settings are in the Inspector.
- Trace image and Simple hull now open a bar below the viewport instead of a window. The new mesh is drawn on the character while you change Alpha and Detail. Apply or Enter creates it as one undo step, and Escape drops it.
- Rotating a bone that IK or an aim constraint turns now moves the target with it, in Setup and in Animate. The second bone of an IK chain stops when the joint is straight. Animate also lets you drag the target in the viewport, and both write Target X and Y.
- Objects added after a project is reopened now go last among their siblings in the hierarchy. Before, they could appear at a random place in the list.
- Mesh and Weights now select bones without moving them. Test pose, or a transform tool you choose there, still moves them. A right click in these tabs ends the brush or mesh tool and no longer turns on Rotate.
- Rows in the Animation panel now show their value at the playhead and a key button. Click a value to type a new one, or drag the row right to raise it and left to lower it. X and Y share a group in the Dopesheet, and every second row has a lighter background.
- Animate now gives the viewport more room in small windows. The Animation panel opens lower and can be made smaller. Saved layouts keep their sizes until you choose Restore Default Layout.
- Fix weights now has two short flows, Clean up and Copy from image. The mesh shows the result while you change the settings, Apply writes it as one undo step and Escape drops it. Without selected points the whole mesh is fixed, and without a selected mesh it asks for one. Copying by point ID and welding stay in the Weights panel.
- Undo in Animate now takes back unkeyed pose changes one at a time before it reaches the setup, and Redo returns them. Moving to another frame still drops an unkeyed pose.
- Bone names no longer take clicks from handles, constraint targets and bones below them. A name still selects its bone where only artwork or empty space lies below it.
- A weight brush or mesh point tool now ends when you open a tab that does not offer it.
- Weights now has a Bone list in the tool strip that shows and changes the bone being painted. Selecting a bone that the mesh does not use shows a message.
- The Animation panel highlights the curve type of the selected keys and keeps the open view highlighted while the window is inactive. A change to one bone value in Animate now leaves only that value unkeyed, unless the bone has a Shear Y track.
- The clip preview in Weights can repeat.
- Weight and mesh points are larger and filled, and the triangles of the edited mesh are visible.
- With Rotate active, the status line now says when a constraint sets the rotation of the selected bone and names the target to move.
- In Animate, bones of other rigs fade behind the rig of the current clip. Clicking overlapping images prefers the selected rig. A bone name that would sit beside another joint is hidden until the bone is selected or under the pointer.
- Number fields no longer show trailing zeros and follow a gesture or clip as it moves.
- Don't move in Rig is now a switch. While it is on, child bones and images stay in place as you move, rotate, scale or shear a bone, in the viewport and in the number fields. One undo restores everything. Weighted meshes still follow their bones. The exact dialog remains in the bone's menu as Compensated Bone Transform.
- Keys that become Bezier now start with a smooth curve instead of a straight line. The curve eases at the ends and where motion turns, and runs through the keys between without a stop. Existing curves do not change.
- Where rigs lie on top of each other, a click in Animate now selects the rig of the current clip. In Rig it stays on the selected rig, and weight painting stays on the rig of the chosen bone.
- Weights can now play the clip while you paint. Play, Pause and Stop sit in the slim Animation bar. The setup does not change and no key is written; Stop or another tab ends the preview.
- The hierarchy has colored type icons and folders for constraints, controls, skins, meshes and animations. An eye in each row shows or hides that object in Setup. New buttons expand or collapse the whole tree. Folders exist only in the panel and are not saved in the project.
- Move, Rotate, Scale and Shear have larger, distinct handles that light up under the pointer. IK targets are easier to see and the grid is quieter.
- Bones now have a filled, tapered shape with a dark edge. The bone under the pointer lights up and shows its name. Bone names no longer sit in boxes, parent links are dashed, and bones fade while a mesh or weight tool is active.
- The tool strip in Rig and Animate now has number fields for the active tool: position, rotation, scale or shear. They match the Inspector. In Animate a key button, also available as Key Transform Values, keys the shown values in one step.

- Rig, Mesh and Weights now show a slim bar in place of the closed Animation panel. It names the current clip and opens Animate.

- Fixed a crash when a tab such as Weights was opened for the first time after an update from an earlier panel layout.

- The last four deformer windows are gone. Warp points can be moved, rotated and scaled together in the viewport, in Setup and Animate. Driven parameters have fields, a response curve and a test input in the Inspector, and a stage strength that clips can key has its own field. A Vertex section shows the exact position and texture coordinates of a vertex, adds FFD points and lists its position after each deformation stage. In Setup, **Edit FFD Offsets in Viewport** lets the vertex tool move, rotate and scale FFD points, and **Drag Vertex UV** moves texture coordinates over the texture. The weight table of the old window and copying weights from vertex to vertex within one mesh are gone. The Weights panel assigns exact weights and copies between meshes.

- The Animation panel now shows and accepts rotation in degrees in the key readout, key settings and Graph, matching the Inspector. Project files, commands and scripts still use radians.

- Rebuilt the Animation panel. The header now switches clips, creates them and edits length and frame rate. The footer switches Dopesheet and Graph and sets Stepped, Linear or Bezier. Options collects the remaining playback, timing, key, clip, audio and view commands. The playhead lands on whole frames unless Shift is held or Snap to Frames is off. Summary and group diamonds select and move their keys. Double-clicking a key opens its settings and no longer deletes it. Pasted keys stay selected.

- Fixed New Animation doing nothing while a clip or character was selected. Fixed number dialogs turning a typed 1.5 into 15 on systems that use a decimal comma.

- Linked character settings are now edited directly in the Inspector: skin, images with their offsets, meshes, bone lengths and positions, and weights. Lists show only what the character changes from its rig, and removing an entry returns to the rig. Edit Character Weights opens the Weights tab instead of a separate window. For an external character, the Inspector offers to show it first.

- Fixed panels landing on the wrong side of existing panels when dropped on a window or viewport edge. They now dock where the preview shows, and neighboring panels keep their arrangement.

- Warp, FFD point and deformer order settings are now edited directly in the Inspector: warp grid and strength, other meshes that a warp deforms, new grid points, and the stages of a mesh with their strength and affine values. Add Warp creates a warp that covers its mesh right away. Warp Lattice Values keeps its window for rotating and scaling several points.

- Bounding box, clipping and path settings are now edited directly in the Inspector: points, end slot, inverse, knots, handles and bone weights. Points and bounding boxes show their world position in the current pose, also while animating. The matching Rig commands open these fields instead of dialogs. New shapes still open their dialogs. Fixed the garbled Bézier Path title in the Inspector.

- Skin settings are now edited directly in the Inspector: fallback, images with their keys, and the bones and constraints that belong to the skin. Skin Properties opens these fields instead of a dialog. New Skin still opens its dialog.

- Simplified the website to Home, Roadmap, Documentation and Download. The roadmap now starts with the four-step editor layout plan. Requirement and task details moved to a Detailed progress page, and older page links still work. The version, date and download link now come from the latest GitHub release.

- Image and mesh attachment settings are now edited directly in the Inspector: image, size, pivot, crop, mesh, source, texture mapping and sequence frames. Image Properties, Image Sequence and Texture Mapping open these fields instead of dialogs. Transform fields now fit a narrow Inspector.

- Constraint settings are now edited directly in the Inspector, with only the fields that the constraint kind uses. Path bones have an ordered list. Constraint Properties opens these fields instead of a dialog. A bone also lists the constraints that target it.

- Bone length, inheritance and visibility are now edited in a Bone section of the Inspector. A Constraints section lists the constraints that move the bone and adds new ones. Bone Length opens the field instead of a dialog.

- Slot bone, image, blend, visibility, draw order, tint and secondary tint are now edited directly in the Inspector. Slot Properties and Slot Image open these fields instead of dialogs.

- Replaced the Tools and Viewport panels and the Setup/Animate button with Rig, Mesh, Weights and Animate tabs, a labeled tool strip below the viewport and a View button. Saved layouts migrate automatically and the previous settings are kept. Added `cmd + K` for command search, `cmd + E` for Setup/Animate and `F5` to `F8` for the tabs.

- Added command search, a hierarchy **+ Add** menu and an item menu button. The project bar now shows Save, Undo, Redo, Export, Panels and Search. New, Open and Save As remain in the logo menu, and tool and rig command groups moved under More Commands.

- Fixed Zoom To Fit and Frame Selection using the previous viewport size right after a panel or mode change, which could leave artwork partly outside the view.

- Simplified the macOS application menu to About DynaMo and Quit DynaMo. About displays the editor logo, build version and attribution. Preferences remain under Settings in the logo menu.

- Dismiss open editor menus and nested submenus when switching to another application.

- Moved editor commands into a single DynaMo logo menu below the native title bar. Added New Project, Open, Save, Save As, Undo and Redo buttons, a fixed divider, the project filename and an unsaved indicator. View appears as Edit & Tools and Views as Panels.

- Restored keyboard access to Interpolation in the key editor, added ruler event flags, clarified viewport object counts and softened timeline button outlines with wider playback group spacing.

- Clarified key editing and Bézier units, separated event and playback markers, highlighted active rows and distinguished key frames from object counts. Improved tab focus, grouped controls and aligned the Graph and Dopesheet rulers.

- Reduced overlapping viewport bone labels and added rounded Graph intervals, a distinct zero line and an accessible numeric channel list. Events remain in Dopesheet. Graph labels now shorten long paths at component boundaries while preserving full tooltips and accessible names.

- Updated the local Animation Timeline with a labeled Graph scale, channel accents, key details, responsive playback controls, keying status, shortcut hints and keyboard feedback. Fixed a shortcut settings callback lifetime issue. [Verification scope](docs/development/PHASE_07_VERIFICATION.md#editor-panel-and-timeline-feedback).
- Removed the Unity-style timeline and Animation Layout selector. Graph and Dopesheet now share one layout. Use the Animation panel menu to change the clip frame rate. The Unity runtime is unchanged.

- Improved Tools guidance, active-tool and focus feedback, preset sizing, hierarchy density, empty Dopesheet guidance, time-field spacing and accessible text. [Local verification and limits](docs/development/PHASE_07_VERIFICATION.md#editor-panel-and-timeline-feedback).

## 1.0.0 - 2026-12-21

First macOS ARM64 release, distributed as an unsigned DMG.

- Closed all core-v1.0 GitHub issues (17 total) with macOS ARM64 verification evidence: mesh editing, weight painting, FFD, animation visibility, shared editor preferences, structured diagnostics, visual design system, viewport navigation, project management, atomic history, performance benchmarks, demo workflows, runtimes, runtime export, packaging, website/roadmap, and Metal exposure resilience fix.

- Implemented animation visibility (key display modes, hidden tracks/channels, curve visibility), playback speed, pause/restart transport, and persistent ghost colors/textured option.

- Implemented centralized editor preferences dialog and structured diagnostics model with categories, coalescing, filtering and clear.

- Implemented future extension panel registrar under Views > Extension Panels.

- Consolidated visual design system: centralized color tokens, spacing, icon factory, canvas and component style helpers.

- Fixed viewport exposure resilience: exposeEvent resets retry window on exposure return and retries draw on transient exposure loss during startup.


- Completed native macOS ARM64 window and Hierarchy dock resize profiling with 240 Debug and Release probes at effective 2× and 3× scales; broader release stability and packaging remain open.

- Added a read-only authoring context beneath the Tools panel Setup/Animate control, showing the selected rig, preview character, active clip and compatibility feedback without changing selection, revision or history. Verified on native macOS ARM64 Release at the default scale and half scale; hardware keyboard, screen-reader and Windows native verification remain open.

- Enabled soft selection for FFD world X and Y axis scaling in Animate, with weighted coordinate tests and native macOS ARM64 Release verification.

- Added dockable Tools and Viewport panels, a stable preset dock map, task-grouped top-level menus, accessible panel labels, explicit keyboard focus order, active-profile shortcut hints and Restore Defaults feedback. Verified on native macOS ARM64 Release; Windows keyboard and screen-reader verification remains open.

- Added Unity runtime geometry diagnostics, Profiler markers and a packaged Player scaling benchmark.

- Reused immutable Unity rig data across players with independent playback, pose overrides and physics.

- Added Unity runtime clipping, secondary tint, slot blend modes and animated draw-order rendering.

- Exposed evaluated Unity rig bone transforms and verified ordered constraints and deterministic Physics Reset.

- Added textured mesh deformation playback for Unity runtime packages.

- Added typed Unity runtime event callbacks with exact playback and loop-boundary delivery.

- Added Unity clip crossfades with custom weight curves and ordered override and additive animation overlays.

- Added per-player Unity skin, attachment placeholder and sequence frame switching.

- Added Unity clip looping, exact tick stepping and per-player procedural bone pose overrides.

- Added a Unity runtime package with JSON and binary rig import, atlas reimport and textured region playback.

- Added a read-only runtime package preview for JSON and binary with atlas rendering, clip playback and exact tick inspection.

- Added a windowless batch CLI with reusable settings for layered PSD import, atlas packing, media and Unity runtime export.

- Added versioned JSON and binary skeletal runtime export with atlas region binding, verified in Unity for v1.0. Unreal integration targets v1.1.

- Added optional local MCP discovery, scoped transaction preview and Apply, and extensible skill manifests.

- Added optional trusted Python scripting with a console, command preview and explicit Apply.

- Added PSD artwork reimport with automatic layer ID matching and manual mapping while preserving rigging.

- Added layered RGB8 PSD import for flat Normal-blend artwork.

- Added editable OpenRaster export for Setup poses and sampled animation frames.

- Added transparent APNG and VP9/Opus WebM export using a user-selected FFmpeg executable.

- Added offline PNG still and sequence export with fixed viewport framing and transparent backgrounds.

- Added deterministic project and skin texture atlas export with PNG pages and region metadata.

- Added selective native project merge for skeletons and clips, including compatible clip import into existing rigs.

- Added clip-local PCM WAV audio references, editable timing, Dopesheet waveforms, scrubbing and timeline WAV export.

- Added keyable Path and Physics parameters and clip-local Physics Reset events.

- Added editable physics constraints for deterministic secondary motion, with inertia, damping, strength and world-space force.

- Added ordered path constraints with distance or percentage positioning and spacing, tangent alignment and independent mixes.

- Added open and closed weighted Bézier path attachments with editable knots and viewport outlines.

- Added skin-specific bone and constraint membership in Configure Skin.

- Added linked mesh attachments with independent animated FFD and image sequence inheritance controls.

- Added ordered PNG image sequences for region and mesh attachments with keyable frame index, rate and Hold, Once and Loop playback.

- Added bone-following clipping attachments with an inclusive end slot, inverse clipping and stepped slot-key activation.

- Added editable bounding box polygons in Setup with viewport bounds and stepped slot attachment switching in Animate.

- Added compatible master-rig bone pose and animation key transfer via Copy Selected Bone Pose and Paste Keys at Playhead, with explicit mapping confirmation.

- Added Setup secondary RGB tint in Configure Slot for textured regions and skinned meshes, with undoable editing and persistence.

- Animate can move a reusable slot selection group to the front or back and key its draw order as one edit.

- Added transformable editor reference images from project PNGs with undoable visibility.

- Added persistent named selection groups with replacement, rename, deletion and additive recall.

- Added named point attachments with editable local transforms and evaluated viewport coordinates.

- Added optional compression, stretch and softness controls for two-bone IK in Setup.

- Undo and Redo menu entries now describe the next transaction, such as Undo Rename Object or Redo Edit Animation Keys.

- Added Compensated Bone Transform in Setup to edit a master bone while preserving child bone rest poses.

- Expanded Preview Animation Mix with two ordered overlay layers, additive and override modes, and editable three-point weight curves.

- Added Animation Events for named timeline markers with typed payloads, editing and deletion, and native C++ playback callbacks.

- Completed macOS ARM64 verification of integrated FFD authoring, including reflected rigs, noncommuting deformer order and preview-to-commit geometry.

- In Setup, select a mesh edge and use Select Mesh Boundary Loop to select an entire outer or hole boundary. Interior edges leave the selection unchanged. Verified on macOS ARM64 Release.

- Added undoable multi-channel key-time offset, key-time reversal, and stepped paste at the playhead.

- Added keyboard-accessible Viewport Preferences for persistent display settings, with Cancel and Restore Defaults.

- The Graph Editor shows selected numeric channels together and applies interpolation and numeric Bézier changes to selected keys in one undoable operation.

- Added a paused animation mix preview with adjustable blend weight. Closing the preview restores the active pose and leaves project data unchanged.

- Dopesheet time scaling now retimes all selected channels in one undoable operation, preserving keys when the requested scale would collide or exceed the clip.

- Added Animate controls for skeleton ghost counts, frame spacing, and opacity, verified during native playback and pending edits.

- Numbered object selection groups now persist in saved projects. Storing a group supports Undo/Redo, and recall works across the verified Setup and Animate tools.

- Added File > Welcome with keyboard-accessible recent projects and an editable two-bone rig sample. Verified on macOS ARM64 Release.

- The Diagnostics dock shows project structure counts, last-frame viewport metrics, and geometry and texture costs for the selected attachment. Verified on macOS ARM64 Release.

- The Asset Browser imports project-local PNGs, displays image dimensions and reports malformed images during replacement. Resized replacement is verified in the macOS ARM64 Release Metal viewport.

- Added Frame Selection and horizontal viewport flip. Verified rendered overlays, reflected picking and unchanged edit history on macOS ARM64 Release at Retina scale.

- Added a project asset browser for locating missing PNGs and relinking them by file or folder without changing attachment references. Verified portable save and reopen on macOS ARM64 Release.

- Verified Rig Controls authoring and animation, including paired scalar X/Y controls, and the Driven Parameters response editor on macOS ARM64 Release. The response editor adds a numeric key table, a curve graph and an input/output probe.

- Verified Nested Warp viewport authoring, keying and playback on macOS ARM64 Release. Coverage includes textured framebuffer indicators and isolated stage toggling in normal and forced CPU deformation modes.

- Set the first stable release to macOS ARM64 with all 87 applicable professional requirements. Target Windows x64 desktop support for v1.1.0, with hosted Windows CI continuing throughout v1.0 development.

- PRO-044 Stage 3A integrated soft-selection Translate passed on macOS ARM64 in Debug, Release and ASan/UBSan, with Metal presentation in both GPU and forced CPU deformation modes. Stage 3B adds verified Animate soft Rotate and Uniform Scale. Stage 4 verifies same-mesh Animate FFD pose paste and same-rig cross-clip deform key transfer on macOS ARM64. The evaluated foldover overlay passed on macOS ARM64. Integrated FFD Reset and continuous foldover playback passed on macOS ARM64 in Debug, Release and ASan/UBSan. The Beacon reference workflow passed on macOS ARM64 Release in both deformation modes.

- Native macOS ARM64 verification covers integrated FFD translation and keying, including independent-process cold reopen. Criterion 17 remains Testing / PARTIAL.
- Established the native C++23 core, transactional project editing, headless workflows, Qt editor and native Metal viewport.
- Added skeletal rigging, shared master rigs and linked character overrides, centralized shortcut routing and shared animation clips.
- Added weighted meshes, FFD, nested warp deformers, driven controls and representative Metal GPU deformation with a CPU reference path.
- Added version 6 hierarchy order, workspaces, recovery, shortcut profiles and verified macOS transform, hierarchy, Inspector, constraint, attachment and slot authoring.
- Added explicit boundary-chain welding for compatible seams in one writable master mesh, with staged preview, dependency disclosure and single-command history. Verified on macOS ARM64 Release.
- Added barycentric weight projection between compatible meshes with different tessellations. Verified on macOS ARM64 Release.
- Added explicit stable-ID weight copy between compatible mesh attachments with a preview and affected-owner disclosure. Verified on macOS ARM64 Release.
- Added opt-in selected-vertex weight cleanup with lock-aware normalization, threshold pruning and influence limits.
- Verified viewport weight binding and painting on macOS ARM64, including exact Auto Weights, Reset to Inherited, locked painting, pinned-rig persistence and rendered feedback.
- Integrated the approved DynaMo application icon. The Stage A publication audit records remaining distribution and platform decisions.

This list describes development milestones. Verification evidence and known limits live in the [roadmap](docs/development/ROADMAP.md) and [acceptance report](docs/development/PHASE_07_VERIFICATION.md).
