# Editor UX model

Status: implemented and verified on native macOS ARM64 Release for the current editor panels,
grouped menus and Setup/Animate context candidate. Windows physical keyboard and mnemonic behavior
remain NOT VERIFIED. This document
records the UX decisions that complement [the editor visual system](EDITOR_VISUAL_SYSTEM.md); the
surface placement and visual tokens stay with UI design.

## Scope

This pass covers how an author moves through the workspace tabs, viewport tool strip, View button, grouped
menus, Shortcut Settings and viewport preferences:
flows, keyboard and pointer paths, focus order, shortcut discoverability, accessible names and
states, and action feedback. It does not change the Command API, `ActionRegistry` identifiers,
or the centralized `InputRouter` input model.

## Task flows

### Switch tabs

- Click **Rig**, **Mesh**, **Weights** or **Animate** in the project bar, or press `F5` to `F8`. A tab sets the mode,
  the layout and the tools together.
- `cmd + E` and `cmd + TAB` switch between Animate and the last setup tab.
- If a mode change is refused, the previous tab stays selected.
- Tab changes leave the active clip, selection, project revision and undo history unchanged.

### Use a viewport tool

- Pointer: click a tool in the strip. Focus returns to the viewport so tool shortcuts keep working.
- Keyboard: Tab reaches visible, enabled tools in visual order. Space activates the focused tool and focus stays
  there. Menu buttons open with Space.
- Tooltips and accessible descriptions hold the full action name and active shortcut.
- When a tool needs a selection, the status bar states the reason, such as `Select a visible mesh to paint.`
  Animate states none, because posing needs no mesh. The tooltips of its shape tools say what they need. A Test pose
  and an open Warp grid need no hint either.
- **Warp grid** opens from a selected warp, one of its points, or the mesh that owns it. With several warps it opens
  the one edited last, otherwise the first.
- A click chooses and a drag changes the selection, wherever the drag starts. Move follows the pointer, Rotate turns around
  the pivot and Scale grows with the distance to it. This holds in Rig, in Animate and in a Test pose.
- Handles come first, and another visible bone or target can be dragged directly. Another image needs a click before. With
  nothing selected, or with the overlays hidden, a drag takes the image under the pointer. With nothing selected it draws a
  box in empty space.
- A click in empty space clears the selection. With a selection, a drag with the command key or the middle button draws a box.
- The light under the pointer shows what a click takes. The pointer stays a plain arrow, because the lit
  tool button and the handles already show the tool. During the drag the change stands beside the pointer, such as `+34.5°`, and Rotate and Scale draw a thin
  line from the pivot. `Escape` cancels, and the whole drag is one undo step.
- Close to the pivot, Scale counts as if the drag had started 100 pixels away, and Rotate begins 20 pixels from the pivot.
- A selected image shows the handles at once. In Animate and in a Test pose they are the handles of its bone, and a drag or
  the arrow keys pose that bone. The image stays selected. The bone is lit in half the
  color of a selected one, and the status bar names it. The number fields and **Key Transform Values** use the bone too.
  An image whose bone cannot be posed gives the reason when it is dragged or moved with the arrow keys.
- In Animate, `Escape` clears the chosen mesh or warp points, then returns to the transform tool. The image stays selected.
- Move is the first tool. The tool stays when another object is selected, until the user chooses another one.
- A selection without a position, such as a slot, says that it cannot be dragged. Nothing else moves instead.
- A quick click followed by a drag moves the part at once. A double click therefore selects like a click.
- Only the white middle of the handles covers a bone. Beside it the bone under the pointer comes first.
- A click takes the frontmost image. Each further click at the same place takes the image behind it, and after the last
  one the front image again. Quick clicks count too. A label at the pointer names the image and its place, such as
  `Iris 2/6`, from the first click on. It stays away when there is only one image.
- The steps start over when the pointer moves 4 pixels, the view changes or something else is selected. A drag moves the
  chosen image, also behind others.
- Transparent parts of an image do not take clicks, and hidden images are left out. The first click takes the
  image of the rig that is selected, and the further ones reach the images of every rig at that place. A bone or target under the pointer still
  comes first. Hidden bones take no clicks. The steps are off in Animate, in a Test pose and while a mesh or weight tool is on.
- Handles take drags. A click on a handle without a drag chooses the part below it, keeps the bone over an image of that
  bone, and keeps the selection beside the artwork. The arrows of Move can be dragged at the tip or along the shaft, and
  they travel with the part. The middle stays free for a drag in every direction.
- **Undo** and **Redo** without a step answer `Nothing to undo` or `Nothing to redo` in the status bar for four seconds.
- The Animation panel reports the result or the refusal of a command in the status bar for a few seconds.
- The chevron hides the strip. The choice is kept after a restart.

### Change the display

- Open **View** in the strip. Switches show their current state, and changes are saved immediately.
- **Restore Defaults** resets the display switches and shows
  `Viewport display preferences restored to defaults` for 3000 ms.

### Edit a bone

- Select a bone. The Bone section holds Length, Inheritance and Visible. **Bone Length** focuses the length field.
- Constraints lists what moves the bone and, below it, what targets the bone. Choose an entry to select that constraint. **Add constraint** opens the
  create commands.
- In a character pose, Length changes only that character. The label shows *override* and reset returns to the
  master value.
- Field, reset, drag and keyboard rules match slots, described next.

### Add a constraint

- Select a bone and choose a constraint from **+ Add**, the bone's menu or **Add constraint** in the Inspector. It is
  created at once as one undo step and selected, so its target can be dragged and its fields edited.
- **IK** uses the selected bone and the child bone at its tip. A bone without a child uses its parent instead, and two
  selected bones form the chain themselves. The target starts at the tip and the elbow keeps its side.
- **Aim** puts the target in front of the bone. **Physics** starts with the default values.
- **Transform** opens a bar below the viewport. Click the bone to follow in the viewport or hierarchy, or choose it in
  the bar. The bone keeps its place as an offset. Escape or **Cancel** returns to the bone.
