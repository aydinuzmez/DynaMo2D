# Math conventions

Authoring uses a right-handed 2D plane with +X right, +Y up and +Z toward the viewer. Units are project-defined. Angles are radians and positive angles turn counterclockwise. `wrap_angle` returns values in [-π, π). Conversion into Unity or Unreal belongs to adapters.

Matrices use row-then-column named components and column vectors. `A * B` applies B first. A parent world transform composes with the child local transform as `parent * local`. Components apply scale, then shear, then rotation, then translation. Negative determinant represents reflection. The affine linear part preserves reflection and shear through composition.

Elements use C++ `double`. Tests compare floating-point results with tolerances appropriate to their operand magnitudes. Inversion uses normalized rows and partial pivoting, with no global epsilon. Zero pivots, non-finite input and non-finite results fail explicitly. Ill-conditioned matrices can amplify error. Extreme ranges can underflow during elimination and be reported as non-invertible. A transform round trip is numerically approximate and bitwise cross-toolchain transcendental equality is outside the contract.

The JSON affine order is `[m00, m01, m10, m11, tx, ty]`. Store the full matrix, including reflected or sheared transforms. Future Unity and Unreal adapters will select destination axes, units and handedness explicitly and convert an affine transform through a basis change `C * M * C⁻¹`, embedding the 2D plane in 3D as required.
