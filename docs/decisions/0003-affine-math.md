# ADR 0003 — Affine math conventions

Accepted. Core math uses double-precision value types and the C++ standard library. The authoring plane is right-handed with +X to the right, +Y up and +Z toward the viewer. Positive angles rotate counterclockwise and use radians. Screen-space conversion belongs to the editor.

Matrices are named by row then column and multiply column vectors. In a product A × B, B acts first. A transform stores its complete 2 × 2 linear part and translation, preserving shear and reflections during composition. Constructing a transform from translation, rotation, scale and shear applies scale, then shear, then rotation, then translation. No matrix decomposition is required.

Inversion returns an optional result and rejects non-finite, singular, or unrepresentable inverses. There is no absolute determinant cutoff. Near-singular matrices can still amplify roundoff. Evaluation uses fixed operation order and has no shared mutable state. Floating-point transcendental results can differ in their last bits across toolchains.
