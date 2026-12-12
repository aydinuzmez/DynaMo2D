# Inverse kinematics

One-bone IK aims the bone's positive X axis at a point or target bone using its effective parent space. Two-bone IK solves a direct parent-child chain using the child origin and its positive-X tip. Two-bone local segment transforms must be similarity transforms, including reflected uniform scale. The second bone must inherit the full transform. The effective parent of the first bone can be reflected or sheared when invertible.

The analytical solver clamps targets to the reachable annulus, chooses the elbow side from the bend sign and mixes shortest-angle corrections. Coincident or otherwise degenerate input and unsupported affine chains produce a runtime diagnostic. Spring dynamics, iterative chains and stretch are outside the current solver.
