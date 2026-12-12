# Transform gizmos

Selection bounds and handles are separate geometry overlays. Pressing on an already selected object or in the handle area captures its local transform, parent world transform and document revision. Pointer movement computes a temporary transform and updates that subtree's display geometry. Releasing the pointer attempts one guarded UpdateTransform command. Escape restores the committed view without editing. Undo and redo arrive through committed project notifications.

Rotation and uniform scale are centered on the selected pivot. Translation is planar. Axis indicators can follow world or object orientation. Mouse-pixel axis constraints, non-uniform scale handles and multi-object transform commits are future work.
