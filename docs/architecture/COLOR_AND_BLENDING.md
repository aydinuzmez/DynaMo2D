# Color and blending

Textures decode from sRGB into linear RGB during sampling. Vertex colors and tints are linear. Upload premultiplies texels in linear RGB before encoding them for the sRGB texture. Hardware filtering interpolates premultiplied values, and the shader modulates them by the linear tint and its opacity. The viewport clears to an opaque linear color and selects an sRGB surface format or a compatible sRGB attachment view.

With premultiplied source color S, opaque destination D and source alpha A, Normal is S + D(1−A), Additive is S + D with normalized attachment saturation, Multiply is SD + D(1−A), and Screen is S + D(1−S). Destination alpha stays opaque. The Metal smoke test renders all four blends, reads the actual presentation texture and checks channel output within three 8-bit code values. Transparent render targets and color-managed display output are future work.

Setup slots expose an independent secondary linear RGB tint D, black by default. For sampled premultiplied RGB P and alpha A, combined primary tint T and opacity O, the fragment emits RGB O(P*T + max(0,A-P)*D) and alpha A*O. Operations are componentwise. Secondary tint fills dark texels while retaining opacity, using the same blend equations for regions and meshes. It is a Setup property and does not add animation channels.
