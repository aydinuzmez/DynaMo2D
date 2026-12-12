# Transform inheritance

The core uses the existing Y-up, double-precision affine convention with column-vector composition. Filter the effective parent before applying the bone's local affine transform. All modes preserve parent translation.

| Mode | Parent linear map |
| --- | --- |
| Full | Original linear map |
| Translation only | Identity |
| No rotation or reflection | Upper triangular scale and shear with positive handedness |
| No scale | Orthonormal basis including reflection |
| No scale or reflection | Proper rotational basis |

The first column determines the normalized X axis. Its perpendicular gives the proper Y axis. Projecting the second column onto that basis yields shear and signed Y scale. When the first column degenerates, the second provides the fallback basis. Preserve-world reparenting inverts the filtered parent and rejects a singular inverse.
