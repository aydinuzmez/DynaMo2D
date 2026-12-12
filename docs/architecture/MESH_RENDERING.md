# Mesh rendering

Sprites and arbitrary indexed triangles share an interleaved position, UV and linear-tint stream. Invalid indices, nonfinite vertices and non-triangle index counts are rejected. Back-face culling is disabled so reflected transforms remain visible. The demo updates central UVs and vertex positions without changing topology. W displays triangle outlines and point markers. CPU expansion prepares the path for later deformation or skinning.
