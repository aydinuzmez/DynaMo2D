# Pose evaluation

Start with setup local transforms and apply explicit pose overrides. Walk parent-first to evaluate world transforms. Evaluate enabled constraints in authored order and propagate each affected subtree before the next constraint. Resolve visible slots into evaluated regions last. An unconstrained edit invalidates the contiguous preorder range containing the affected subtree. Multiple edits may merge ranges. Constrained evaluation restarts forward kinematics from its input to prevent accumulation from earlier frames.

Reset clears pose input. Commit Bone Overrides to Setup sends a single revision-guarded project group. IK targets, active skin and attachment pose overrides stay transient.
