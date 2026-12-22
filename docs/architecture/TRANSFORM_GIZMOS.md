# Transform gizmos

Selection bounds and handles are separate geometry overlays. Pressing on an already selected object or in the handle area captures its local transform, parent world transform and document revision. Pointer movement computes a temporary transform and updates that subtree's display geometry. Releasing the pointer submits one guarded edit, which is one undo step even for several objects. Escape restores the committed view without editing. Undo and redo arrive through committed project notifications.

Rotation and uniform scale are centered on the selected pivot. Translation is planar. The X and Y handles constrain translate, scale and shear to one axis, so scale can be non-uniform. Handles follow world or object orientation.
