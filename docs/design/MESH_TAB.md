# Mesh tab design

Accepted by the owner. It replaces the Vertices, Edges, Faces, Add point, Split edge, Delete, Simple hull and More
buttons of the Mesh tab. Each step below is implemented and tested on its own.

A mesh is shaped on the character. The animator places points and, where a fold matters, edges. The triangles follow by
themselves and never leave a hole.

## Buttons

| Selection | Buttons |
|---|---|
| Nothing | None. The status bar says to select an image |
| Image | Make mesh, Draw, Trace |
| Mesh | Points, Edges, Fill, Draw, Trace, Reset |

- The buttons of a mesh form three groups: Points and Edges, then Fill, Draw and Trace, then Reset on its own.
- **Make mesh** turns the image into a mesh with its four corners and starts Points.
- **Draw** starts over with an outline that the animator clicks point by point.
- **Trace** follows the artwork and creates the outline only. **Fill** adds points inside.
- **Reset** goes back to the four corners.
- Fill, Draw, Trace and Reset show their result on the character first. A bar below the viewport has Apply and Cancel, and says
  before Apply what would be lost.
- Texture coordinates and the warp grid belong to the Inspector.

## Points

| Gesture | Result |
|---|---|
| Click a point | Selects it |
| `Shift` and click a point | Adds it to the selection, or takes it out |
| Drag a point | Moves it, together with the other selected points |
| Click inside the mesh or on an edge | Adds a point and selects it |
| Drag from an empty place | Selects with a box and never adds a point |
| Click outside the mesh | Clears the point selection. The mesh stays selected |
| Double click a point, or `Delete` | Removes it |
| `Escape` | Cancels the drag, then clears the selection, then ends the tool |

- A point is added when the button is released, so that the start of a box never adds one.
- A point always wins over an edge or an empty place under the pointer.
- The second click of a double click does not remove a point that the first click made.
- Before a click, a faint point and thin lines show the triangles that it will make.

## Edges

- A drag from one point to another draws an edge. The line snaps to the point under the pointer. A drag that ends beside
  a point does nothing.
- A click on an own edge selects it and `Delete` removes it. The outline and the automatic edges are not selected.
- `Cmd` (`Ctrl` on Windows) and a click selects any edge, for the commands under **More Commands** that split or flip one.
- Own edges stay when points are added, moved or removed. A point on an own edge splits it into two own edges.

## Draw

The owner asked for this step after the others were in use. An animator reviewed the plan.

- Draw shows the whole picture with a thin frame, also where the old mesh left a part of it out. The old outline stays as
  faint lines.
- A click adds a point after the last one, and a click on a line puts a point into it. A drag moves a point. Points stop
  at the border of the picture.
- A dashed line joins the last point with the first. A click on the first point closes the shape and shows the triangles.
- A closed shape can still be changed. A click beside it adds nothing.
- Lines that cross are red, and Apply waits until they no longer do. The dashed line is not red while the shape is open.
- A point near an old outline point snaps to it and keeps its weights and keys. `Cmd` (`Ctrl` on Windows) places it freely.
- Undo and Redo step through the drawing. `Escape` cancels a drag or takes back one step, and leaves Draw when there is
  none. `Delete` removes the selected point, or the last one. Only Cancel drops a whole drawing.
- `Enter` closes the shape, and the next `Enter` applies it. **Apply** does both at once.
- A drawing waits while another tab or another object is in use, until Apply or Cancel.
- Apply is one undo step. It keeps the mesh selected and starts Points.

## Triangles

- Adding, moving or removing a point rebuilds the triangles inside the outline. They prefer even angles, and keep the
  outline, the holes and the own edges.
- Removing a point of the outline joins its two neighbors. Removing a point inside closes the gap.
- A change that would make the outline cross itself, or leave a point outside, is refused with the reason.
- A moved point slides over the picture. The picture stays still, because the texture place follows the point, and the
  point stops at the border of the image. To bend the picture in Setup, use a warp grid or **Edit FFD Offsets in Viewport**.
- Points keep their identity, texture place, weights and keys while the triangles change.

## Appearance

- The outline is teal, own edges are orange, and automatic edges are thin dashes with a dark and a light tone, so that they
  are readable on any artwork.
- Points are white. A selected point is orange and larger. A point under the pointer has a white ring. A selected own edge
  is thicker.
- While Points or Edges is on, bones are fainter and the dashed lines between bones are hidden.