- **Path** uses the selected bones, parents first. A rig with several paths asks for one in the same bar, and a rig
  without a path shows a message. The bones move to the path.
- Except for Path, adding a constraint does not move the character. A constraint that cannot be added says why.

### Edit a constraint

- Select a constraint. The Inspector shows only the fields that its kind uses. **Constraint Properties** focuses
  the first field.
- Bone, Child bone and Target offer objects from the same rig. **World point** clears the target of an aim or IK
  constraint and shows Point X and Point Y.
- Rotate a bone that an IK or aim constraint turns, and its target follows. The first bone of an IK chain turns the
  whole chain, the second turns alone and stops when the joint is straight. Escape cancels and one Undo reverts it.
  In Animate the change goes to Target X and Target Y, so the hand moves in a line between two keys.
- The target is a handle. Drag its ring in Setup, in Animate and in a Test pose. Under the pointer the ring lights up and
  shows its name. While it is selected, X and Y in the tool strip show its world position with every tool. Typing there
  does what a drag does, and in Animate the key button keys both values.
- Rings show in Rig, in Animate while no point tool is on, and in Weights while **Test pose** is on and Paint is off.
  Mesh has none. A hidden ring cannot be clicked. In Animate the rings of other rigs fade with their bones.
- A Transform constraint follows a bone, so it has no ring. While it or its bone is selected, a link mark lies in the
  middle of the line between the two bones, or beside it where a bone would cover it. Click the mark to select the
  constraint, also over a tool handle.
- While a pose is tested, a frame with the words **Test pose** surrounds the picture.
- Undo takes back the last change of a tested pose first and leaves the project as it is. Redo repeats it. Project edits
  made during the pose, such as painted weights, keep their place in that order and leave the pose as it is. Reset Pose
  is one step too. The steps end with the pose. In a character pose a moved bone changes the linked character, so its
  step belongs to the project.
- The target stays in place when it is a bone, when Mix is below 1, when Softness, Stretch or Compress is used, when
  another constraint changes the same bones, in a character pose and while **Don't move** or an Adjust of selected
  rotation keys is active. The status bar says whether the target follows.
- Values from 0 to 1 have a slider beside the number. Escape cancels a slider drag.
- **Path bones** lists the bones in order. Add, move or remove one at a time. The last bone cannot be removed.
- When the rig rejects a target or order, change the other value first or turn off **Enabled** while you rearrange.
- In a character pose, only Mix and Bend change that character.

### Edit an image

- Select a region or mesh attachment. **Image Properties** focuses the image choice. Position, rotation, scale and
  shear stay in the Transform group, and the closed **Basis matrix** section holds the exact matrix.
- Size and Crop appear for regions. Mesh and Texture mapping appear for mesh attachments.
- Choosing another mesh clears the source, and clearing the source turns off sequence inheritance, in the same step.
- **Sequence frames** lists the frames in order. Add, move or remove one at a time. An image may repeat. Removing
  the last frame removes the sequence.
- An image that cannot be opened is refused with a reason, and the previous image stays.
- While a linked character is previewed, **Texture Mapping** changes only that character. The label shows
  *override* and reset returns the whole mapping to the master value.

### Edit a skin

- Select a skin. **Skin Properties** focuses **Use as fallback**. A new fallback replaces the former one of the same
  rig in the same step.
- **Skin images** lists each image as slot / key → image. **Add image** offers the images of every slot. The new entry
  uses the slot's own key, or the image name when that key is taken or empty.
- Choose an entry to edit its **Key** and **Image** below the list. An empty key, or a key the slot already uses in
  this skin, is refused with a reason and the former key stays.
- **Skin bones** and **Skin constraints** list the parts that work only with this skin. Each is offered once.
- The lists appear for one skin in Setup while no linked character is previewed.

### Add a slot, clipping shape, bounding box, path or point

- Select a bone and choose **New Slot**. The slot goes on top of the draw order and is selected, so a shape, path or
  point can follow at once from **+ Add** or its menu. Each is one undo step and becomes the selection.
- A shape covers the length of the bone, and a path starts as an arc from one end to the other. A clipping shape clips the next slot in the draw order.
- The new shape or path joins the fallback skin, and a rig without a skin gets one named **Default**. An empty slot
  shows it at once. A slot that already shows something keeps it, and the status bar says how to change that.
- A clipping shape needs a second slot. The status bar says so when there is none, or when no slot lies above.

### Add an image, mesh, reference image or skin

- The **Images** folder at the end of the hierarchy lists the PNG files of the project with small pictures. It is
  closed at first, and search finds images by name.
- Drag an image from the folder, or a PNG from the file manager, into the viewport. It lands where it was released,
  upright and at its pixel size, and stays **loose**: it belongs to no bone, also when it was dropped on the character.
  Nothing is asked. Several files share the place and keep their order.
- A loose image lies above the rigs and can be moved, turned and scaled like other objects. The hierarchy lists it at
  the top level with the note **not attached**. It does not follow a bone, and clips, character previews and runtime
  packages never contain it.
- To attach loose images, drag them in the hierarchy onto a bone. Each gets a new slot on top of the draw order.
  Dragged onto a slot, one image joins that slot and is shown there, and the status bar names the image it replaced.
  The image keeps its place, rotation and scale in the viewport. **Attach to Bone…** in the row menu does the same: click
  the bone, or choose it in the bar. Each way is one undo step.
- An image dropped on a bone in the hierarchy gets a new slot at the middle of the bone. One dropped on a slot joins
  that slot. A double click, or Enter, does the same for the selected bone or slot.
- A click on an image marks its row and keeps the selected object. Delete and Rename do nothing on such a row and say
  so.
- The image takes the name of its file and joins the skin like a shape. Undo removes it.
- **New Region Attachment**, **New Mesh Attachment** and **New Reference Image** open the Images folder. A thin bar
  below the viewport says what the image is for, and a double click or Enter uses one. A project with a single image
  uses it at once. A mesh attachment asks for the mesh first when the rig has several.
