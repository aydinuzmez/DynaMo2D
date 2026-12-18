# Inverse kinematics

One-bone IK aims the bone's positive X axis at a point or target bone using its effective parent space. Two-bone IK solves a direct parent-child chain using the child origin and its positive-X tip. Two-bone local segment transforms must be similarity transforms, including reflected uniform scale. The second bone must inherit the full transform. The effective parent of the first bone can be reflected or sheared when invertible.

The analytical solver clamps targets to the reachable annulus, chooses the elbow side from the bend sign and mixes shortest-angle corrections. Coincident or otherwise degenerate input and unsupported affine chains produce a runtime diagnostic. Spring dynamics and iterative chains are outside the current solver.

In Setup, two-bone IK optionally compresses below the inner reach and stretches past the effective outer reach. Both links scale along their own axes and preserve transverse scale. The constraint mix attenuates rotation and axial scaling. Softness controls the outer approach in skeleton rig units along the target direction. Its exponential approach begins one softness width before full reach, with the width bounded by the reachable annulus. With stretch enabled, axial extension covers the remaining distance after the softened solve, keeping the transition continuous.

All three controls default to disabled. The writer omits default fields and the reader accepts legacy constraint records. Files using non-default controls require a reader that understands the optional constraint fields.
