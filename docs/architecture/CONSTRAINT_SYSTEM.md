# Constraint system

Constraints are typed skeleton records. References must resolve to bones from that skeleton. Enabled constraints are evaluated by ascending order and persistent ID. Validation rejects a target within the constrained subtree and dependencies on a later writer. Each successful constraint updates its affected world range before the next constraint reads it.

Transform constraints require a target bone. They blend translation, rotation, scale and shear toward the target with independent channel weights, a common mix and an affine offset. They can operate in local or world space. World evaluation requires an invertible effective parent. Rotations follow the shortest angular distance. Interpolating signed scale across zero can yield a singular pose. Evaluation exposes diagnostic codes for unsupported or degenerate inputs.