- A file from outside the project folder is copied to its folder **Images**. Undo keeps the file. An unsaved project, an
  unreadable file and Animate show a message instead.
- **New Skin** creates an empty skin at once. The first skin of a rig is its fallback. Add its images, bones and
  constraints in the Inspector.
- Escape or **Cancel** closes the bar and changes nothing.

### Edit a bounding box, clipping shape, path or point

- **Points** lists the corners of a bounding box or clipping shape in order. Choose one to edit its X and Y below the
  list. **Add point** puts a point halfway to the next one. An outline whose edges cross is refused with a reason.
- **Clip through** is the last slot that a clipping shape cuts. **Inverse** hides the inside instead of the outside.
- **Knots** lists the knots of a path. Choose one to edit the knot and its two handles. **Add knot** splits the curve
  behind the current knot without changing its shape. Behind the end of an open path it continues along the last handle.
- **Knot weights** lists the bones that move the part chosen in **Weights of**: the knot, the handle in or the handle
  out. Weights are relative. Without bones the part follows the slot.
- A bounding box shows its world bounds and a point shows its world position and heading. They follow the drawn pose,
  also while animating. **Inspect Evaluated Bounds** and **Inspect Evaluated Point** focus them, and the text can be copied.
- The lists appear for one object in Setup while no linked character is previewed.

### Work in the Mesh tab

- A click takes the image before the bone over it, so an image under a bone is one click away. A bone is chosen beside
  the artwork or in the hierarchy. While a pose is tested or a bone is asked for, bones come first again.
- Bones are faint in the whole tab. The outline of the selected mesh has the same color with and without a tool.
- While a point tool is on, only the open mesh answers. Escape clears the points, then leaves the tool and keeps the mesh,
  then clears the selection. Another mesh chosen in the hierarchy keeps the tool on and shows its points at once.
- The buttons follow the selected artwork. An image offers **Make mesh**, **Draw** and **Trace**, and a mesh offers
  **Points**, **Edges**, **Fill**, **Draw**, **Trace** and **Reset**. With nothing selected there are no buttons and the status bar says to click an image.
- **Make mesh** gives the image a mesh with four corners and starts **Points**.
- **Edges** draws own edges, which the automatic triangles keep. Drag from one point to another. The line turns orange over
  a point, and a drag that ends beside one does nothing. An edge that would cross another one, or the outline, is refused
  with the reason.
- A click selects an own edge, a drag moves it, and `Delete` removes it. The outline and the automatic edges do not answer,
  except to `Cmd` (`Ctrl` on Windows) and a click, for the commands that split or flip an edge.
- Own edges are saved with the project. A point on one gives two own edges, and a removed point takes its edges along.
- The Inspector of a warp has **Edit grid on the character**. The **Deform** section of a mesh has the same button for its
  warp and FFD stages, or **Add a warp grid**.
- Faces, splitting, flipping, triangulating and the texture coordinate drags are under **More Commands**.
- Rig, Mesh and Weights share the widths of the side panels, and the character stays at the same place when the tab
  changes. A changed width applies to all three. Animate and custom layouts keep their own.

### Shape a mesh with points

- **Points** in the Mesh tab adds, moves and removes points on the character. A click inside the mesh or within 6 pixels of
  an edge adds a point and selects it. A drag from an empty place selects with a box and adds nothing.
- Before the click, a faint point follows the pointer with thin lines to the points that its triangles will join. In a mesh
  with more than 400 points the lines show the clicked triangle. Outside the mesh a click only clears the points.
- A click on a point selects it, and `Shift` or the command key adds more. A drag moves the selected points. The triangles
  follow at once, so a point can pass the others.
- The picture stays still while a point slides over it, and the point stops at the border of the image.
- A double click on a point, or `Delete`, removes it and closes the gap. Its keys and weights go with it. While the tool is on,
  `Delete` never removes the image. The second click of a double click keeps a point that the first one made.
- A new point takes its texture place, bone weights and setup offsets from its corners. Animation keys of the corners are
  not copied to it. A linked character with its own weights on the mesh gives the point a share of them.
- Each change is one undo step. A change that would make the outline cross itself, or leave a point outside, is refused and
  the status bar says why.
- `Escape` cancels a drag, then clears the points, then ends the tool. The mesh stays selected.
- Exact rest and UV values are in the Inspector.

### Edit a warp or the deformer order

- **Add Warp** creates a 3 × 3 warp that covers the selected mesh. Inside another warp it starts with the same grid.
- A grid that already holds points or other warps keeps its columns and rows. The reason appears below the fields.
- **Other meshes** lists further meshes that the warp deforms. It appears for a warp directly on a mesh.
- **Grid points** chooses a cell by column and row. **Add point** adds the point and moves to its offset. The button
  reads **Select point** when the cell already has one. A point keeps its cell.
- **Deform** lists the stages of a mesh in the order they run. Skinning stays last. Choose a stage to turn it off or
  change its strength. **Add affine** adds a stage with two basis vectors and a move. Only affine stages can be removed.
- **Animate strength** lets clips key the strength of the current stage. The stage then stays until that property is removed.
- In Animate only strength and offsets are shown, and edits wait for a key like other fields.
- In the warp tool, **Move**, **Rotate** and **Scale** act on the selected points. Rotate and Scale turn around the center
  of the selection and need two points, or one point with **Soft select**. The tool always starts with Move.
- In Animate, **Grid points** only selects points that exist.

### Edit a driven parameter

- Select it in the hierarchy in Setup. The fields set whether it runs, how it combines with the target, its scale and its
  output offset. The line above **Response** names what drives what.
- **Response** lists the keys from input to output. **Add key** adds one on the curve behind the current key. A key that
  moves past another one keeps its selection. Two keys cannot share an input, and one key always remains.
- **Test input** shows the output on the curve. It never changes the project.
- The strength of a stage that clips can key has its own field when that property is selected, in Setup and Animate.

### Read or set exact vertex values

