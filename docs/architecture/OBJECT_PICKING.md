# Object picking

The editor converts screen coordinates through the orthographic camera and examines visible mesh triangles in reverse painter order. Signed-edge tests accept both windings, including reflected transforms. A singular affine transform is skipped. Shift-drag selects objects by intersection with their world bounds. Picking uses geometry and tint opacity. Texture alpha holes remain geometrically pickable. Selection holds project IDs outside the document.
