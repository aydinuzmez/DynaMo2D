# Camera system

Camera state uses logical pixels. The orthographic mapping flips Y between screen and authoring coordinates. Zooming preserves the world point under the cursor. Bounds framing fits with margins and handles degenerate bounds. Device-pixel ratio affects the swapchain dimensions and Metal layer scale. Keeping picking and panning in logical pixels gives identical world coordinates for equivalent pointer positions at 1× and 2×.