- Select a mesh and open **Vertex**. It starts closed. **Vertex** chooses a vertex by number and follows the one picked
  with the vertex or weight tool.
- **X, Y** and **U, V** are editable in Setup. **Add mesh point** makes the vertex movable in clips and shows its offset. The
  button reads **Select mesh point** when the vertex already has one.
- **After each stage** lists where every deformation stage leaves the vertex in the current pose, also while animating.
- **Mesh Tools** (`Option + E`) opens this section in Setup and **Mesh points** in Animate.
- A new mesh follows one bone. **Bind bones** in Weights adds more: click them on the character, then press **Apply**.
  **Auto weights** spreads the weights over the bound bones, with **Blend** for the width of the bend.
- Faces, edges and outlines are edited with the Mesh tools, and weights with the brush, Fix weights or the Weights panel.

### See the weights of a mesh

- In Weights the selected mesh lies above all other artwork, which turns pale. A click on it takes it, whatever lies in
  front of it in the drawing order.
- A selected mesh shows all of its bones. Each bone has its own color, on the character too, and the colors mix by weight.
  Bones that the mesh is not bound to are grey. The colors follow the order of the skeleton, and nothing is saved for them.
- A selected bone, or **Paint**, shows the weights of that one bone, from dark for none to bright for all. A click on the
  mesh shows all bones again. **Bone** does the same: it lists **All bones** first, except while Paint is on.
- The view is the same before, during and after a stroke, and while Fix weights or Auto weights shows a result. The drawing
  stays faintly visible below the color.
- While bones are chosen for **Bind bones**, the artwork is clean.
- A plain image has no weights. The strip says so in place of the kinds of brush.
- Each point is a small pie of its bones. With one bone shown it is a dot in the color of the weight. When points stand
  closer than about 22 pixels, only the ones near the pointer are drawn.
- Point at one to list its bones with their share in percent. With one bone shown that bone comes first, also at 0%. The
  list stays away while Paint is on. Bones with the same name get a word of their parents, here and in **Bone**.
- Closing **Bind bones** or **Fix weights** turns Paint off again if it was off before, so the next click does not paint.
- The one bone is orange. Its name is in **Bone**, and a bone under the pointer shows its name on the character.
- While **Paint** is on, a click on a visible bone beside the mesh chooses it. A bone of the mesh lights up, shows its name and the
  brush ring goes away. Another bone only says that it is not bound. This holds only where the brush reaches no point of the mesh, and a drag from there still paints.
- Over the mesh, hold the command key (`Cmd` on macOS, `Ctrl` on Windows) and click a bone to paint its weights. The
  bones become clear and the brush ring goes away while the key is down. The mesh stays selected and nothing is painted. A
  click beside a bone, or on one that the mesh is not bound to, only says so.
- **Test pose** shows the clean artwork in its true order, until **Paint** is on. It starts with Paint off, so that a drag moves the bones.

### Change the weights of a point

- With Paint off, click a ringed point in Weights. Its ring becomes thick and a list of its bones opens beside the mesh. The
  selection stays. What has the ring takes the click, also above a bone or other artwork.
- Drag a number sideways, two pixels for one percent, or click it and type a whole percent. The other bones keep their
  proportions and the sum stays 100. The rows keep their places. One drag or entry is one Undo step.
- `Enter`, `Tab` or a press anywhere else applies a typed number.
- Click a bone of the mesh on the character to list it, first at 0%. A bone that the mesh is not bound to only says so.
- Locked bones keep their weights, also while other bones change. The list marks them and gives them no field.
- `Delete` still deletes the selected mesh, also while points are chosen.
- A bone that alone holds the point has no field. Raise another bone to lower it.
- `Shift` and a click add or remove points. The list shows the range, such as 20 to 65%. A drag changes each point by the
  same amount, and a typed number sets all of them.
- `Escape` ends a drag or an entry first and leaves the points after that. A click beside the points also leaves them, and
  only the next click selects something.
- Points that were chosen before **Test pose** stay there with their list while any bone is posed, so they can be corrected in
  the bent pose. Other points of the mesh appear near the pointer, and a click takes them.
- The status says when a typed number does not reach a point, because no other bone can take the rest.
- The list keeps its place while the same points are chosen, unless a posed bone needs the room.
- The list lists up to eight bones and sums up the others. A click on one of those on the character lists it.

### Create a mesh from an image

- Select an image, or the slot that shows it, in Mesh and choose **Trace**. A bar opens below the viewport, the new mesh is
  drawn on the character above other artwork, and the pointer and camera keep working.
- **Trace** follows the outline of the artwork with a small margin and keeps holes and separate parts open. It adds no
  points inside. **Hull** in the action search draws one outline around everything.
- **Alpha** leaves out pixels that are more transparent. **Detail** follows the outline more closely and adds points. It
  starts low, and the mesh covers every visible pixel at any value. The mesh changes while a slider is dragged. The bar shows the counts and the affected rig, or why no mesh can be made.
- Focus starts in the Alpha number. **Apply**, or Enter in the bar, creates the mesh as one undo step and selects it.
  **Cancel**, Escape in the bar or viewport, or another tab drops it.
- Selecting another image previews that one with the same settings. After any other edit, Apply shows the new result
  first instead of writing it.

### Fill a mesh with points

- Select a mesh in Mesh and choose **Fill**. The bar opens in the same place, and the new points and lines are drawn on the
  mesh. **Detail** sets how close the points are, and the bar shows how many are added.
- The points that are there stay, with their weights and keys. The new ones share the weights and setup offsets around
  them, and keep a distance to the outline and to other points.
- A long own edge gets points on itself at the same spacing. Each part stays an own edge.
- **Apply** or Enter adds them in one undo step. **Cancel**, Escape, another tab or another selection drops the preview.

### Draw an outline

- **Draw** shows the whole picture with a thin frame and takes an outline point by point. It gives an image a mesh, or a
  mesh another outline. A mesh drawn before stays as faint lines and points.
- A click adds a point, a click on a line puts one into it, and a drag moves one. Points stop at the frame. Near a point of
  the old outline they snap to it, and it keeps its weights and keys. `Cmd` (`Ctrl` on Windows) places a point freely.
- A dashed line joins the last point with the first one. A click on the first point, or `Enter`, closes the shape and shows
  the triangles. A closed shape can still be changed. `Enter` or **Apply** then writes it as one undo step and starts
  **Points**. **Apply** also closes an open shape.
- Lines that cross are red, and **Apply** waits. The dashed line does not count while the shape is open.
- Offsets of mesh points are left out while the picture is shown flat, and apply again to the finished mesh.
- Undo and Redo step through the drawing and leave the project alone. `Delete` removes the selected point, or the last one.
  `Escape` cancels a drag or takes back one step, and leaves Draw when there is none.
- Another tab or another selection keeps the drawing, also when its object is deleted and brought back with Undo. The bar
  returns with the object. `Escape` then has its usual meaning. Only
  **Cancel**, or taking back every step, drops it. It is not saved with the project.

### Trace a mesh again, or start over

- With a mesh selected, **Trace** opens the same bar and gives the mesh a new outline at the same place of its picture.
  **Reset** gives it the four corners of the picture. Both show the result on the character first.
- Weights and setup offsets carry over to the new points. A point that is already at the right place stays with its keys.
- An own edge stays when both of its points stay and the new outline leaves room for it.
- The bar shows the points before and after. It names what cannot carry over before **Apply**: mesh point keys, setup
  offsets of removed points, and own edges. A picture that was bent at a removed point becomes straight there, and the bar
  says that too. **Apply** is one undo step.

### Move mesh points in Animate

- **Mesh points** shows the points of the selected mesh. Drag one, or several selected ones, on the character. Every point
  can move at once, no preparation in Setup is needed. The first drag adds what the mesh needs.
- With Auto Key the drag is one key at the playhead. Without it the shape stays unkeyed, like the pose of a bone, until
  **Key**. One Undo takes back the drag and everything that it added.
- One key holds the shape of the whole mesh. A point that never moved keeps its setup place at the other keys, so a new
  point does not bend the rest of the clip. Before its first key the mesh rests, and after its last one it keeps the shape.
- **Reset** returns the whole mesh to its setup shape at this frame, whatever is selected, and keys that with Auto Key.
- The Animation panel has one **Mesh points** row per mesh. Its keys are selected, moved, copied and deleted like other
  keys, and its key button adds or removes the whole shape. The first key scrolls the list to the row. Graph has a curve
  for every point.
- In the hierarchy the points of a mesh stay in a closed **Mesh points** folder.
- When linked characters use the rig, the status line names them while points are selected.

### Edit mesh points and texture coordinates in Setup

- With **Points** active, a drag moves the points of the mesh. **Edit offsets on the character** in the Inspector makes drags move the FFD points
  of the selected vertices instead, with Rotate, Scale, soft selection, copy and paste. A check mark shows that it is on.
  It turns off when the vertex tool closes. A vertex without an FFD point stays in place and the status line says so.
- **Drag Vertex UV** under **More Commands** opens the texture beside the character and shows the vertices over it. Click or box-select
  them, hold `Shift` to add or remove one, and drag or use the arrow keys. **Apply** or `Enter` writes one undo step.
  **Cancel** or `Escape` discards the change. The panel closes when the project or the selection changes.

### Edit animation keys

- Select keys in the Dopesheet or the Graph. The Inspector shows a **Key** section above the object, or **Keys (3)** for
  three keys. It is hidden without a selected key and outside Animate.
- One key shows its object and channel, **Frame**, **Value** and **Interpolation**. Rotation is in degrees. Several keys
  show only what they share: **Interpolation** reads Mixed when they differ, and a change applies to all of them.
- Several keys also show **Offset (frames)**, which moves them, and **Scale times (×)**, which spreads or tightens them from
  the earliest one. **Offset Selected Key Times** and **Scale Selected Key Times** focus these fields. A move that leaves
  the clip or meets another key is refused with the channel and frame, and no key moves.
- **Bézier** adds the four handle fields. A key that becomes Bézier gets handles that follow its neighbors.
- Enter, or leaving a field, applies a change as one undo step. Escape drops the typed text. A frame outside the clip, a
  frame with another key of the channel, a value that is not a number and a first handle after the second are refused
  with a reason.
- A double click on a key, the key readout of the Animation panel and **Key Properties** open the Inspector and focus the
  value. No window opens, so the character stays in view.

### Add a property to animate

- **Add Property** opens a searchable list over the channel column of the Animation panel. No window opens, and the
  character and the keys stay in view.
- A click on a property, or Enter, adds its first key at the playhead as one undo step. The list stays open for the next
  property and marks this one as Added. The new channel is selected.
- Typing narrows the list and Down moves into it. Escape, the close button or a click elsewhere closes it. It also closes
  when playback starts or when nothing that can be animated is selected.
- **New Empty Track** opens the same list and adds the track without a key.

### Answer a question of the Animation panel

- **New Animation** creates the clip at once and opens it. A line at the bottom of the panel offers its name for typing.
  Escape keeps the suggested name.
- **Playback Speed**, **Audio Timing** and **Crossfade to Clip** ask in the same line. Enter applies the answer and Escape
  drops it. A refused answer keeps the line open and shows the reason.
- **Set Duration** and **Frames Per Second** focus their numbers in the header. The line asks for them when the header has
  no room. The length is in frames.
- **Insert or Update Key** keys the active channel with its current value and focuses the value in the Inspector.

### Set ghost poses and preview a mix

- **Ghost Skeleton Options** opens a bar below the viewport and shows the ghosts when they are off. Every change shows on
  the character at once and is kept for the next start. Close, or Escape in the bar, hides the bar and keeps the ghosts.
- With images, the ghosts lie behind their character, which keeps its own colors. A clipping mask cuts each ghost as in the
  pose of that ghost. Artwork behind the character stays
  behind the ghosts too. The pose next to the current one has the chosen opacity and poses further away are fainter.
  Without images, the ghosts are thin bone lines over the character, because its body would hide them.
- **Motion Path** shows the way of the active selected part through the clip, in Animate. A bone shows
  the way of its tip, an image that of its bone, and a constraint that of the end of its limb. There is one dot per frame,
  so wide gaps are fast. Where the dots would touch, only the line stays, and zooming in brings them back. Large dots are
  keys of the part or of the IK target that moves it. The white ring is the playhead, and the two colors are those of the
  ghosts. While a bone or a target is dragged, the path shows the way that a key of this pose would make, and an
  unkeyed pose keeps showing it. The large dots stay at the keys of the clip. It is off at first, takes no click and is
  kept for the next start. A clip of more than 1,200 frames has fewer dots with
  straight lines between them. With physics the path ends after ten minutes, where the
  character cannot be posed either.
- Icons beside the View button show whether the motion path, the ghosts and the bones are on, and switch them. The bones
  have theirs in every tab.
- `M` switches the motion path and `O` the ghosts, in Animate, from the viewport, the Dopesheet and the Graph. The keys do
  nothing while text is typed and can be changed in Shortcut Settings.
- `B` or Frame Selection in the View menu brings the selection into view, in every tab. A constraint is framed with its
  bones and its target, and a visible motion path as a whole. The shown character is framed as a whole. Single points
  come into view without zooming in, and a selection without a place in the viewport gives a notice.
- **Preview Animation Mix** opens a bar with up to two layers of other clips of the rig. It follows the playhead. The pose
  cannot be edited or keyed during the preview. Close, Escape, playback or any change of the project ends it and brings
  back the pose of the open clip.

### Reduce the keys of a clip

1. Select the keys to thin out, or none for the whole clip. Choose **Reduce Keys** in the Keys menu, in Options under Clip, or in
   command search. The bar opens below the viewport with the number focused.
2. Change **Points may move**. The counts, the dim keys, the curve and the character follow. Play the clip to judge it.
3. **Apply** writes one undo step. **Cancel**, or Escape in the bar or the viewport, drops the preview.

- The first and last key of a channel and the ends of the loop always stay. A selected key can only go when the key before it
  is selected too, because the curve that starts there takes over its shape.
- The keys can be selected and edited meanwhile, and the result is compared again. The pose cannot be edited.
- A clip with thousands of keys can take seconds. The editor stays usable and the bar says "Comparing…".
- The comparison uses the default look of the rig. Skins and characters with other artwork are not compared.

### Add or edit an animation event

- **New Event** in **+ Add** or the Clip menu puts an event at the playhead as one undo step and selects it. The Inspector
  shows an **Event** section, and the name is ready for typing. No window opens.
- **Name**, **Frame** and **Value type** apply with Enter or on leaving the field, each as one undo step. **Value type** is
  None, Boolean, Number or Text, and the matching value field appears below it. A number and its text keep their content
  when the type changes.
- A click on a flag in the event row selects the event, and a double click focuses the name. **Event** lists every event of
  the clip when there are several, so events on the same frame stay reachable.
- **Delete event**, or Delete in the Dopesheet, removes it. An empty name, a frame outside the clip and a value that is not
  a number are refused with a reason. Escape drops the typed text.
- A dragged flag snaps to whole frames like a key. Shift, or Snap turned off, places it freely.

### Edit a linked character

- Select a linked character in Setup. The sections change only this character. The rig stays as it is.
- **Character images** and **Character bones** list what differs from the rig. **Change image** or **Change bone** opens
  an entry. Nothing is stored before its first value. Remove an entry to return to the rig in one undo step.
- The reset button next to a value returns that value alone.
- **Character meshes** chooses another mesh for a slot and key. **Assign mesh** creates a skin for this character.
- **Character weights** shows how many vertices differ. **Paint weights** opens the Weights tab, and **Use rig weights**
  clears the changes of that mesh.
- An external character is read while it is shown. **Show character** opens the sections, and its Rig commands do so
  themselves. A changed source file blocks edits and shows the reason. Meshes cannot be assigned.
- Rotation and scale of a bone are set in the pose, not here. Removing the bone entry clears them as well.

### Edit a slot

- Select a slot. The Inspector shows its Slot and Color sections. Each change applies at once as one undo step.
- **Slot Properties** and **Slot Image** open the Inspector and focus the matching field.
- Tab moves through section headers, fields and reset buttons. After a mouse click on reset, focus returns to the
  viewport. Space opens or closes a section.
- Drag a number's label to preview. Release applies the value and Escape restores it. The wheel changes a value only
  while its field has focus.
- A rejected edit shows its reason below the fields and restores the value.
- In Animate, only keyable fields appear. ◆ marks a key at the playhead.

### Read the authoring context

The status bar identifies the selected rig, preview character, active clip and any qualifier. It is plain text,
skipped by keyboard focus and shortened on the right. The tooltip and accessible name keep the full text.

### Discover and change shortcuts

- Hovering or focusing a tool or tab exposes the chord from the
  **active** profile in its tooltip and accessible description.
- Opening `Settings > Keyboard Shortcuts…` and accepting a profile change refreshes all panel hints
  through `ShortcutManager::binding_text`; Cancel keeps the previous hints unchanged.
- Unassigned actions show no shortcut suffix rather than an empty separator. Menu items do not set
  Qt `QAction` shortcuts because the editor dispatches bindings through its own `InputRouter`;
  shortcut labels in menus are a future discoverability follow-up.

### Navigate grouped menus

- Escape dismisses an open menu and returns focus to its parent menu or the viewport.
- Root commands stay at the top of each long menu; task submenus group the remaining one-shot
  commands in the order recorded in `EDITOR_VISUAL_SYSTEM.md`.
- All existing action ids, availability gating and shortcuts are unchanged, so a command moved into a
  submenu keeps its keyboard and Shortcut Settings path.

## Focus order

Explicit `QWidget::setTabOrder` chains follow the visual order of the tool strip. Hidden or disabled controls are
skipped. The View button and chevron come last.

Focus rings remain visible on every panel button, checkbox, reset button and dock header through the
existing stylesheet rules. The smoke checks verify traversal with synthetic Tab key events in a
native window; Windows focus behavior and screen-reader announcements remain pending.

## Accessible names and states

| Control | Accessible name | Accessible description |
|---|---|---|
| Tool button | Visible label, e.g. `Move` | Full action label, then `. Shortcut: <chord>` when assigned |
| Workspace tab | Visible label, e.g. `Mesh` | Purpose and active shortcut hint |
| Brush fields | `Brush size`, `Brush strength` | Value field |
| Authoring context label | Full plain-text context, e.g. `Rig: Second rig` | Non-interactive, skipped by Tab |

Checkable state follows the bound action, availability follows the `ActionRegistry` predicate, and
the `ShortcutManager::binding_text` lookup matches the same category/reference rule used by
`ShortcutManager::rebuild` so displayed hints and dispatched bindings cannot diverge.

## Feedback

- Tool and tab state: checked styling and checkable button state.
- Display changes: menu checks follow `Viewport::display_preferences()` after every change.
- Shortcut edits: the existing Shortcut Settings dialog validates conflicts, supports reset,
  import/export and profile switching; accepting updates panel hints immediately.
- Validation and error messages for existing dialogs are unchanged.

## Verification and platform limits

Native macOS ARM64 Release evidence for this pass:

- `editor.workspaces`: tabs and mode, refused mode change, all four tabs at 1080 x 640 with labels, focus order,
  focus return after a click, accessible names, View menu state, brush fields, shortcuts and layout migration.
- `foundation_editor --preferences-smoke` exit 0: keyboard access, Cancel, persistence and Restore
  Defaults for viewport preferences.
- `foundation_editor --authoring-context-smoke` exit 0 at the default scale and
  `QT_SCALE_FACTOR=0.5`: duplicate rig/clip names, multi-rig selection, stable active clip
  ownership, temporary pose and linked preview contexts, incompatible clip preview feedback,
  long HTML-like plain-text names, bounded label width, full accessible metadata, document
  replacement and unchanged revision/history. This is Qt accessible-property coverage; a
  screen-reader announcement audit is not claimed by this test.
- `foundation_input_tests`: `Input.ShortcutHintMatchesReferenceAndUpdatesWithProfile` passes,
  covering reference matching, empty lookups, profile updates and reset alongside the existing
  input tests.
Counts for each checkpoint are in [the verification report](../development/PHASE_07_VERIFICATION.md).

Limits and unverified areas:

- Windows native keyboard traversal, mnemonics and screen-reader behavior are NOT VERIFIED.
- A full VoiceOver/Narrator announcement audit has not been performed; current evidence asserts
  Qt accessible properties and synthetic focus traversal in the native smoke test.
- The logo menu shows active profile hints for direct project commands. The input router handles the bindings. Nested menus retain their existing labels.

## Command search, Add and item menus (#312)

- **Search Commands** opens from the project bar or logo menu. Type to filter by label or location. Up, Down,
  Page Up and Page Down move through results while the text field keeps focus. Return runs the selected
  command after the dialog closes. Escape closes it without running anything.
- Unavailable results stay selectable, are dimmed and state the reason, such as `Select a slot`. Return does
  nothing on them.
- **+ Add** in the hierarchy lists create commands under Bones, Artwork, Constraints, Character and Motion.
  Disabled entries state the requirement on the right of the row, such as `Select a bone`.
- The item menu opens with right click, the context menu key or the button on the current row. It adds the
  commands for one selected object's type. Existing entries and their order are unchanged.
- `cmd + K` opens command search in the default profile.

Physical input, focus restoration in a live window, screen readers and Windows are NOT VERIFIED.

## Implementation map

- `editor/input/input.hpp` / `input.cpp`: `ShortcutManager::binding_text` for active-profile hint
  lookup.
- `editor/application/tool_strip.cpp` / `.hpp`: tool buttons, accessible properties, focus order and View menu.
- `editor/application/workspaces.cpp` / `.hpp`: tab changes, `AuthoringContextLabel`, `set_authoring_context`,
  shortcut hints and `exercise_panels` UX checks.
- `editor/application/rig_controls.hpp`: `publish_authoring_context` from the Inspector/clip refresh
  path and `on_authoring_context` callback wiring.
- `editor/application/main.cpp`: `exercise_authoring_context` native fixture and callback registration.
- `editor/application/shortcut_settings.cpp` / `.hpp`: optional profile-change callback after the
  shortcut dialog closes.
- `editor/application/main.cpp`: initial hint sync after saved-profile load and callback wiring.
- `tests/input_tests.cpp`: shortcut hint lookup coverage.

## Approved editor refinements (#311)

Show actionable prerequisites without adding tab stops. Guide empty Dopesheet users to choose a rig and clip. Provide plain text accessibility metadata and mirror the viewport tool independently of keyboard focus. Preserve existing direct input, Last Tool and saved layouts.

## Timeline review (#311)

Retain shortcuts, shared command history and both timeline views. Expose selected key time, numeric value and interpolation with accessible names. Reflect active shortcut bindings, disabled states and keyboard focus.

### Channel navigation (#311)

Expose the visible curve channels in Graph. Retain Dopesheet hierarchy, events, selection and keyboard navigation when switching back.

### Timeline interaction follow-up (#311)

Identify the selected channel in the Key section of the Inspector and describe normalized Bézier handles. Distinguish current time, key selection and object count. Preserve tab focus and keyboard access to the active surface.

### Timeline keyboard and selection follow-up (#311)

Keep Interpolation reachable between Value and the first enabled handle in both directions. Identify the viewport selection count as objects.

## Animation panel (#315)

Clicking or scrubbing the ruler and pausing land on whole frames while Snap to Frames is on. Shift keeps the exact position. Clicking a key goes to its exact time. Clicking an object row in the Animation list selects that object on the character. With Selected Only on, the list follows the character and a click changes nothing there. A plain click on one of several selected keys leaves only that key selected, and a drag moves them all. The value axis of Graph fits the visible curves and their handles. A summary or group diamond selects its keys. Shift adds, the primary modifier toggles, and both together drag a copy. Rotation reads and edits in degrees in the key readout, key settings and Graph, while stored keys, commands and scripts use radians. Double-click opens key settings on release, so a drag that starts with the second press still moves the key. Pasted keys become the selection. A paste onto occupied frames replaces the keys there and says how many. Moving keys onto occupied frames is still refused. **Paste Keys to Opposite Side** gives the copied keys of each side to the part with the matching name on the other side, for the second half of a walk cycle. It recognizes left and right, L and R, front and rear or back, and near and far. Values are not mirrored, parts without a side keep their keys, and a part without a match is named in the status line. **Smooth Loop Start and End** joins the Bezier curves where the loop repeats, when a channel starts and ends on the same value. While Repeat is on or a loop is set, keys that become Bezier join the same way. Return in a header field moves focus to the timeline, and the channel list shares the Dopesheet key commands. Rejected header values restore the current value and explain why in the status bar. New Animation uses the selection's rig, then the open clip's rig, then the only rig in the project.

The list follows the selection. The row of every selected object is blue in the list and beside its keys. When the selection changes outside the list, the Dopesheet scrolls only as far as needed to show the object and its own channels. Opening Animate, a clip or the other view does the same. Artwork and slots without keys show their slot or bone, an object in a folded group shows the group, and an object without a row marks nothing. The marks change neither the active channel nor the selected keys. Lock Channel Selection keeps the list where it is. The ruler, the summary row and the playback buttons stay at the top while the rows scroll.

Click a row value to type at the playhead. Enter accepts, Tab accepts and opens the next value, Shift+Tab goes back and Escape drops the text. F2 opens the value of the current row. Drag a numeric row right to raise the value and left to lower it. Position and rotation change by 1 per pixel, whole numbers by 1 per 10 pixels, sequence rate by 0.1 per pixel and other values by 0.01 per pixel. The value stops at the limit of its range. Release makes one Undo step, or one key with Auto Key. Escape returns the old value. Typing or using a row key button pauses playback. One key button click is one Undo step. Removing the last key keeps the row. Screen readers get the value and key state as the row description.

## Empty project

A project without objects shows its first steps in a bar below the viewport: a hint to drop PNG files, and the buttons Import PSD, New Skeleton, Open Project and Recent and Sample. Images are kept beside the project, so a project without a file asks where to save it when PNG files are dropped or a PSD is imported, and then goes on. Cancel adds nothing. The first object hides the bar, and Undo to an empty project shows it again.

## Names and deletion

New Skeleton, New Bone, Duplicate and Rename open the name field in the hierarchy row. A new object exists at once with a suggested name. Enter or a click elsewhere keeps the typed name and Escape keeps the earlier one. Creation and naming are separate Undo steps.

Delete does not ask, because Undo brings everything back. The status bar names what was deleted. This also holds for mesh vertices, edges and faces. Duplicate Rig, Make Character Rig Unique and Link Character still ask for a name in a window, because they show which shared rig changes.

## Keys for the other side

**Paste Keys to Opposite Side** keeps the values, which suits the second half of a walk seen from the side. **Paste Keys Mirrored** reflects the pose left to right, for a character seen from the front. Turns change direction, IK targets move to the mirrored place, the IK bend changes side, and parts without a side lean the other way. Values are reflected relative to the setup, so both sides need a mirrored setup pose for an exact result.

## Unkeyed poses

A move of the playhead or another clip drops an unkeyed pose. The status line names its frame and clip, and Undo returns to it after it took back the edits made since. Other edits leave the pose on the character. **Key Whole Pose** keys the turn of every bone, the position of root bones and every channel of the clip in one undo step. Auto Key keeps its state for the next session.

## Clip commands

The open clip is renamed, duplicated and deleted from the Clip section of the Animation menu, or from the context menu of the clip list. A copy opens at once and offers its name in the panel. A deleted clip gives way to the clip that was open before it, and Undo brings it back and opens it, so no question is asked. Undo of a new clip or a copy opens the clip that was open before.

## Draw order, dropped images and bone names

**Slot Draw Order** opens a list in the Inspector instead of a window. It shows every slot of the rig while a slot or its image is selected. The front slot is at the top, so up means forward here and in **Draw Order Up**. A drag or the arrows move the selected slots in one undo step.

Several images dropped at once lie side by side around the place of the drop. A new bone below another one continues its name, such as Arm 2 below Arm. The first bone of a rig is Root. In a project without a skeleton, Create bone stays available, and the first drag creates the skeleton and its bone as one Undo step.

## Export for Game Engine

The project menu exports one rig with its clips and the textures it uses. The rig of the selection and a folder beside the project are filled in. An export to a new folder appears only when it is complete. The folder of an earlier export of the same rig is updated in place, and files that the engine added stay. A folder with other files, or with the export of another rig, is refused. The dialog returns to the last folder of the rig. A renamed rig keeps the file name of its first export, so the engine keeps its references. Sound and images that are not attached are left out, and the status line names them. Images that do not fit on pages of 2048 pixels get pages of 4096.

## In-window project menu (#311)

Keep project commands accessible from the logo in both modes. Preserve shortcut profiles, command identity, mode restrictions, checked states, recent projects, recovery, dirty document prompts and native application services. Open by pointer, Enter, Space or Down. Use native menu navigation and nested Escape dismissal. Restore trigger focus on keyboard cancellation. When DynaMo loses application activation, dismiss the entire popup menu chain without invoking a command or reclaiming focus from the new foreground application. Keep commands reachable when quick buttons collapse. Dismiss About with Escape or the native close button. Quit and Command+Q follow normal document close confirmation. Preserve Windows Alt and F10 access, text input and platform window controls.
